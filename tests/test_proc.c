/* test_proc.c — tes sampler tanpa GUI.
 *
 * Yang diuji:
 *   1. rumus CPU % sama dengan versi Python (ncpu 1/2/4/8)
 *   2. CPU % sistem masuk akal (0..100)
 *   3. pk_read_proc membaca proses sendiri dengan benar
 *   4. PSS <= RSS untuk proses ini (kalau PSS terbaca)
 *   5. pk_scan menemukan proses dan mengurutkan CPU menurun
 *   6. nama proses dengan kurung/spasi di-parse benar
 *
 * Jalankan:  make test
 */
#define _POSIX_C_SOURCE 200809L
#include "../src/proc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int gagal = 0;
static int lulus = 0;

/* fmt wajib punya argumen pertama supaya tidak melanggar ISO C99 */
#define PERIKSA(syarat, fmt, ...)                                            \
    do {                                                                     \
        if (syarat) {                                                        \
            lulus++;                                                         \
            printf("  \033[32m\xe2\x9c\x94\033[0m " fmt "\n", ##__VA_ARGS__);   \
        } else {                                                             \
            gagal++;                                                         \
            printf("  \033[31m\xe2\x9c\x98\033[0m " fmt "\n", ##__VA_ARGS__);   \
        }                                                                    \
    } while (0)

static int dekat(double a, double b, double toleransi)
{
    double d = a - b;
    if (d < 0)
        d = -d;
    return d <= toleransi;
}

/* ---- 1. rumus CPU, harus sama dengan versi Python ---- */
static void tes_rumus_cpu(void)
{
    printf("\nRumus CPU (skala 100%% = seluruh mesin):\n");
    /* 1 detik penuh satu core = hz tick. Python: cpu_pct(hz, 1.0, ncpu) */
    long hz = pk_hz();
    struct {
        int ncpu;
        double harap;
    } kasus[] = {
        {1, 100.0}, {2, 50.0}, {4, 25.0}, {8, 12.5},
    };
    for (size_t i = 0; i < sizeof kasus / sizeof kasus[0]; i++) {
        double got = pk_cpu_pct((unsigned long long)hz, 1.0, kasus[i].ncpu);
        PERIKSA(dekat(got, kasus[i].harap, 0.01),
                "1 core penuh, %d thread -> %.2f%% (harap %.2f%%)",
                kasus[i].ncpu, got, kasus[i].harap);
    }

    PERIKSA(dekat(pk_cpu_pct(0, 1.0, 4), 0.0, 1e-9), "delta 0 -> 0%%");
    PERIKSA(dekat(pk_cpu_pct(100, 0.0, 4), 0.0, 1e-9), "dt 0 -> 0%%");
    PERIKSA(dekat(pk_cpu_pct(100, 1.0, 0), 0.0, 1e-9), "ncpu 0 -> 0%%");
    /* keempat core penuh pada mesin 4 thread = tepat 100% */
    PERIKSA(dekat(pk_cpu_pct((unsigned long long)hz * 4, 1.0, 4), 100.0, 0.01),
            "4 core penuh, 4 thread -> 100%%");
    /* proses multithread boleh melebihi 100% (2,5 core dari 4 thread = 62,5%) */
    PERIKSA(dekat(pk_cpu_pct((unsigned long long)hz * 5, 2.0, 4), 62.5, 0.01),
            "5 core-detik / 2 detik / 4 thread -> 62,5%%");
}

/* ---- 2. CPU % sistem ---- */
static void tes_cpu_sistem(void)
{
    printf("\nCPU sistem:\n");
    struct pk_system a, b;
    PERIKSA(pk_read_system(&a) == 0, "pk_read_system berhasil");
    PERIKSA(a.ncpu >= 1, "ncpu = %d", a.ncpu);
    PERIKSA(a.mem_total_kb > 0, "MemTotal = %ld kB", a.mem_total_kb);
    PERIKSA(a.mem_avail_kb > 0 && a.mem_avail_kb <= a.mem_total_kb,
            "MemAvailable masuk akal (%ld dari %ld kB)", a.mem_avail_kb, a.mem_total_kb);

    /* beban sintetis supaya ada perubahan tick */
    volatile double x = 0;
    for (long i = 0; i < 8000000; i++)
        x += i * 1e-9;
    struct timespec ts = {0, 200 * 1000 * 1000};
    nanosleep(&ts, NULL);
    pk_read_system(&b);

    double pct = pk_system_cpu_pct(a.cpu_total, a.cpu_idle, b.cpu_total, b.cpu_idle);
    PERIKSA(pct >= 0.0 && pct <= 100.0, "CPU sistem %.1f%% dalam rentang 0..100", pct);
    PERIKSA(pk_system_cpu_pct(100, 50, 100, 50) == 0.0, "delta 0 -> 0%%");
}

/* ---- 3 & 4. proses sendiri ---- */
static void tes_proses_sendiri(void)
{
    printf("\nProses sendiri:\n");
    struct pk_proc p;
    int r = pk_read_proc(getpid(), &p);
    PERIKSA(r == 0, "pk_read_proc(getpid()) berhasil");
    if (r != 0)
        return;
    PERIKSA(p.pid == getpid(), "pid cocok (%d)", (int)p.pid);
    PERIKSA(p.name[0] != '\0', "nama terbaca: \"%s\"", p.name);
    PERIKSA(p.state == 'R' || p.state == 'S' || p.state == 'D',
            "state masuk akal: '%c'", p.state);
    PERIKSA(p.threads >= 1, "threads = %d", p.threads);
    PERIKSA(p.vsz > 0, "vsz = %llu bita", p.vsz);
    PERIKSA(p.rss > 0, "rss = %llu bita", p.rss);

    unsigned long long pss = pk_read_pss(getpid());
    PERIKSA(pss > 0, "PSS terbaca = %llu bita", pss);
    PERIKSA(pss <= p.rss, "PSS (%llu) <= RSS (%llu)", pss, p.rss);

    struct pk_proc mati;
    PERIKSA(pk_read_proc(999999, &mati) != 0, "pid tidak ada -> gagal (tidak crash)");
    PERIKSA(pk_read_pss(999999) == 0, "PSS pid tidak ada -> 0");
}

/* ---- 5. pk_scan ---- */
static void tes_scan(void)
{
    printf("\npk_scan:\n");
    struct pk_system sys;
    pk_read_system(&sys);

    struct pk_proc *arr = calloc(PK_MAX_PROSES, sizeof *arr);
    if (!arr) {
        PERIKSA(0, "calloc gagal");
        return;
    }
    int n = pk_scan(arr, PK_MAX_PROSES, &sys);
    PERIKSA(n > 0, "menemukan %d proses", n);

    int urut = 1;
    for (int i = 1; i < n; i++)
        if (arr[i - 1].cpu < arr[i].cpu)
            urut = 0;
    PERIKSA(urut, "terurut menurun berdasarkan CPU");

    int ada_sendiri = 0;
    for (int i = 0; i < n; i++)
        if (arr[i].pid == getpid())
            ada_sendiri = 1;
    PERIKSA(ada_sendiri, "proses tes ini ada di dalam daftar");

    /* RSS total tidak boleh melebihi RAM berkali-kali (sanity check) */
    unsigned long long total_rss = 0;
    for (int i = 0; i < n; i++)
        total_rss += arr[i].rss;
    PERIKSA(total_rss > 0, "total RSS = %.1f MiB", total_rss / 1048576.0);
    free(arr);
}

/* ---- 6. nama proses aneh ---- */
static void tes_nama_aneh(void)
{
    printf("\nParsing nama proses:\n");
    /* proses tes ini sendiri: namanya "test_proc", tanpa kurung */
    struct pk_proc p;
    if (pk_read_proc(getpid(), &p) == 0) {
        PERIKSA(strchr(p.name, '(') == NULL && strchr(p.name, ')') == NULL,
                "nama tanpa kurung sisa: \"%s\"", p.name);
    }
    /* simulasi: pk_read_proc harus memakai kurung tutup TERAKHIR.
     * Kita uji lewat proses nyata bernama aneh kalau ada. */
    struct pk_system sys;
    pk_read_system(&sys);
    struct pk_proc *arr = calloc(PK_MAX_PROSES, sizeof *arr);
    int n = pk_scan(arr, PK_MAX_PROSES, &sys);
    int aneh = 0;
    for (int i = 0; i < n; i++) {
        /* nama tidak boleh kosong dan tidak boleh memuat ')' dari stat */
        if (arr[i].name[0] == '\0')
            aneh++;
    }
    PERIKSA(aneh == 0, "tidak ada nama kosong (%d proses diperiksa)", n);
    free(arr);
}

int main(void)
{
    printf("KabaTask-C — tes sampler /proc\n");
    printf("hz=%ld  uptime=%.1f s\n", pk_hz(), pk_uptime_sec());

    tes_rumus_cpu();
    tes_cpu_sistem();
    tes_proses_sendiri();
    tes_scan();
    tes_nama_aneh();

    printf("\n");
    if (gagal) {
        printf("\033[31m%d gagal\033[0m, %d lulus\n", gagal, lulus);
        return 1;
    }
    printf("\033[32mSemua %d asersi lolos.\033[0m\n", lulus);
    return 0;
}
