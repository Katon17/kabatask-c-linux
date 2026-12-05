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
            /* major minor nama ...  (nilai pertama = baca, ketiga = tulis) */
            if (sscanf(baris,
                       "%u %u %63s %llu %llu %llu %llu %llu %llu %llu",
                       &major, &minor, nama, &jadi[0], &jadi[1], &jadi[2],
                       &jadi[3], &jadi[4], &jadi[5], &jadi[6]) < 7)
                continue;
            if (!disk_dihitung(nama, NULL))
                continue;
            out->disk_sector_baca += jadi[0];
            out->disk_sector_tulis += jadi[2];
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
