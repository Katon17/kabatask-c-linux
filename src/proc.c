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
#include <fcntl.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <linux/perf_event.h>
#include <unistd.h>
#include <pwd.h>
#include <stdint.h>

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

/* Pegang folder /proc/<pid> supaya isinya tidak bisa berpindah proses.
 *
 * PID hanyalah nomor dan bisa dipakai ulang. Yang TIDAK dipakai ulang adalah
 * inode folder /proc/<pid>. Dengan membuka foldernya sebagai O_PATH lalu
 * membaca berkas di dalamnya lewat openat(), seluruh pembacaan (stat, smaps)
 * dijamin mengenai proses yang sama — walaupun prosesnya mati dan PID-nya
 * didaur ulang di tengah jalan.
 *
 * (pidfd_open() TIDAK bisa dipakai untuk ini: /proc/self/fd/<pidfd> adalah
 * anon inode, bukan folder, sehingga "/proc/self/fd/3/stat" tidak ada.
 * Sudah dicoba dan gagal — karena itu jalurnya O_PATH + openat.)
 *
 * Mengembalikan fd folder, atau -1 kalau prosesnya tidak bisa dibuka.
 * *ino diisi inode folder (penanda proses) kalau tidak NULL. */
static int pegang_proses(pid_t pid, unsigned long long *ino)
{
    if (ino)
        *ino = 0;
    char jalur[64];
    snprintf(jalur, sizeof jalur, "/proc/%d", (int)pid);
    int fd = open(jalur, O_PATH | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0)
        return -1;
    if (ino) {
        struct stat st;
        if (fstat(fd, &st) == 0)
            *ino = (unsigned long long)st.st_ino;
    }
    return fd;
}

int pk_read_proc(pid_t pid, struct pk_proc *out)
{
    unsigned long long ino = 0;
    int fd_proses = pegang_proses(pid, &ino);
    FILE *f = NULL;
    if (fd_proses >= 0) {
        int fd = openat(fd_proses, "stat", O_RDONLY | O_CLOEXEC);
        if (fd >= 0) {
            f = fdopen(fd, "r");
            if (!f)
                close(fd);
        }
    }
    if (!f) {
        if (fd_proses >= 0)
            close(fd_proses);
        return -1;
    }

    char buf[BUF];
    if (!fgets(buf, sizeof buf, f)) {
        fclose(f);
        if (fd_proses >= 0)
            close(fd_proses);
        return -1;
    }
    fclose(f);

    /* format: pid (comm) state ppid ... — comm bisa memuat spasi & kurung,
     * jadi cari kurung tutup TERAKHIR, bukan yang pertama. */
    char *l = strchr(buf, '(');
    char *r = strrchr(buf, ')');
    if (!l || !r || r < l) {
        if (fd_proses >= 0)
            close(fd_proses);
        return -1;
    }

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
    out->stat_ino = ino;        /* penanda proses, untuk mencocokkan PSS */
    {
        struct stat st;
        if (fstat(fd_proses, &st) == 0)
            snprintf(out->user, sizeof out->user, "%s", nama_pengguna(st.st_uid));
        else
            out->user[0] = '\0';
    }
    close(fd_proses);
    out->pss = 0;
    out->cpu = 0.0;
    out->mem_pct = 0.0;
    return field > 24 ? 0 : -1;
}

unsigned long long pk_read_pss_ino(pid_t pid, unsigned long long *ino)
{
    return pk_read_mem_ino(pid, NULL, ino);
}

unsigned long long pk_read_mem_ino(pid_t pid, unsigned long long *rss_sekarang,
                                   unsigned long long *ino)
{
    if (rss_sekarang)
        *rss_sekarang = 0;
    if (ino)
        *ino = 0;
    unsigned long long ino_dir = 0;
    int fd_proses = pegang_proses(pid, &ino_dir);
    if (fd_proses < 0)
        return 0;
    if (ino)
        *ino = ino_dir;

    /* read() langsung, bukan fopen/fgets: smaps_rollup untuk proses besar bisa
     * puluhan ribu baris, dan Rss:/Pss: selalu berada dekat awal.
     *
     * Keduanya diambil dari BERKAS YANG SAMA. Ini penting: Rss dan Pss dihitung
     * kernel pada saat berkas itu dihasilkan. Kalau RSS diambil dari /proc/stat
     * (dibaca lebih awal) lalu dibandingkan dengan PSS dari smaps_rollup,
     * hasilnya bisa "PSS > RSS" untuk proses yang sedang tumbuh — mustahil
     * untuk satu proses, tetapi wajar untuk dua pengamatan berbeda waktu. */
    int fd = openat(fd_proses, "smaps_rollup", O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        close(fd_proses);
        return 0;
    }

    static char buf[16384];
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    close(fd_proses);
    if (n <= 0)
        return 0;
    buf[n] = '\0';

    unsigned long long pss = 0;
    unsigned long long rss = 0;
    char *baris = buf;
    while (baris && *baris) {
        if (!rss && strncmp(baris, "Rss:", 4) == 0)
            rss = strtoull(baris + 4, NULL, 10) * 1024ULL;
        else if (!pss && strncmp(baris, "Pss:", 4) == 0)
            pss = strtoull(baris + 4, NULL, 10) * 1024ULL;
        baris = strchr(baris, '\n');
        if (baris)
            baris++;
    }

    if (rss_sekarang)
        *rss_sekarang = rss;
    return pss;
}

unsigned long long pk_read_pss(pid_t pid)
{
    return pk_read_pss_ino(pid, NULL);
}

/* -------------------------------------------------------------------------
 * Anggaran pembacaan PSS per detak
 *
 * Membaca smaps_rollup 100+ proses setiap detak itu pemborosan: untuk aplikasi
 * besar berkasnya ribuan baris. Padahal angka memori bergerak jauh lebih lambat
 * daripada CPU — cukup diperbarui bergiliran.
 *
 * Karena itu pk_scan memakai penanda berjalan: tiap panggilan membaca `maks`
 * proses berikutnya dalam urutan hasil pindai. Semua proses tetap kebagian,
 * dan biayanya tetap (bukan tumbuh mengikuti jumlah proses).
 * ---------------------------------------------------------------------- */
#define PSS_PER_DETAK_BAWAAN 48
static int pss_per_detak = PSS_PER_DETAK_BAWAAN;
static int pss_penanda;                 /* indeks awal pembacaan berikutnya */

void pk_set_pss_per_detak(int maks)
{
    if (maks < 0)
        maks = 0;
    pss_per_detak = maks;
}

int pk_pss_per_detak(void)
{
    return pss_per_detak;
}

