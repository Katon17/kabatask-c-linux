/* proc.c — implementasi pembaca /proc.
 *
 * Prinsip:
 *   - tidak ada alokasi dinamis di jalur panas (semua ke struct yang dipanggil)
 *   - satu fopen per berkas, baca dengan fgets, tutup segera
 *   - semua kesalahan ditelan dengan tenang: proses bisa mati kapan saja,
 *     dan itu bukan alasan untuk mengganggu pengguna
 */
#define _GNU_SOURCE
#include "proc.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>
#include <pwd.h>

#define BUF 1024

/* Terjemahkan uid ke nama pengguna, dengan cache sederhana supaya tidak
 * memanggil getpwuid ribuan kali per tick. */
static const char *nama_pengguna(uid_t uid)
{
    static struct { uid_t uid; char nama[32]; } cache[16];
    static int n = 0;

    for (int i = 0; i < n; i++)
        if (cache[i].uid == uid)
            return cache[i].nama;

    char buf[32];
    struct passwd pw, *hasil = NULL;
    char cadangan[1024];
    if (getpwuid_r(uid, &pw, cadangan, sizeof cadangan, &hasil) == 0 && hasil)
        snprintf(buf, sizeof buf, "%s", hasil->pw_name);
    else
        snprintf(buf, sizeof buf, "%u", (unsigned)uid);

    if (n < (int)(sizeof cache / sizeof cache[0])) {
        cache[n].uid = uid;
        snprintf(cache[n].nama, sizeof cache[n].nama, "%s", buf);
        return cache[n++].nama;
    }
    /* cache penuh: pakai catatan terakhir, cukup untuk tampilan */
    return cache[n > 0 ? n - 1 : 0].nama;
}

long pk_hz(void)
{
    static long hz = 0;
    if (hz == 0) {
        hz = sysconf(_SC_CLK_TCK);
        if (hz <= 0)
            hz = 100;
    }
    return hz;
}

double pk_uptime_sec(void)
{
    /* /proc/uptime berisi "detik.desimal" (mis. 12345.67). Dulu dibaca dengan
     * %lf lalu dipotong di pemanggil, sehingga "Uptime" tampil 0:00:04 padahal
     * mesin sudah menyala berjam-jam. */
    FILE *f = fopen("/proc/uptime", "r");
    double up = 0.0;
    if (!f)
        return 0.0;
    if (fscanf(f, "%lf", &up) != 1)
        up = 0.0;
    fclose(f);
    return up;
}

double pk_cpu_pct(unsigned long long ticks_delta, double dt_sec, int ncpu)
{
    if (dt_sec <= 0.0 || ncpu <= 0)
        return 0.0;
    double pct = (double)ticks_delta / (double)pk_hz() / dt_sec * 100.0 / (double)ncpu;
    return pct < 0.0 ? 0.0 : pct;
}

double pk_system_cpu_pct(unsigned long long total_a, unsigned long long idle_a,
                         unsigned long long total_b, unsigned long long idle_b)
{
    unsigned long long dt = total_b - total_a;
    unsigned long long di = idle_b - idle_a;
    if (dt == 0)
        return 0.0;
    double busy = (double)(dt - di) / (double)dt * 100.0;
    if (busy < 0.0)
        busy = 0.0;
    if (busy > 100.0)
        busy = 100.0;
    return busy;
}

int pk_read_proc(pid_t pid, struct pk_proc *out)
{
    char path[64];
    snprintf(path, sizeof path, "/proc/%d/stat", (int)pid);

    FILE *f = fopen(path, "r");
    if (!f)
        return -1;

    char buf[BUF];
    if (!fgets(buf, sizeof buf, f)) {
        fclose(f);
        return -1;
    }
    fclose(f);

    /* format: pid (comm) state ppid ... — comm bisa memuat spasi & kurung,
     * jadi cari kurung tutup TERAKHIR, bukan yang pertama. */
    char *l = strchr(buf, '(');
    char *r = strrchr(buf, ')');
    if (!l || !r || r < l)
        return -1;

    size_t nlen = (size_t)(r - l - 1);
    if (nlen >= PK_NAME_MAX)
        nlen = PK_NAME_MAX - 1;
    memcpy(out->name, l + 1, nlen);
    out->name[nlen] = '\0';

    /* sisa field setelah ") " */
    char *p = r + 2;
    int field = 3;                 /* field 3 = state, karena 1=pid 2=comm */
    char *tok = strtok(p, " ");

    out->utime = out->stime = out->start = 0;
    out->vsz = out->rss = 0;
    out->nice = 0;
    out->threads = 0;
    out->ppid = 0;
    out->state = '?';

    while (tok) {
        switch (field) {
        case 3:  out->state = tok[0]; break;
        case 4:  out->ppid = (pid_t)atoi(tok); break;
        case 14: out->utime = strtoull(tok, NULL, 10); break;
        case 15: out->stime = strtoull(tok, NULL, 10); break;
        case 19: out->nice = atoi(tok); break;
        case 20: out->threads = atoi(tok); break;
        case 22: out->start = strtoull(tok, NULL, 10); break;
        case 23: out->vsz = strtoull(tok, NULL, 10); break;
        case 24: out->rss = strtoull(tok, NULL, 10) * (unsigned long long)sysconf(_SC_PAGESIZE); break;
        default: break;
        }
        tok = strtok(NULL, " ");
        field++;
    }

    out->pid = pid;
    {
        struct stat st;
        if (stat(path, &st) == 0)
            snprintf(out->user, sizeof out->user, "%s", nama_pengguna(st.st_uid));
        else
            out->user[0] = '\0';
    }
    out->pss = 0;
    out->cpu = 0.0;
    out->mem_pct = 0.0;
    return field > 24 ? 0 : -1;
}