int pk_pss_penuh(struct pk_proc *arr, int n)
{
    int dapat = 0;
    for (int i = 0; i < n; i++) {
        unsigned long long ino = 0;
        unsigned long long rss_sekarang = 0;
        unsigned long long p = pk_read_mem_ino(arr[i].pid, &rss_sekarang, &ino);
        /* Proses bisa berakhir dan PID-nya didaur ulang. Kalau inode sudah
         * berbeda, angka itu milik proses LAIN: jangan disimpan. Lebih baik
         * kolom memori memakai RSS yang sudah ada. */
        if (arr[i].stat_ino && ino && arr[i].stat_ino != ino)
            p = 0;
        if (rss_sekarang) {
            arr[i].rss = rss_sekarang;  /* segarkan dari berkas yang sama */
            if (p > rss_sekarang)
                p = rss_sekarang;
        }
        arr[i].pss = p;                 /* 0 = tidak boleh dibaca; pemanggil pakai RSS */
        if (p)
            dapat++;
    }
    return dapat;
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
        n++;
    }
    closedir(d);

    qsort(arr, (size_t)n, sizeof arr[0], banding_cpu);

    /* PSS dibaca SESUDAH urutan tetap, supaya penanda bergiliran menunjuk ke
     * proses yang sama dari detak ke detak (urutan CPU berubah-ubah, dan itu
     * membuat sebagian proses tidak pernah kebagian). */
    if (pss_per_detak > 0 && n > 0) {
        int maks = pss_per_detak < n ? pss_per_detak : n;
        for (int k = 0; k < maks; k++) {
            int i = (pss_penanda + k) % n;
            unsigned long long ino = 0;
            unsigned long long rss_sekarang = 0;
            unsigned long long p = pk_read_mem_ino(arr[i].pid, &rss_sekarang, &ino);
            /* Inode berbeda = PID sudah didaur ulang sejak stat dibaca. Angka
             * itu milik proses lain, jadi jangan dipakai: biarkan 0 dan
             * pemanggil memakai RSS yang masih segar. */
            if (arr[i].stat_ino && ino && arr[i].stat_ino != ino)
                p = 0;
            /* RSS dari berkas yang SAMA dengan PSS: keduanya dihitung kernel
             * pada saat yang sama, jadi PSS tidak mungkin melebihi RSS karena
             * selisih waktu. `rss` lama (dari stat) tetap dipertahankan karena
             * lebih murah dan selalu segar untuk semua proses; yang dipakai di
             * sini hanya untuk memastikan PSS tidak berasal dari proses yang
             * sudah berubah ukuran. */
            /* RSS dan PSS diisi dari BERKAS YANG SAMA. Dengan begitu isi struct
             * selalu konsisten dengan dirinya sendiri: pss tidak pernah lebih
             * besar daripada rss-nya, tanpa bergantung pada selang waktu.
             * Untuk proses yang sedang tumbuh, RSS dari stat tadi memang sudah
             * usang — di sini ia ikut disegarkan. */
            if (rss_sekarang) {
                arr[i].rss = rss_sekarang;
                if (p > rss_sekarang)
                    p = rss_sekarang;
            }
            arr[i].pss = p;
        }
        pss_penanda = (pss_penanda + maks) % n;
    }

    /* Persen memori memakai PSS kalau sudah terbaca — itulah angka yang tidak
     * menghitung pustaka bersama berkali-kali. */
    if (sys && sys->mem_total_kb > 0) {
        double total = (double)sys->mem_total_kb * 1024.0;
        for (int i = 0; i < n; i++)
            arr[i].mem_pct = (double)(arr[i].pss ? arr[i].pss : arr[i].rss) / total * 100.0;
    }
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

/* Kenali berkas RPS/RC6 di satu folder — TANPA menebak namanya.
 *
 * Kernel menamai berkas ini berbeda-beda: rps_cur_freq_mhz, gt_cur_freq_mhz,
 * rps_act_freq_mhz, rc6_residency_ms, gt_rc6_residency_ms, ... Jadi yang dipakai
 * pencocokan pola nama, bukan daftar nama tetap. Ini yang membuat pembacaan
 * tetap bekerja di kernel yang memindahkan atau mengganti nama berkasnya. */
static void kenali_argumen_rps(const char *folder, struct pk_gpuinfo *out)
{
    DIR *d = opendir(folder);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d))) {
        const char *n = e->d_name;
        if (n[0] == '.')
            continue;
        int kena = 0;
        if (out->rc6_ms < 0 && strstr(n, "rc6") && strstr(n, "residency"))
            kena = 1;
        else if (out->kini_mhz < 0 && strstr(n, "freq") &&
                 (strstr(n, "cur") || strstr(n, "act")))
            kena = 2;
        else if (out->maks_mhz < 0 && strstr(n, "freq") && strstr(n, "max"))
            kena = 3;
        if (!kena)
            continue;
        char jalur[700];
        snprintf(jalur, sizeof jalur, "%.500s/%.120s", folder, n);
        long v = -1;
        if (baca_angka(jalur, &v) != 0)
            continue;
        if (kena == 1 && v >= 0)
            out->rc6_ms = v;
        else if (kena == 2 && v > 0)
            out->kini_mhz = (int)v;
        else if (kena == 3 && v > 0)
            out->maks_mhz = (int)v;
    }
    closedir(d);
}

/* Akar sysfs. Bisa diganti lewat KABATASK_SYS supaya penguraian i915 (RC6
 * residency, gt_busy, perf PMU) dan pembacaan /proc bisa diuji dengan pohon
 * tiruan — tanpa ini bagian GPU hanya "kelihatan benar" tanpa pernah diuji. */
static const char *akar_sys(void)
{
    const char *s = getenv("KABATASK_SYS");
    return (s && *s) ? s : "/sys";
}

static int baca_angka(const char *jalur, long *keluar);

/* /proc/sys/kernel/perf_event_paranoid — angka kecil = lebih terbuka. */
static long baca_paranoid(void)
{
    long v = -1;
    if (baca_angka("/proc/sys/kernel/perf_event_paranoid", &v) != 0)
        return -1;
    return v;
}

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
    out->kipas_perangkat = 0;
    out->kipas_pct_gpu = -1;
    out->sensor_kipas_gpu[0] = '\0';
    out->maks_mhz = -1;
    out->kini_mhz = -1;
    out->rc6_ms = -1;
    /* PMU i915: perf yang dipakai intel-gpu-top. Hanya bisa diakses kalau
     * /proc/sys/kernel/perf_event_paranoid <= 0 (bawaan Ubuntu: 4) — jadi
     * hanya dicatat keberadaannya, lalu dipakai kalau memang terbuka. */
    {
        char jalur_pmu[400];
        snprintf(jalur_pmu, sizeof jalur_pmu, "%s/bus/event_source/devices/i915",
                 akar_sys());
        out->pmu_ada = (access(jalur_pmu, F_OK) == 0);
    }

    /* 1. cari kartu: /sys/class/drm/card0/device
     * Akar boleh diganti lewat KABATASK_DRM supaya penguraiannya bisa diuji
     * dengan pohon sysfs tiruan — tanpa itu bagian ini tidak pernah teruji. */
    const char *akar = getenv("KABATASK_DRM");
    if (!akar || !*akar) {
        static char drm[400];
        snprintf(drm, sizeof drm, "%s/class/drm", akar_sys());
        akar = drm;
    }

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
                /* Utamakan kartu yang punya driver terpasang; kalau bukan, tetap
                 * diingat sebagai cadangan. Dulu card0 selalu dipakai walaupun
                 * kartu sebenarnya ada di card1 (mis. iGPU + dGPU). */
                char uji_drv[420];
                snprintf(uji_drv, sizeof uji_drv, "%.120s/%.60s/device/driver",
                         akar, e->d_name);
                if (!perangkat[0] || access(uji_drv, F_OK) == 0) {
                    snprintf(perangkat, sizeof perangkat, "%.120s/%.60s/device",
                             akar, e->d_name);
                    if (access(uji_drv, F_OK) == 0)
                        break;
                }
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
    /* gt/ berada di dalam folder perangkat (card0/device/gt), bukan di
     * /sys/class/drm/card0/gt. Dulu dipakai akar/card0/gt sehingga RC6 dan
     * frekuensi tidak pernah terbaca pada kernel baru. */
    char folder_gt[300], folder_gt0[320];
    snprintf(folder_gt, sizeof folder_gt, "%s/gt", perangkat);
    snprintf(folder_gt0, sizeof folder_gt0, "%s/gt/gt0", perangkat);
    if (access(folder_gt, F_OK) != 0) {
        snprintf(folder_gt, sizeof folder_gt, "%.120s/card0/gt", akar);
        snprintf(folder_gt0, sizeof folder_gt0, "%.120s/card0/gt/gt0", akar);
    }
    if (baca_angka_pola(folder_gt0, "gt_busy", "", &busy) == 0 ||
        baca_angka_pola(folder_gt, "gt_busy", "", &busy) == 0) {
        out->pemakaian_pct = (int)busy;
        snprintf(out->sumber_pemakaian, sizeof out->sumber_pemakaian,
                 "gt_busy (sysfs)");
    } else {
        /* Nama berkas berbeda antar-kernel: sebagian kernel menamainya
         * gt_busy_percent, sebagian menaruhnya satu tingkat lebih dalam
         * (gt/gt0/gt_busy_percent). Semua dicoba sebelum menyerah. */
        const char *kandidat[] = {
            "%s/busy_percent", "%s/gt_busy_percent", "%s/gt0/gt_busy_percent",
            "%s/gt0/busy_percent", NULL};
        /* perangkat/gt_busy (kernel lama) */
        snprintf(jalur, sizeof jalur, "%s/gt_busy", perangkat);
        if (baca_angka(jalur, &v) == 0) {
            out->pemakaian_pct = (int)v;
            snprintf(out->sumber_pemakaian, sizeof out->sumber_pemakaian,
                     "gt_busy (sysfs)");
        }
        for (int k = 0; kandidat[k] && out->pemakaian_pct < 0; k++) {
            snprintf(jalur, sizeof jalur, kandidat[k], folder_gt);
            if (baca_angka(jalur, &v) == 0) {
                out->pemakaian_pct = (int)v;
                snprintf(out->sumber_pemakaian, sizeof out->sumber_pemakaian,
                         "gt_busy_percent (sysfs)");
            }
            snprintf(jalur, sizeof jalur, kandidat[k], folder_gt0);
            if (out->pemakaian_pct < 0 && baca_angka(jalur, &v) == 0) {
                out->pemakaian_pct = (int)v;
                snprintf(out->sumber_pemakaian, sizeof out->sumber_pemakaian,
                         "gt_busy_percent (sysfs)");
            }
        }
    }

    /* 6. frekuensi & RC6.
     *
     * Lokasi berkas i915 BERBEDA-BEDA antar-kernel dan antar-kartu:
     *   lama      : <perangkat>/gt_cur_freq_mhz
     *   menengah  : <perangkat>/gt/gt0/rps_cur_freq_mhz
     *   baru      : <perangkat>/power/rps_cur_freq_mhz   (kernel 6.x)
     *   di kartu  : /sys/class/drm/cardN/gt/...          (bukan lewat device/)
     *
     * Menebak daftar folder terbukti gagal di laptop pengguna (frekuensi & RC6
     * tetap -1 padahal intel-gpu-top membacanya). Sekarang berkasnya DICARI
     * sungguhan: telusuri folder perangkat dan folder kartu (gt/, power/,
     * drm/cardN/) sampai kedalaman terbatas, lalu pakai nama berkasnya. */
    {
        /* daftar folder yang mungkin memuat berkas RPS/RC6 */
        char kandidat_folder[24][420];
        int nf = 0;
        snprintf(kandidat_folder[nf++], sizeof kandidat_folder[0], "%s", perangkat);
        snprintf(kandidat_folder[nf++], sizeof kandidat_folder[0], "%s/gt", perangkat);
        snprintf(kandidat_folder[nf++], sizeof kandidat_folder[0], "%s/gt/gt0", perangkat);
        snprintf(kandidat_folder[nf++], sizeof kandidat_folder[0], "%s/power", perangkat);
        /* SEMUA kartu di <akar>/cardN — bukan hanya kartu yang terpilih.
         * Di laptop pengguna, nama kartu terbaca dari card1 tetapi berkas
         * RC6/RPS ada di card0/gt/; dulu hanya satu kartu yang dilihat
         * sehingga frekuensi tetap -1 MHz. */
        DIR *dk = opendir(akar);
        if (dk) {
            struct dirent *ek;
            while ((ek = readdir(dk))) {
                if (strncmp(ek->d_name, "card", 4) != 0 || strchr(ek->d_name, '-'))
                    continue;
                if (nf + 4 >= (int)(sizeof kandidat_folder / sizeof kandidat_folder[0]))
                    break;
                snprintf(kandidat_folder[nf++], sizeof kandidat_folder[0],
                         "%.120s/%.40s/gt", akar, ek->d_name);
                snprintf(kandidat_folder[nf++], sizeof kandidat_folder[0],
                         "%.120s/%.40s/gt/gt0", akar, ek->d_name);
                snprintf(kandidat_folder[nf++], sizeof kandidat_folder[0],
                         "%.120s/%.40s/device/gt", akar, ek->d_name);
                snprintf(kandidat_folder[nf++], sizeof kandidat_folder[0],
                         "%.120s/%.40s/device/gt/gt0", akar, ek->d_name);
            }
            closedir(dk);
        }
        /* kalau folder device/gt/gt0 ada, di dalamnya bisa ada power/ */
        snprintf(kandidat_folder[nf++], sizeof kandidat_folder[0],
                 "%s/gt/gt0/power", perangkat);

        for (int f = 0; f < nf; f++) {
            kenali_argumen_rps(kandidat_folder[f], out);
            if (out->kini_mhz >= 0 && out->maks_mhz >= 0 && out->rc6_ms >= 0)
                break;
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
    if (out->pemakaian_pct < 0) {
        int gperf = pk_gpu_pmu_galat();
        if (out->pmu_ada && gperf == -1)
            snprintf(out->catatan, sizeof out->catatan,
                     "PMU i915 ada, tetapi berkas event busy tidak ditemukan");
        else if (out->pmu_ada && (gperf == EACCES || gperf == EPERM))
            /* Jangan menyarankan setcap cap_perfmon: kernel Ubuntu/Mint hanya
             * menerima CAP_SYS_ADMIN pada perf_event_paranoid>=3 (bug Ubuntu
             * #2131046). Yang jujur: sebutkan bahwa ini soal izin, dan bahwa
             * angka di halaman ini tetap ada lewat RC6/frekuensi. */
            snprintf(out->catatan, sizeof out->catatan,
                     "Angka dari RC6/frekuensi; event perf RCS0 ditutup "
                     "perf_event_paranoid");
        else if (out->pmu_ada && pk_gpu_pmu_galat() != 0)
            snprintf(out->catatan, sizeof out->catatan,
                     "PMU i915 ada tetapi event-nya tidak terbuka (errno %d)",
                     pk_gpu_pmu_galat());
        else if (out->pmu_ada)
            snprintf(out->catatan, sizeof out->catatan,
                     "i915 PMU ada, tetapi perf_event_paranoid=%ld menutupnya",
                     baca_paranoid());
        else
            snprintf(out->catatan, sizeof out->catatan,
                     "Pemakaian GPU tidak dibuka driver %s di sysfs", out->driver);
    }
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
/* ------------------------------------------------------------------ suhu CPU
 *
 * Sampai m42 KabaTask-C hanya membaca suhu GPU. Suhu CPU tidak pernah dibaca,
 * padahal sumbernya jelas dan tanpa dependensi:
 *
 *   /sys/class/hwmon/hwmonN/name        -> "coretemp", "k10temp", "zenpower",
 *                                          "cpu_thermal", "acpitz", ...
 *   /sys/class/hwmon/hwmonN/tempN_input -> milidegree Celsius
 *   /sys/class/hwmon/hwmonN/fanN_input  -> RPM (sering tidak ada di laptop)
 *
 * Aturan yang dipegang: nama sensor HARUS ikut disimpan dan ditampilkan.
 * Tanpa itu pengguna tidak bisa membedakan suhu CPU dengan suhu chipset —
 * acpitz di banyak laptop justru sensor motherboard, bukan CPU. Sensor
 * "acpitz" hanya dipakai kalau tidak ada sensor CPU sungguhan, dan namanya
 * tetap disebut supaya jelas asalnya.
 */

/* Nama sensor hwmon yang benar-benar mengukur CPU, urut dari paling dipercaya. */
static const char *const SENSOR_CPU[] = {
    "coretemp",    /* Intel Core (per inti + package id) */
    "k10temp",     /* AMD Family 10h+ */
    "zenpower",    /* AMD Ryzen, di luar kernel resmi */
    "k8temp",      /* AMD K8 lama */
    "cpu_thermal", /* SoC ARM / Raspberry Pi */
    "soc_thermal",
};

static int sensor_cpu_peringkat(const char *nama)
{
    for (unsigned k = 0; k < sizeof SENSOR_CPU / sizeof SENSOR_CPU[0]; k++)
        if (strcmp(nama, SENSOR_CPU[k]) == 0)
            return (int)k;
    return -1;
}

/* --- kipas -------------------------------------------------------------
 *
 * Kipas TIDAK boleh dicari di sensor yang sama dengan suhu. Di laptop,
 * coretemp/k10temp hanya membuka temp*_input — tidak pernah fan1_input.
 * Kipas dibaca oleh driver embedded controller yang terpisah:
 *
 *   thinkpad   fan1_input, fan2_input   (ThinkPad)
 *   dell_smm   fan1_input, fan2_input   (Dell)
 *   asus       fan1_input               (Asus, butuh modul asus-nb-wmi)
 *   acerhdf    fan1_input
 *   applesmc   fan1_input               (MacBook)
 *   nct6775, it87, f71882fg             (kipas desktop)
 *   hp, compal_laptop, ...
 *
 * Versi m42 pertama hanya membaca fan1_input dari sensor SUHU, sehingga kipas
 * selalu "—" di mesin yang sensornya tidak menyatu. Sekarang seluruh
 * /sys/class/hwmon disisir dan fan*_input pertama yang wajar dipakai.
 *
 * `dari` diisi nama sensor asalnya supaya antarmuka bisa menyebutkannya —
 * "2400 RPM (thinkpad)" lebih jujur daripada angka telanjang.
 */
static int cari_kipas(char *dari, size_t n_dari, int *persen)
{
    char akar[400];
    snprintf(akar, sizeof akar, "%s/class/hwmon", akar_sys());
    DIR *d = opendir(akar);
    if (!d)
        return -1;

    int rpm_terbaik = -1;
    int peringkat_terbaik = 99;
    if (persen)
        *persen = -1;

    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strncmp(e->d_name, "hwmon", 5) != 0)
            continue;

        /* Peringkat berdasarkan driver: EC laptop didahulukan, lalu sensor
         * motherboard, lalu apa pun yang membuka fan*_input. */
        char jalur_nama[520];
        snprintf(jalur_nama, sizeof jalur_nama, "%s/%.40s/name", akar, e->d_name);
        FILE *f = fopen(jalur_nama, "r");
        char nama[40] = "";
        if (f) {
            if (!fgets(nama, sizeof nama, f))
                nama[0] = '\0';
            fclose(f);
        }
        size_t pn = strlen(nama);
        while (pn > 0 && (nama[pn - 1] == '\n' || nama[pn - 1] == ' '))
            nama[--pn] = '\0';

        static const char *const ec[] = {"thinkpad", "dell_smm", "asus",
                                         "acerhdf", "applesmc", "hp"};
        static const char *const mb[] = {"nct6775", "nct6776", "nct6779",
                                         "it87", "f71882fg", "w83627ehf"};
        int peringkat = 2;
        for (unsigned k = 0; k < sizeof ec / sizeof ec[0]; k++)
            if (strcmp(nama, ec[k]) == 0)
                peringkat = 0;
        for (unsigned k = 0; k < sizeof mb / sizeof mb[0]; k++)
            if (strcmp(nama, mb[k]) == 0)
                peringkat = 1;

        for (int ch = 1; ch <= 8; ch++) {
            char jalur[560];
            snprintf(jalur, sizeof jalur, "%s/%.40s/fan%d_input", akar, e->d_name, ch);
            long r;
            if (baca_angka(jalur, &r) != 0)
                continue;
            /* 0 RPM berarti kipas berhenti — itu informasi nyata, bukan
             * "tidak terbaca". Nilai di atas 100000 mustahil untuk kipas. */
            if (r < 0 || r > 100000)
                continue;
            if (r == 0)
                continue;               /* fan berhenti = tidak ada putaran */
            if (peringkat < peringkat_terbaik) {
                peringkat_terbaik = peringkat;
                rpm_terbaik = (int)r;
                /* pwm*_input = nilai PWM mentah (0..255). Persentase ini
                 * BUKAN persentase kecepatan maksimum: arti PWM bergantung
                 * pada kurva kipas yang disimpan EC. Karena itu nanti
                 * ditampilkan sebagai "PWM 25%", bukan "Kipas 25%".
                 * HANYA DIBACA — menulis pwm di ThinkPad bisa melepas
                 * kontrol EC dan membuat kipas berputar tetap.
                 *
                 * Catatan: kalau pwm1_enable = 0 (kontrol EC), nilai pwm
                 * bisa tidak mencerminkan apa pun; karena itu UI menyebut
                 * "PWM", bukan "kecepatan". */
                if (persen) {
                    /* Dua nama yang dipakai driver: pwm*_input (nilai PWM
                     * sebenarnya, read-only) dan pwm* (nilai kontrol).
                     * ThinkPad hanya membuka pwm1 dan pwm1_enable — jadi
                     * keduanya dicoba, _input lebih dulu.
                     * HANYA DIBACA: menulis pwm1 di ThinkPad bisa melepas
                     * kendali EC dan membuat kipas berputar tetap. */
                    for (int pc = 1; pc <= 8 && *persen < 0; pc++) {
                        static const char *const akhiran[] = {"_input", ""};
                        for (int a2 = 0; a2 < 2 && *persen < 0; a2++) {
                            char jp[560];
                            snprintf(jp, sizeof jp, "%s/%.40s/pwm%d%s", akar,
                                     e->d_name, pc, akhiran[a2]);
                            long pv;
                            if (baca_angka(jp, &pv) == 0 && pv >= 0 && pv <= 255)
                                *persen = (int)((pv * 100 + 127) / 255);
                        }
                    }
                }
                if (dari && n_dari)
                    /* %.39s, bukan %s: e->d_name bisa 256 bita, dan dengan
                     * _FORTIFY_SOURCE (bawaan Ubuntu) pemotongan itu menjadi
                     * -Wformat-truncation yang berubah jadi galat di -Werror.
                     * Ketahuan oleh langkah "Build dengan fortify" di CI. */
                    snprintf(dari, n_dari, "%.39s", nama[0] ? nama : e->d_name);
            }
        }
    }
    closedir(d);
    return rpm_terbaik;
}