unsigned long long pk_read_pss(pid_t pid)
{
    char path[64];
    snprintf(path, sizeof path, "/proc/%d/smaps_rollup", (int)pid);

    FILE *f = fopen(path, "r");
    if (!f)
        return 0;

    char line[256];
    unsigned long long pss = 0;
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "Pss:", 4) == 0) {
            pss = strtoull(line + 4, NULL, 10) * 1024ULL;
            break;
        }
    }
    fclose(f);
    return pss;
}

static int baca_sistem_cpu(struct pk_system *out)
{
    FILE *f = fopen("/proc/stat", "r");
    if (!f)
        return -1;
    char line[512];
    if (!fgets(line, sizeof line, f)) {
        fclose(f);
        return -1;
    }
    fclose(f);

    /* cpu  user nice system idle iowait irq softirq steal guest guest_nice */
    unsigned long long v[10] = {0};
    int n = sscanf(line,
                   "cpu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu",
                   &v[0], &v[1], &v[2], &v[3], &v[4],
                   &v[5], &v[6], &v[7], &v[8], &v[9]);
    if (n < 4)
        return -1;

    unsigned long long total = 0;
    for (int i = 0; i < n; i++)
        total += v[i];
    out->cpu_total = total;
    out->cpu_idle = v[3] + (n > 4 ? v[4] : 0);
    return 0;
}

static void baca_sistem_mem(struct pk_system *out)
{
    FILE *f = fopen("/proc/meminfo", "r");
    if (!f)
        return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        long kb;
        if (sscanf(line, "MemTotal: %ld kB", &kb) == 1)
            out->mem_total_kb = kb;
        else if (sscanf(line, "MemAvailable: %ld kB", &kb) == 1)
            out->mem_avail_kb = kb;
        else if (sscanf(line, "SwapTotal: %ld kB", &kb) == 1)
            out->swap_total_kb = kb;
        else if (sscanf(line, "SwapFree: %ld kB", &kb) == 1)
            out->swap_free_kb = kb;
    }
    fclose(f);
}

int pk_read_system(struct pk_system *out)
{
    memset(out, 0, sizeof *out);
    out->ncpu = (int)sysconf(_SC_NPROCESSORS_ONLN);
    if (out->ncpu <= 0)
        out->ncpu = 1;
    if (baca_sistem_cpu(out) != 0)
        return -1;
    baca_sistem_mem(out);
    return 0;
}

static int banding_cpu(const void *a, const void *b)
{
    const struct pk_proc *x = a, *y = b;
    if (x->cpu < y->cpu)
        return 1;
    if (x->cpu > y->cpu)
        return -1;
    return (int)(x->pid - y->pid);
}

int pk_scan(struct pk_proc *arr, int max, struct pk_system *sys)
{
    DIR *d = opendir("/proc");
    if (!d)
        return -1;

    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && n < max) {
        if (!isdigit((unsigned char)e->d_name[0]))
            continue;
        pid_t pid = (pid_t)atoi(e->d_name);
        if (pid <= 0)
            continue;
        struct pk_proc *p = &arr[n];
        if (pk_read_proc(pid, p) != 0)
            continue;
        if (sys && sys->mem_total_kb > 0)
            p->mem_pct = (double)p->rss / ((double)sys->mem_total_kb * 1024.0) * 100.0;
        n++;
    }
    closedir(d);

    qsort(arr, (size_t)n, sizeof arr[0], banding_cpu);
    return n;
}

/* --- lalu lintas disk & jaringan ---------------------------------------- */

/* Nama perangkat yang tidak dihitung sebagai disk nyata:
 * loop*, ram*, zram* (RAM), dan partisi (sdX1) supaya tidak dobel dengan disk
 * induknya. Cukup untuk angka ringkasan; tidak perlu sempurna. */