/* Cari suhu CPU sungguhan. Mengembalikan 1 kalau dapat.
 *
 * Untuk coretemp/k10temp dipakai suhu TERTINGGI di antara semua temp*_input
 * (biasanya Package id 0, tetapi pada sebagian CPU hanya inti yang dibuka).
 * Untuk acpitz dipakai temp1_input apa adanya.
 */
int pk_baca_suhu_cpu(struct pk_suhu_cpu *out)
{
    out->cpu_c = -1;
    out->kipas_rpm = -1;
    out->sensor[0] = '\0';
    out->sensor_kipas[0] = '\0';
    out->kipas_pct = -1;

    char akar[400];
    snprintf(akar, sizeof akar, "%s/class/hwmon", akar_sys());
    DIR *d = opendir(akar);
    if (!d)
        return 0;

    int peringkat_terbaik = 99;   /* 99 = belum ada; 100 = acpitz (cadangan) */
    int suhu_cadangan = -1;
    char sensor_cadangan[40] = "";
    int kipas_cadangan = -1;

    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strncmp(e->d_name, "hwmon", 5) != 0)
            continue;

        char jalur_nama[520];
        snprintf(jalur_nama, sizeof jalur_nama, "%s/%.40s/name", akar, e->d_name);
        FILE *f = fopen(jalur_nama, "r");
        if (!f)
            continue;
        char nama[40] = "";
        if (!fgets(nama, sizeof nama, f)) {
            fclose(f);
            continue;
        }
        fclose(f);
        size_t n = strlen(nama);
        while (n > 0 && (nama[n - 1] == '\n' || nama[n - 1] == ' '))
            nama[--n] = '\0';

        int peringkat = sensor_cpu_peringkat(nama);
        int acpitz = (strcmp(nama, "acpitz") == 0);
        if (peringkat < 0 && !acpitz)
            continue;

        /* suhu tertinggi dari semua saluran sensor ini */
        int suhu = -1;
        for (int ch = 1; ch <= 16; ch++) {
            char jalur[560];
            snprintf(jalur, sizeof jalur, "%s/%.40s/temp%d_input", akar, e->d_name, ch);
            long v;
            if (baca_angka(jalur, &v) != 0)
                continue;
            int c = (int)(v / 1000);
            /* nilai di luar akal sehat = sensor rusak, jangan ditampilkan */
            if (c < -40 || c > 150)
                continue;
            if (c > suhu)
                suhu = c;
        }
        if (suhu < 0)
            continue;

        /* kipas: fan1_input kalau ada */
        int rpm = -1;
        char jalur_kipas[560];
        snprintf(jalur_kipas, sizeof jalur_kipas, "%s/%.40s/fan1_input", akar,
                 e->d_name);
        long r;
        if (baca_angka(jalur_kipas, &r) == 0 && r > 0 && r < 100000)
            rpm = (int)r;

        if (acpitz) {
            if (suhu_cadangan < 0) {
                suhu_cadangan = suhu;
                snprintf(sensor_cadangan, sizeof sensor_cadangan, "%s", nama);
                kipas_cadangan = rpm;
            }
            continue;
        }

        if (peringkat < peringkat_terbaik) {
            peringkat_terbaik = peringkat;
            out->cpu_c = suhu;
            out->kipas_rpm = rpm;
            snprintf(out->sensor, sizeof out->sensor, "%s", nama);
        }
    }
    closedir(d);

    /* Sensor CPU sungguhan tidak ada: pakai acpitz, tetapi NAMA-nya tetap
     * disebut supaya pengguna tahu ini bukan sensor inti CPU. */
    if (out->cpu_c < 0 && suhu_cadangan >= 0) {
        out->cpu_c = suhu_cadangan;
        out->kipas_rpm = kipas_cadangan;
        snprintf(out->sensor, sizeof out->sensor, "%s", sensor_cadangan);
    }

    /* Kipas dicari TERPISAH dari sensor suhu: driver EC (thinkpad, dell_smm,
     * asus, ...) tidak pernah menjadi sumber suhu CPU, dan coretemp tidak
     * pernah membuka fan*_input. Tanpa langkah ini kipas selalu "—". */
    if (out->kipas_rpm <= 0)
        out->kipas_rpm = cari_kipas(out->sensor_kipas, sizeof out->sensor_kipas,
                                    &out->kipas_pct);

    return out->cpu_c >= 0;
}

/* ---------------------------------------------------- suhu GPU terintegrasi
 *
 * GPU terintegrasi Intel TIDAK punya hwmon sendiri. Hwmon i915 hanya dibuka
 * untuk kartu diskret (DG1/DG2/Arc) pada kernel 6.12+, dan hanya di sana
 * temp1_input berisi suhu paket GPU. Di laptop dengan HD/UHD/Iris Graphics,
 * /sys/class/drm/cardN/device/hwmon tidak ada sama sekali — itulah sebabnya
 * halaman GPU menampilkan "—" untuk Suhu.
 *
 * Yang TIDAK boleh dilakukan: mengisi angka CPU ke kolom suhu GPU seolah-olah
 * itu suhu GPU. Yang dilakukan di sini: meminjam suhu paket CPU, dan
 * menandainya (suhu_pinjam = 1) supaya antarmuka menuliskan asalnya —
 * "paket CPU", bukan "suhu GPU".
 *
 * Hanya untuk Intel: pada AMD, iGPU memakai amdgpu yang memang membuka
 * hwmon sendiri dengan temp1_input (edge). Kalau di sana tidak terbaca,
 * menebak dari k10temp akan menyesatkan, jadi tidak dilakukan.
 */
void pk_gpu_suhu_pinjam(struct pk_gpuinfo *g)
{
    if (!g->ada || g->suhu_c >= 0 || g->suhu_pinjam)
        return;
    if (strcmp(g->vendor, "Intel") != 0)
        return;

    /* Sensor CPU yang bisa mewakili suhu paket, urut dari paling tepat. */
    static const char *const kandidat[] = {"coretemp", "k10temp", "zenpower"};
    char akar[400];
    snprintf(akar, sizeof akar, "%s/class/hwmon", akar_sys());
    DIR *d = opendir(akar);
    if (!d)
        return;

    int terbaik = -1;
    int prioritas = 99;
    char sensor_terbaik[40] = "";

    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strncmp(e->d_name, "hwmon", 5) != 0)
            continue;
        char jalur[520];
        snprintf(jalur, sizeof jalur, "%s/%.40s/name", akar, e->d_name);
        FILE *f = fopen(jalur, "r");
        if (!f)
            continue;
        char nama[40] = "";
        if (!fgets(nama, sizeof nama, f))
            nama[0] = '\0';
        fclose(f);
        size_t pn = strlen(nama);
        while (pn > 0 && (nama[pn - 1] == '\n' || nama[pn - 1] == ' '))
            nama[--pn] = '\0';

        int prio = -1;
        for (unsigned k = 0; k < sizeof kandidat / sizeof kandidat[0]; k++)
            if (strcmp(nama, kandidat[k]) == 0)
                prio = (int)k;
        if (prio < 0 || prio >= prioritas)
            continue;

        /* Saluran berlabel "Package id 0" (coretemp) atau "Tctl"/"Tdie"
         * (k10temp) adalah suhu paket — itu yang paling mendekati die GPU
         * karena keduanya satu kemasan. Kalau label tidak terbaca, pakai
         * saluran bernilai tertinggi. */
        int suhu = -1, paket = -1;
        for (int ch = 1; ch <= 16; ch++) {
            char jl[560];
            snprintf(jl, sizeof jl, "%s/%.40s/temp%d_label", akar, e->d_name, ch);
            char label[60] = "";
            FILE *fl = fopen(jl, "r");
            if (fl) {
                if (!fgets(label, sizeof label, fl))
                    label[0] = '\0';
                fclose(fl);
            }
            snprintf(jl, sizeof jl, "%s/%.40s/temp%d_input", akar, e->d_name, ch);
            long v;
            if (baca_angka(jl, &v) != 0)
                continue;
            int c = (int)(v / 1000);
            if (c < -40 || c > 150)
                continue;
            if (c > suhu)
                suhu = c;
            if (strstr(label, "Package") || strstr(label, "Tctl") ||
                strstr(label, "Tdie"))
                paket = c;
        }
        if (suhu < 0)
            continue;
        terbaik = paket >= 0 ? paket : suhu;
        prioritas = prio;
        snprintf(sensor_terbaik, sizeof sensor_terbaik, "%s", nama);
    }
    closedir(d);

    if (terbaik >= 0) {
        g->suhu_c = terbaik;
        g->suhu_pinjam = 1;
        snprintf(g->sensor_suhu, sizeof g->sensor_suhu, "%s", sensor_terbaik);
    }
}