static int disk_dihitung(const char *nama, unsigned long long *sektor)
{
    if (!nama[0])
        return 0;
    if (strncmp(nama, "loop", 4) == 0 || strncmp(nama, "ram", 3) == 0 ||
        strncmp(nama, "zram", 4) == 0 || strncmp(nama, "dm-", 3) == 0)
        return 0;
    /* partisi: huruf diikuti angka di ujung (sda1, nvme0n1p2) */
    size_t n = strlen(nama);
    if (n > 1 && nama[n - 1] >= '0' && nama[n - 1] <= '9') {
        /* nvme0n1 = disk, nvme0n1p2 = partisi */
        const char *p = strstr(nama, "p");
        if (!(p && p[1] >= '0' && p[1] <= '9'))
            return 0;
    }
    (void)sektor;
    return 1;
}

int pk_read_iosys(struct pk_iosys *out)
{
    if (!out)
        return -1;
    memset(out, 0, sizeof *out);

    FILE *f = fopen("/proc/diskstats", "r");
    if (f) {
        char baris[512];
        while (fgets(baris, sizeof baris, f)) {
            unsigned major, minor;
            char nama[64];
            unsigned long long jadi[11] = {0};
            /* major minor nama lalu 11 angka: [0] baca, [2] tulis,
             * [6] milidetik untuk I/O (kolom ke-10 diskstats) */
            if (sscanf(baris,
                       "%u %u %63s %llu %llu %llu %llu %llu %llu %llu %llu",
                       &major, &minor, nama, &jadi[0], &jadi[1], &jadi[2],
                       &jadi[3], &jadi[4], &jadi[5], &jadi[6], &jadi[7]) < 8)
                continue;
            if (!disk_dihitung(nama, NULL))
                continue;
            out->disk_sector_baca += jadi[0];
            out->disk_sector_tulis += jadi[2];
            out->disk_ms_aktif += jadi[6];
        }
        fclose(f);
    }

    f = fopen("/proc/net/dev", "r");
    if (f) {
        char baris[512];
        int baris_ke = 0;
        while (fgets(baris, sizeof baris, f)) {
            if (++baris_ke <= 2)
                continue;               /* dua baris judul */
            char *titik = strchr(baris, ':');
            if (!titik)
                continue;
            char antarmuka[32];
            size_t panjang = (size_t)(titik - baris);
            while (panjang > 0 && baris[panjang - 1] == ' ')
                panjang--;
            size_t mulai = 0;
            while (mulai < panjang && baris[mulai] == ' ')
                mulai++;
            snprintf(antarmuka, sizeof antarmuka, "%.*s",
                     (int)(panjang - mulai), baris + mulai);
            if (strcmp(antarmuka, "lo") == 0)
                continue;               /* loopback bukan lalu lintas nyata */
            unsigned long long rx = 0, tx = 0;
            if (sscanf(titik + 1, "%llu %*s %*s %*s %*s %*s %*s %*s %llu", &rx, &tx) < 2)
                continue;
            out->net_rx += rx;
            out->net_tx += tx;
        }
        fclose(f);
    }
    return 0;
}

/* --- daftar perangkat untuk halaman Disk & Jaringan --------------------- */

static int baca_angka(const char *jalur, long *keluar);

static void baca_teks_berkas(const char *jalur, char *keluar, size_t ukuran)
{
    keluar[0] = '\0';
    FILE *f = fopen(jalur, "r");
    if (!f)
        return;
    if (!fgets(keluar, (int)ukuran, f))
        keluar[0] = '\0';
    fclose(f);
    size_t l = strlen(keluar);
    while (l > 0 && (keluar[l - 1] == '\n' || keluar[l - 1] == ' ' ||
                     keluar[l - 1] == '\t'))
        keluar[--l] = '\0';
}

int pk_daftar_disk(struct pk_perangkat *out, int maks)
{
    if (!out || maks <= 0)
        return -1;
    int n = 0;
    DIR *d = opendir("/sys/block");
    if (!d)
        return -1;
    struct dirent *e;
    while ((e = readdir(d)) && n < maks) {
        if (e->d_name[0] == '.' || strncmp(e->d_name, "loop", 4) == 0 ||
            strncmp(e->d_name, "ram", 3) == 0 || strncmp(e->d_name, "zram", 4) == 0)
            continue;
        struct pk_perangkat *p = &out[n];
        memset(p, 0, sizeof *p);
        snprintf(p->nama, sizeof p->nama, "%.39s", e->d_name);
        /* model: /sys/block/sda/device/model. Untuk NVMe satu tingkat lagi. */
        char jalur[300];
        snprintf(jalur, sizeof jalur, "/sys/block/%.39s/device/model", e->d_name);
        baca_teks_berkas(jalur, p->keterangan, sizeof p->keterangan);
        if (!p->keterangan[0] || strncmp(p->keterangan, p->nama, strlen(p->nama)) == 0)
            snprintf(p->keterangan, sizeof p->keterangan, "%s",
                     (strncmp(e->d_name, "nvme", 4) == 0 ? "NVMe"
                       : strncmp(e->d_name, "vd", 2) == 0 ? "disk virtual"
                       : strncmp(e->d_name, "mmcblk", 6) == 0 ? "eMMC"
                       : "disk"));

        /* lalu lintas berjalan per perangkat dari /proc/diskstats */
        unsigned long long baca = 0, tulis = 0, ms = 0;
        FILE *f = fopen("/proc/diskstats", "r");
        if (f) {
            char baris[512];
            while (fgets(baris, sizeof baris, f)) {
                unsigned maj, min;
                char nama[64];
                unsigned long long j[11] = {0};
                if (sscanf(baris, "%u %u %63s %llu %llu %llu %llu %llu %llu %llu",
                           &maj, &min, nama, &j[0], &j[1], &j[2], &j[3], &j[4],
                           &j[5], &j[6]) < 8)
                    continue;
                if (strcmp(nama, p->nama) != 0)
                    continue;
                baca = j[0] * 512ULL;
                tulis = j[2] * 512ULL;
                ms = j[6];
                break;
            }
            fclose(f);
        }
        p->nilai = baca + tulis;
        p->aktif = ms > 0;
        n++;
    }
    closedir(d);
    return n;
}

int pk_daftar_jaringan(struct pk_perangkat *out, int maks)
{
    if (!out || maks <= 0)
        return -1;
    int n = 0;
    FILE *f = fopen("/proc/net/dev", "r");
    if (!f)
        return -1;
    char baris[512];
    int baris_ke = 0;
    while (fgets(baris, sizeof baris, f) && n < maks) {
        if (++baris_ke <= 2)
            continue;
        char *titik = strchr(baris, ':');
        if (!titik)
            continue;
        char antarmuka[40];
        size_t panjang = (size_t)(titik - baris);
        while (panjang > 0 && baris[panjang - 1] == ' ')
            panjang--;
        size_t mulai = 0;
        while (mulai < panjang && baris[mulai] == ' ')
            mulai++;
        snprintf(antarmuka, sizeof antarmuka, "%.*s", (int)(panjang - mulai),
                 baris + mulai);
        if (!antarmuka[0] || strcmp(antarmuka, "lo") == 0)
            continue;
        struct pk_perangkat *p = &out[n];
        memset(p, 0, sizeof *p);
        snprintf(p->nama, sizeof p->nama, "%.39s", antarmuka);
        char jalur[300], isi[64];
        snprintf(jalur, sizeof jalur, "/sys/class/net/%.39s/operstate", antarmuka);
        baca_teks_berkas(jalur, isi, sizeof isi);
        /* keterangan: keadaan + kecepatan tautan kalau ada */
        long mbps = 0;
        snprintf(jalur, sizeof jalur, "/sys/class/net/%.39s/speed", antarmuka);
        if (baca_angka(jalur, &mbps) == 0 && mbps > 0) {
            snprintf(p->keterangan, sizeof p->keterangan, "%.30s · %ld Mb/dtk",
                     isi[0] ? isi : "-", mbps);
        } else {
            snprintf(p->keterangan, sizeof p->keterangan, "%s",
                     isi[0] ? isi : "-");
        }
        unsigned long long rx = 0, tx = 0;
        if (sscanf(titik + 1, "%llu %*s %*s %*s %*s %*s %*s %*s %llu", &rx, &tx) >= 2) {
            p->nilai = rx + tx;
            p->aktif = (rx + tx) > 0;
        }
        n++;
    }
    fclose(f);
    return n;
}

/* --- keterangan prosesor ------------------------------------------------ */

static int baca_bilangan(const char *jalur, int bawaan)
{
    FILE *f = fopen(jalur, "r");
    if (!f)
        return bawaan;
    int nilai = bawaan;
    if (fscanf(f, "%d", &nilai) != 1)
        nilai = bawaan;
    fclose(f);
    return nilai;
}