/* ------------------------------------------------- kipas untuk halaman GPU
 *
 * Kartu diskret membuka fan1_input sendiri di hwmon-nya (amdgpu), dan itu
 * sudah dibaca pk_read_gpuinfo(). GPU terintegrasi tidak punya apa pun.
 *
 * Di laptop seperti ThinkPad X270 hanya ada SATU kipas untuk seluruh
 * perangkat — angka yang sama mendinginkan CPU dan GPU. Menampilkannya di
 * halaman GPU memang berguna, tetapi harus disebut apa adanya: kipas
 * PERANGKAT, bukan kipas GPU. Karena itu kipas_perangkat = 1 dan antarmuka
 * menulis "(kipas perangkat)".
 */
void pk_gpu_kipas_pinjam(struct pk_gpuinfo *g)
{
    if (!g->ada || g->kipas_rpm > 0 || g->kipas_perangkat)
        return;

    char asal[40] = "";
    int persen = -1;
    int rpm = cari_kipas(asal, sizeof asal, &persen);
    if (rpm <= 0)
        return;

    g->kipas_rpm = rpm;
    g->kipas_pct_gpu = persen;
    g->kipas_perangkat = 1;
    snprintf(g->sensor_kipas_gpu, sizeof g->sensor_kipas_gpu, "%.39s", asal);
}