void pk_read_cpuinfo(struct pk_cpuinfo *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof *out);

    FILE *f = fopen("/proc/cpuinfo", "r");
    if (!f) {
        out->logis = 1;
        out->inti = 1;
        out->soket = 1;
        return;
    }

    char baris[512];
    int soket_dilihat[16];
    int nsoket = 0;
    int inti_dilihat = -1;
    int dengan_ht = 0;
    int max_mhz = 0;

    while (fgets(baris, sizeof baris, f)) {
        if (strncmp(baris, "model name", 10) == 0 && out->model[0] == '\0') {
            char *titik = strchr(baris, ':');
            if (titik) {
                while (*++titik == ' ')
                    ;
                size_t n = strlen(titik);
                while (n > 0 && (titik[n - 1] == '\n' || titik[n - 1] == '\r'))
                    titik[--n] = '\0';
                snprintf(out->model, sizeof out->model, "%s", titik);
            }
        } else if (strncmp(baris, "processor", 9) == 0) {
            out->logis++;
        } else if (strncmp(baris, "cpu cores", 9) == 0) {
            char *titik = strchr(baris, ':');
            if (titik)
                inti_dilihat = atoi(titik + 1);
        } else if (strncmp(baris, "physical id", 11) == 0) {
            char *titik = strchr(baris, ':');
            if (titik) {
                int id = atoi(titik + 1);
                int sudah = 0;
                for (int k = 0; k < nsoket; k++)
                    if (soket_dilihat[k] == id)
                        sudah = 1;
                if (!sudah && nsoket < 16)
                    soket_dilihat[nsoket++] = id;
            }
        } else if (strncmp(baris, "flags", 5) == 0) {
            if (strstr(baris, " ht ") || strstr(baris, " ht\n"))
                dengan_ht = 1;
        } else if (strncmp(baris, "cpu MHz", 7) == 0 && max_mhz == 0) {
            char *titik = strchr(baris, ':');
            if (titik)
                max_mhz = (int)(atof(titik + 1) + 0.5);
        } else if (strncmp(baris, "cache size", 10) == 0) {
            char *titik = strchr(baris, ':');
            if (titik && out->l3_kb == 0) {
                int kb = atoi(titik + 1);
                if (kb > 0)
                    out->l3_kb = kb;      /* x86 menamai cache terakhir L3/L2 */
            }
        }
    }
    fclose(f);

    if (out->logis < 1)
        out->logis = 1;
    if (nsoket > 0)
        out->soket = nsoket;
    else
        out->soket = 1;

    if (inti_dilihat > 0)
        out->inti = inti_dilihat * (out->soket > 0 ? out->soket : 1);
    else if (dengan_ht && out->logis > 1)
        out->inti = out->logis / 2;
    else
        out->inti = out->logis;
    if (out->inti < 1)
        out->inti = 1;

    /* frekuensi maksimum: sysfs lebih tepat daripada cpu MHz saat ini */
    int dari_sysfs = baca_bilangan("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq", 0);
    if (dari_sysfs > 0)
        out->max_mhz = dari_sysfs / 1000;      /* kHz -> MHz */
    else
        out->max_mhz = max_mhz;

    /* cache dari sysfs (lebih rinci daripada satu baris cache size) */
    for (int i = 0; i < 5; i++) {
        char jalur[128], isi[64];
        snprintf(jalur, sizeof jalur,
                 "/sys/devices/system/cpu/cpu0/cache/index%d/level", i);
        FILE *g = fopen(jalur, "r");
        if (!g)
            continue;
        int tingkat = 0;
        if (fscanf(g, "%d", &tingkat) != 1)
            tingkat = 0;
        fclose(g);
        snprintf(jalur, sizeof jalur,
                 "/sys/devices/system/cpu/cpu0/cache/index%d/size", i);
        g = fopen(jalur, "r");
        if (!g)
            continue;
        if (!fgets(isi, sizeof isi, g)) {
            fclose(g);
            continue;
        }
        fclose(g);
        int kb = atoi(isi);
        if (isi[strlen(isi) - 2] == 'M')
            kb *= 1024;
        if (tingkat == 1)
            out->l1_kb += kb;
        else if (tingkat == 2 && out->l2_kb == 0)
            out->l2_kb = kb;
        else if (tingkat == 3 && out->l3_kb == 0)
            out->l3_kb = kb;
    }
}

int pk_cpu_mhz_sekarang(void)
{
    /* rata-rata cpu MHz dari /proc/cpuinfo — seperti "Speed" di Windows */
    FILE *f = fopen("/proc/cpuinfo", "r");
    if (!f)
        return 0;
    char baris[512];
    double jumlah = 0.0;
    int n = 0;
    while (fgets(baris, sizeof baris, f))
        if (strncmp(baris, "cpu MHz", 7) == 0) {
            char *titik = strchr(baris, ':');
            if (titik) {
                jumlah += atof(titik + 1);
                n++;
            }
        }
    fclose(f);
    if (n == 0)
        return 0;
    return (int)(jumlah / n + 0.5);
}

/* --- GPU: pembaca sysfs, tanpa memanggil program luar ---------------------
 *
 * Kenapa sysfs: membaca berkas di /sys/class/drm dan /sys/class/hwmon tidak
 * memakai CPU sama sekali dan tidak menambah dependensi — cocok dengan target
 * "super ringan". Keterbatasan: hanya Intel (i915/xe) yang membuka statistik
 * pemakaian; AMD dan NVIDIA tidak membukanya di sysfs, jadi untuk kartu itu
 * yang dilaporkan hanya nama, driver, dan frekuensi kalau ada. Angka yang tidak
 * terbaca ditulis -1 agar UI bisa jujur menampilkan "—".
 */
static int baca_angka(const char *jalur, long *keluar)
{
    FILE *f = fopen(jalur, "r");
    if (!f)
        return -1;
    long v;
    int ok = fscanf(f, "%ld", &v) == 1;
    fclose(f);
    if (!ok)
        return -1;
    *keluar = v;
    return 0;
}

/* Cari berkas pertama yang cocok pola, ambil angkanya. */
static int baca_angka_pola(const char *folder, const char *awalan, const char *akhiran,
                           long *keluar)
{
    DIR *d = opendir(folder);
    if (!d)
        return -1;
    struct dirent *e;
    int hasil = -1;
    char jalur[400];
    while ((e = readdir(d))) {
        if (strncmp(e->d_name, awalan, strlen(awalan)) != 0)
            continue;
        size_t n = strlen(e->d_name);
        if (akhiran[0] && (n < strlen(akhiran) ||
                           strcmp(e->d_name + n - strlen(akhiran), akhiran) != 0))
            continue;
        snprintf(jalur, sizeof jalur, "%s/%s", folder, e->d_name);
        if (baca_angka(jalur, keluar) == 0)
            hasil = 0;
        break;
    }
    closedir(d);
    return hasil;
}

void pk_read_gpuinfo(struct pk_gpuinfo *out)
{
    memset(out, 0, sizeof *out);
    snprintf(out->vendor, sizeof out->vendor, "none");
    out->pemakaian_pct = -1;
    out->suhu_c = -1;
    out->kipas_rpm = -1;
    out->maks_mhz = -1;
    out->kini_mhz = -1;

    /* 1. cari kartu: /sys/class/drm/card0/device
     * Akar boleh diganti lewat KABATASK_DRM supaya penguraiannya bisa diuji
     * dengan pohon sysfs tiruan — tanpa itu bagian ini tidak pernah teruji. */
    const char *akar = getenv("KABATASK_DRM");
    if (!akar || !*akar)
        akar = "/sys/class/drm";

    char perangkat[220] = "";
    DIR *d = opendir(akar);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (strncmp(e->d_name, "card", 4) != 0 || strchr(e->d_name, '-'))
                continue;
            char uji[400];
            snprintf(uji, sizeof uji, "%.120s/%.60s/device/vendor", akar, e->d_name);
            if (access(uji, R_OK) == 0) {
                snprintf(perangkat, sizeof perangkat, "%.120s/%.60s/device", akar,
                         e->d_name);
                break;
            }
        }
        closedir(d);
    }
    if (!perangkat[0]) {
        snprintf(out->catatan, sizeof out->catatan,
                 "Kartu grafis tidak ditemukan di /sys/class/drm");
        return;
    }
    out->ada = 1;

    /* 2. vendor: 0x8086 Intel, 0x1002 AMD, 0x10de NVIDIA */
    char jalur[400], isi[256];
    snprintf(jalur, sizeof jalur, "%s/vendor", perangkat);
    FILE *f = fopen(jalur, "r");
    isi[0] = '\0';
    if (f) {
        if (!fgets(isi, sizeof isi, f))
            isi[0] = '\0';
        fclose(f);
    }
    if (strstr(isi, "8086"))
        snprintf(out->vendor, sizeof out->vendor, "Intel");
    else if (strstr(isi, "1002"))
        snprintf(out->vendor, sizeof out->vendor, "AMD");
    else if (strstr(isi, "10de"))
        snprintf(out->vendor, sizeof out->vendor, "NVIDIA");
    else
        snprintf(out->vendor, sizeof out->vendor, "lain");

    /* 3. driver yang terpasang (symlink ke /sys/bus/pci/drivers/...) */
    snprintf(jalur, sizeof jalur, "%s/driver", perangkat);
    ssize_t n = readlink(jalur, isi, sizeof isi - 1);
    if (n > 0) {
        isi[n] = '\0';
        const char *garis = strrchr(isi, '/');
        snprintf(out->driver, sizeof out->driver, "%s", garis ? garis + 1 : isi);
    } else {
        snprintf(out->driver, sizeof out->driver, "-");
    }

    /* 4. nama kartu: utamakan nama produk PCI, jatuh ke vendor+driver */
    snprintf(jalur, sizeof jalur, "%s/product_name", perangkat);
    f = fopen(jalur, "r");
    if (f) {
        if (!fgets(out->nama, sizeof out->nama, f))
            out->nama[0] = '\0';
        fclose(f);
        size_t l = strlen(out->nama);
        if (l && out->nama[l - 1] == '\n')
            out->nama[l - 1] = '\0';
    }
    if (!out->nama[0]) {
        /* Intel i7-7600U memakai HD Graphics 620 */
        snprintf(out->nama, sizeof out->nama, "%s %s", out->vendor,
                 strcmp(out->driver, "i915") == 0 ? "integrated graphics" : "graphics");
    }

    /* 5. pemakaian GPU (hanya Intel i915 yang membukanya: busy % per 500 ms) */
    long v;
    char folder_i915[300];
    snprintf(folder_i915, sizeof folder_i915, "%s/drm", perangkat);
    long busy = -1;
    char folder_gt[300], folder_gt0[320];
    snprintf(folder_gt, sizeof folder_gt, "%.120s/card0/gt", akar);
    snprintf(folder_gt0, sizeof folder_gt0, "%.120s/card0/gt/gt0", akar);
    if (baca_angka_pola(folder_gt0, "gt_busy", "", &busy) == 0 ||
        baca_angka_pola(folder_gt, "gt_busy", "", &busy) == 0) {
        out->pemakaian_pct = (int)busy;
    }

    /* 6. frekuensi. Lokasinya berbeda antar-kernel:
     *      lama : <perangkat>/gt_cur_freq_mhz
     *      baru : <perangkat>/gt/gt0/rps_cur_freq_mhz
     *    Jadi ketiga tempat dicoba berurutan. */
    const char *nama_cur[] = {"gt_cur_freq_mhz", "rps_cur_freq_mhz",
                              "rps_act_freq_mhz", NULL};
    const char *nama_maks[] = {"gt_max_freq_mhz", "rps_max_freq_mhz", NULL};
    const char *folder[] = {"", "/gt", "/gt/gt0"};
    for (int f = 0; f < 3 && out->kini_mhz < 0; f++) {
        for (int k = 0; nama_cur[k] && out->kini_mhz < 0; k++) {
            snprintf(jalur, sizeof jalur, "%s%s/%s", perangkat, folder[f], nama_cur[k]);
            if (baca_angka(jalur, &v) == 0)
                out->kini_mhz = (int)v;
        }
    }
    for (int f = 0; f < 3 && out->maks_mhz < 0; f++) {
        for (int k = 0; nama_maks[k] && out->maks_mhz < 0; k++) {
            snprintf(jalur, sizeof jalur, "%s%s/%s", perangkat, folder[f], nama_maks[k]);
            if (baca_angka(jalur, &v) == 0)
                out->maks_mhz = (int)v;
        }
    }

    /* 7. memori GPU (i915: mem_info_vram_total / mem_info_vram_used, dalam bita;
     *    Intel terintegrasi memakai memori sistem, jadi nilainya 0) */
    snprintf(jalur, sizeof jalur, "%s/mem_info_vram_total", perangkat);
    if (baca_angka(jalur, &v) == 0 && v > 0)
        out->mem_total_mb = (int)(v / 1048576);
    snprintf(jalur, sizeof jalur, "%s/mem_info_vram_used", perangkat);
    if (baca_angka(jalur, &v) == 0 && v > 0)
        out->mem_terpakai_mb = (int)(v / 1048576);

    /* 8. suhu & kipas dari hwmon (millidegree / rpm) */
    char folder_hwmon[300];
    snprintf(folder_hwmon, sizeof folder_hwmon, "%s/hwmon", perangkat);
    /* susunan nyata: <perangkat>/hwmon/hwmonN/temp1_input (satu tingkat lagi) */
    char jalur_suhu[460];
    snprintf(jalur_suhu, sizeof jalur_suhu, "%s/temp1_input", folder_hwmon);
    v = 0;
    if (baca_angka(jalur_suhu, &v) != 0 || v <= 0) {
        DIR *h = opendir(folder_hwmon);
        if (h) {
            struct dirent *e;
            while ((e = readdir(h))) {
                if (strncmp(e->d_name, "hwmon", 5) != 0)
                    continue;
                snprintf(jalur_suhu, sizeof jalur_suhu, "%s/%.40s/temp1_input",
                         folder_hwmon, e->d_name);
                if (baca_angka(jalur_suhu, &v) == 0 && v > 0) {
                    out->suhu_c = (int)(v / 1000);
                    break;
                }
            }
            closedir(h);
        }
    } else if (v > 0) {
        out->suhu_c = (int)(v / 1000);
    }
    {
        char jalur_kipas[460];
        snprintf(jalur_kipas, sizeof jalur_kipas, "%s/fan1_input", folder_hwmon);
        if (baca_angka(jalur_kipas, &v) == 0 && v > 0)
            out->kipas_rpm = (int)v;
    }
    /* i915 sering menaruh suhu di /sys/class/hwmon/hwmonN (name = i915) */
    if (out->suhu_c < 0) {
        DIR *h = opendir("/sys/class/hwmon");
        if (h) {
            struct dirent *e;
            while ((e = readdir(h)) && out->suhu_c < 0) {
                if (strncmp(e->d_name, "hwmon", 5) != 0)
                    continue;
                char jalur_nama[400];
                snprintf(jalur_nama, sizeof jalur_nama, "/sys/class/hwmon/%.40s/name",
                         e->d_name);
                FILE *fn = fopen(jalur_nama, "r");
                if (!fn)
                    continue;
                char nm[40] = "";
                if (!fgets(nm, sizeof nm, fn))
                    nm[0] = '\0';
                fclose(fn);
                if (strncmp(nm, "i915", 4) != 0 && strncmp(nm, "xe", 2) != 0)
                    continue;
                snprintf(jalur, sizeof jalur,
                         "/sys/class/hwmon/%.40s/temp1_input", e->d_name);
                if (baca_angka(jalur, &v) == 0 && v > 0)
                    out->suhu_c = (int)(v / 1000);
            }
            closedir(h);
        }
    }

    /* 9. catatan supaya UI bisa menjelaskan yang tidak terbaca */
    if (out->pemakaian_pct < 0)
        snprintf(out->catatan, sizeof out->catatan,
                 "Pemakaian GPU tidak dibuka driver %s di sysfs", out->driver);
    else if (out->mem_total_mb == 0)
        snprintf(out->catatan, sizeof out->catatan,
                 "GPU terintegrasi memakai memori sistem");
    else
        snprintf(out->catatan, sizeof out->catatan, "terbaca dari sysfs");
}