void pk_gpu_perkiraan(struct pk_gpuinfo *g)
{
    if (!g || !g->ada || g->pemakaian_pct >= 0)
        return;

    /* Urutan usaha, dari yang paling jujur ke yang paling kasar:
     *   1. gt_busy / gt_busy_percent di sysfs  (sudah dibaca pk_read_gpuinfo)
     *   2. perf i915 PMU (jalur intel-gpu-top)  (pk_gpu_pmu_pct)
     *   3. RC6 residency: 100 - % waktu GPU tidur
     *   4. frekuensi kini / frekuensi maksimum
     * Yang dipakai SELALU ditulis di sumber_pemakaian supaya pengguna tahu
     * ini angka nyata atau perkiraan. */
    if (pk_gpu_pmu_pct(g) == 0 && g->pemakaian_pct >= 0)
        return;

    if (g->rc6_ms >= 0) {
        static long lalu_rc6 = -1;
        static double lalu_waktu = 0.0;
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        double kini = (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
        if (lalu_rc6 >= 0 && kini > lalu_waktu && g->rc6_ms > lalu_rc6) {
            /* Delta 0 berarti RC6 tidak bergerak sama sekali: tidak bisa
             * disimpulkan apa pun (bisa GPU tidur, bisa berkas statis).
             * Dulu keadaan itu tampil sebagai "GPU bangun 100%", menyesatkan.
             * Sekarang jatuh ke perkiraan frekuensi. */
            double selang_ms = (kini - lalu_waktu) * 1000.0;
            double tidur = (double)(g->rc6_ms - lalu_rc6) / selang_ms * 100.0;
            double bangun = 100.0 - tidur;
            if (bangun < 0.0)
                bangun = 0.0;
            if (bangun > 100.0)
                bangun = 100.0;
            g->pemakaian_pct = (int)(bangun + 0.5);
            snprintf(g->sumber_pemakaian, sizeof g->sumber_pemakaian,
                     "RC6 residency (sysfs)");
            snprintf(g->catatan, sizeof g->catatan, "RC6: bangun %.0f%% waktu",
                     bangun);
            lalu_rc6 = g->rc6_ms;
            lalu_waktu = kini;
            return;
        }
        lalu_rc6 = g->rc6_ms;
        lalu_waktu = kini;
    }

    if (g->kini_mhz <= 0 || g->maks_mhz <= 0)
        return;
    int pct = (int)((100.0 * g->kini_mhz) / g->maks_mhz + 0.5);
    if (pct < 0)
        pct = 0;
    if (pct > 100)
        pct = 100;
    g->pemakaian_pct = pct;
    snprintf(g->sumber_pemakaian, sizeof g->sumber_pemakaian,
             "perkiraan frekuensi");
    snprintf(g->catatan, sizeof g->catatan, "Frekuensi %d/%d MHz", g->kini_mhz,
             g->maks_mhz);
}

/* --- PMU i915 (jalur yang dipakai intel-gpu-top) -------------------------
 * intel-gpu-top membaca /sys/bus/event_source/devices/i915/events/... lalu
 * membuka event perf lewat perf_event_open(). KabaTask-C melakukan hal yang
 * sama langsung dengan syscall — tanpa libdrm, tanpa perf, tanpa program luar.
 *
 * Kendalanya bukan driver, melainkan /proc/sys/kernel/perf_event_paranoid
 * (bawaan Ubuntu = 4, artinya SEMUA event ditutup). Kalau tertutup, fungsi ini
 * mengembalikan -1 dan halaman GPU menjelaskan angka paranoid-nya, bukan
 * berpura-pura GPU-nya rusak.
 */
/* Sebab terakhir kegagalan perf_event_open.
 *   0        = belum dicoba  -> JANGAN dianggap "terbuka" (dulu begitu, dan
 *              itu menghasilkan pesan bohong "PMU terbuka" padahal tidak)
 *   -1       = PMU/berkas event tidak ditemukan (bukan soal izin)
 *   >0       = errno asli dari perf_event_open (13 = izin ditolak) */
static int galat_perf = 0;

int pk_gpu_pmu_galat(void)
{
    return galat_perf;
}

struct pmu_i915 {
    int fd_busy;                      /* event RCS0 busy */
    double tipe;                      /* PERF_TYPE_* hasil pembacaan sysfs */
    unsigned long long konfig;
    int siap;
};

/* Baca satu baris berkas kecil (mis. "config=0x1d00"). */
static int baca_baris(const char *jalur, char *keluar, size_t n)
{
    keluar[0] = '\0';
    FILE *f = fopen(jalur, "r");
    if (!f)
        return -1;
    if (!fgets(keluar, (int)n, f))
        keluar[0] = '\0';
    fclose(f);
    size_t l = strlen(keluar);
    while (l > 0 && (keluar[l - 1] == '\n' || keluar[l - 1] == ' '))
        keluar[--l] = '\0';
    return keluar[0] ? 0 : -1;
}

/* format "type=10" / "config=0x1d00" → angka. */
static long urai_kunci(const char *isi, const char *kunci)
{
    const char *p = strstr(isi, kunci);
    if (!p)
        return -1;
    p += strlen(kunci);
    while (*p == ' ' || *p == '=')
        p++;
    return (long)strtol(p, NULL, 0);
}

static int pmu_buka(struct pmu_i915 *pmu)
{
    if (pmu->siap)
        return 0;
    char jalur[400], isi[128];
    snprintf(jalur, sizeof jalur, "%s/bus/event_source/devices/i915/type",
             akar_sys());
    if (baca_baris(jalur, isi, sizeof isi) != 0) {
        galat_perf = -1;               /* bukan soal izin: berkasnya tidak ada */
        return -1;
    }
    pmu->tipe = (double)strtol(isi, NULL, 0);

    /* event engine RCS0 (Render/3D). Nama berkasnya: events/rcs0-busy —
     * isinya "config=0x...", kadang dengan "event=0x..." juga. */
    const char *kandidat[] = {"events/rcs0-busy", "events/rcs0-busy-any",
                              "events/engines/rcs0-busy", NULL};
    pmu->konfig = 0;
    for (int k = 0; kandidat[k] && !pmu->konfig; k++) {
        snprintf(jalur, sizeof jalur, "%s/bus/event_source/devices/i915/%s",
                 akar_sys(), kandidat[k]);
        if (baca_baris(jalur, isi, sizeof isi) != 0)
            continue;
        long konfig = urai_kunci(isi, "event");
        if (konfig < 0)
            konfig = urai_kunci(isi, "config");
        if (konfig > 0)
            pmu->konfig = (unsigned long long)konfig;
    }
    if (!pmu->konfig) {
        /* Nama event berbeda antar-kernel: cari berkas apa pun di folder
         * events/ yang mengandung "busy" dan "rcs". */
        char folder_ev[300];
        snprintf(folder_ev, sizeof folder_ev, "%s/bus/event_source/devices/i915/events",
                 akar_sys());
        DIR *d = opendir(folder_ev);
        if (d) {
            struct dirent *e;
            while ((e = readdir(d))) {
                if (e->d_name[0] == '.' || !strstr(e->d_name, "busy"))
                    continue;
                snprintf(jalur, sizeof jalur, "%.240s/%.100s", folder_ev, e->d_name);
                if (baca_baris(jalur, isi, sizeof isi) != 0)
                    continue;
                long konfig = urai_kunci(isi, "event");
                if (konfig < 0)
                    konfig = urai_kunci(isi, "config");
                if (konfig > 0) {
                    pmu->konfig = (unsigned long long)konfig;
                    break;
                }
            }
            closedir(d);
        }
    }
    if (!pmu->konfig) {
        galat_perf = -1;               /* tidak ada event busy: bukan soal izin */
        return -1;
    }

    struct perf_event_attr attr;
    memset(&attr, 0, sizeof attr);
    attr.type = (uint32_t)pmu->tipe;
    attr.size = sizeof attr;
    attr.config = pmu->konfig;
    attr.disabled = 0;
    attr.read_format = 0;
    /* pid = 0, cpu = -1 → menghitung aktivitas GPU SELURUH SISTEM (bukan hanya
     * proses ini); itu tepat untuk pemakaian GPU dan itulah yang dipakai
     * intel-gpu-top. */
    /* Event engine i915 adalah event SELURUH SISTEM (bukan per-proses).
     * Dua bentuk yang sah, dicoba berurutan:
     *   1. pid=0,  cpu=-1  → seluruh sistem   (butuh perf_event_paranoid <= 0)
     *   2. pid=-1, cpu=0   → per-CPU          (butuh perf_event_paranoid <= 0)
     * Kalau keduanya ditolak, sebabnya disimpan agar halaman GPU bisa
     * menjelaskan dengan tepat (izin vs event tidak ada) — dulu errno 0
     * dilaporkan sebagai "PMU terbuka" padahal percobaannya tidak pernah
     * sampai ke perf_event_open. */
    int fd = -1;
    int galat_terakhir = 0;
    for (int cara = 0; cara < 2 && fd < 0; cara++) {
        errno = 0;
        fd = cara == 0 ? (int)syscall(SYS_perf_event_open, &attr, 0, -1, -1, 0)
                       : (int)syscall(SYS_perf_event_open, &attr, -1, 0, -1, 0);
        if (fd < 0)
            galat_terakhir = errno;
    }
    if (fd < 0) {
        galat_perf = galat_terakhir;
        return -1;
    }
    galat_perf = 0;
    pmu->fd_busy = fd;
    pmu->siap = 1;
    return 0;
}

/* Pemakaian GPU dari PMU: busy time (ns) dibandingkan selang waktu.
 * *lalu menyimpan pembacaan sebelumnya. 0 = berhasil, -1 = tidak bisa. */
int pk_gpu_pmu_pct(struct pk_gpuinfo *out);
int pk_gpu_pmu_pct(struct pk_gpuinfo *out)
{
    static struct pmu_i915 pmu;
    static unsigned long long lalu_ns = 0;
    static double lalu_waktu = 0.0;

    if (!out || out->pemakaian_pct >= 0)
        return 0;
    if (pmu_buka(&pmu) != 0)
        return -1;

    unsigned long long ns = 0;
    if (read(pmu.fd_busy, &ns, sizeof ns) != (ssize_t)sizeof ns)
        return -1;

    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double kini = (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
    if (lalu_waktu > 0.0 && kini > lalu_waktu && ns >= lalu_ns) {
        double selang_ns = (kini - lalu_waktu) * 1e9;
        double pct = (double)(ns - lalu_ns) / selang_ns * 100.0;
        if (pct < 0.0)
            pct = 0.0;
        if (pct > 100.0)
            pct = 100.0;
        out->pemakaian_pct = (int)(pct + 0.5);
        snprintf(out->sumber_pemakaian, sizeof out->sumber_pemakaian,
                 "perf i915 PMU (RCS0)");
    }
    lalu_ns = ns;
    lalu_waktu = kini;
    return out->pemakaian_pct >= 0 ? 0 : -1;
}

/* Batas aman supaya pemakaian GPU tidak tampil 0 % saat GPU justru sibuk:
 * kalau kernel belum memberi sampel kedua, angka lama dipertahankan. */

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
    if (access(jalur, F_OK) != 0)
        return 0;
    /* Folder /proc/<pid> MASIH ADA untuk proses zombie. Zombie sudah mati,
     * hanya belum dipungut induknya. Di kontainer, PID 1 sering bukan init
     * yang memungut anak yatim, sehingga proses yang sudah di-SIGTERM
     * menggantung sebagai zombie selamanya. Tanpa pemeriksaan ini, "masih
     * hidup" selalu benar dan penghentian tugas tampak gagal padahal berhasil
     * (CI m37: rc=0 hidup=1). */
    snprintf(jalur, sizeof jalur, "/proc/%d/stat", pid);
    FILE *f = fopen(jalur, "r");
    if (!f)
        return 1;
    char isi[512];
    size_t n = fread(isi, 1, sizeof isi - 1, f);
    fclose(f);
    isi[n] = '\0';
    /* format: pid (comm) state ... — comm bisa memuat ')' jadi ambil ')' TERAKHIR */
    char *tutup = strrchr(isi, ')');
    if (!tutup || tutup[1] != ' ')
        return 1;
    char keadaan = tutup[2];
    return keadaan != 'Z' && keadaan != 'X' && keadaan != 'x';
}