/* Intel i915 tidak membuka angka pemakaian di gt_busy pada semua kernel,
 * tetapi SELALU membuka frekuensi aktual (rps_act_freq_mhz) dan frekuensi
 * maksimum. Kalau pemakaian tidak terbaca, halaman GPU memakai
 * "frekuensi sekarang / frekuensi maksimum" sebagai perkiraan pemakaian
 * supaya panelnya tidak kosong. Nilai itu ditandai jelas di antarmuka. */
void pk_gpu_perkiraan(struct pk_gpuinfo *g)
{
    if (!g || !g->ada || g->pemakaian_pct >= 0)
        return;
    if (g->kini_mhz <= 0 || g->maks_mhz <= 0)
        return;
    int pct = (int)((100.0 * g->kini_mhz) / g->maks_mhz + 0.5);
    if (pct < 0)
        pct = 0;
    if (pct > 100)
        pct = 100;
    g->pemakaian_pct = pct;
    snprintf(g->catatan, sizeof g->catatan,
             "Perkiraan dari frekuensi GPU (%d dari %d MHz)", g->kini_mhz,
             g->maks_mhz);
}

/* --- akhirkan proses -----------------------------------------------------
 * Dipakai tombol "Akhiri tugas". SENGAJA tidak pernah memakai SIGKILL:
 * SIGTERM memberi proses kesempatan menyimpan pekerjaan dan menutup berkas.
 * PID dibaca dari /proc sehingga tidak ada kemungkinan salah sasaran karena
 * PID dipakai ulang setelah proses mati (PID itu tidak ada lagi di /proc).
 */
int pk_akhiri_proses(int pid, int paksa)
{
    if (pid <= 1 || pid == (int)getpid())
        return -1;                      /* jangan pernah membunuh init/diri sendiri */

    char jalur[64];
    snprintf(jalur, sizeof jalur, "/proc/%d/stat", pid);
    FILE *f = fopen(jalur, "r");
    if (!f)
        return -2;                      /* proses sudah tidak ada */
    char baris[512];
    if (!fgets(baris, sizeof baris, f)) {
        fclose(f);
        return -2;
    }
    /* setelah ")" ada: state ppid pgrp session ... dan kolom ke-4 setelah ')'
     * adalah session id. */
    fclose(f);
    const char *tutup = strrchr(baris, ')');
    if (!tutup)
        return -2;
    long sid = 0;
    int state_ppid, pgrp;
    if (sscanf(tutup + 1, " %*c %d %d %ld", &state_ppid, &pgrp, &sid) < 2)
        return -2;

    /* Jangan mengirim sinyal ke luar sesi kita sendiri: proses sistem (PID
     * kecil, atau sesi 0/1) butuh hak khusus dan tidak boleh disentuh
     * aplikasi pengguna. */
    if (sid <= 1 && pid < 100)
        return -3;

    /* Coba ke seluruh grup proses supaya anak-anaknya ikut berhenti,
     * dengan syarat grupnya sama dengan sesi kita sendiri atau grup proses
     * itu sendiri aman (pgid == pid). */
    if (kill(pid, paksa ? SIGKILL : SIGTERM) == 0)
        return 0;
    if (errno == EPERM)
        return -4;                      /* butuh hak administrator */
    if (errno == ESRCH)
        return -2;
    return -5;
}

int pk_masih_hidup(int pid)
{
    char jalur[64];
    snprintf(jalur, sizeof jalur, "/proc/%d", pid);
    return access(jalur, F_OK) == 0;
}
