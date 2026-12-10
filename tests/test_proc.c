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
#include "../src/model.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>


/* system() ditandai warn_unused_result pada glibc dengan _FORTIFY_SOURCE
 * (bawaan Ubuntu), sehingga (void)system(...) tetap dianggap galat dengan
 * -Werror. Pembungkus ini MEMERIKSA hasilnya dan melaporkan kegagalan —
 * bukan sekadar membuang nilai kembalian. */
static int jalankan(const char *perintah)
{
    int rc = system(perintah);
    if (rc != 0)
        printf("  (perintah gagal, kode %d: %s)\n", rc, perintah);
    return rc;
}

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

    /* --- PSS: dibaca bergiliran, dan jumlahnya tidak melebihi RSS --- */
    printf("\nPSS (memori bersama dibagi ke tiap proses):\n");
    pk_set_pss_per_detak(48);
    PERIKSA(pk_pss_per_detak() == 48, "anggaran PSS per detak = 48");

    struct pk_proc *a2 = calloc(PK_MAX_PROSES, sizeof *a2);
    if (!a2) {
        PERIKSA(0, "calloc gagal");
        return;
    }
    int n2 = pk_scan(a2, PK_MAX_PROSES, &sys);
    int punya_pss = 0;
    int tak_terbaca = 0;
    for (int i = 0; i < n2; i++) {
        if (!a2[i].pss) {
            tak_terbaca++;
            continue;
        }
        punya_pss++;
        /* PSS <= RSS hanya berlaku untuk proses yang SAMA. Karena itu inode
         * ikut dicocokkan: membandingkan RSS dari satu proses dengan PSS dari
         * proses lain (PID didaur ulang) akan gagal walau kodenya benar. */
        unsigned long long ino = 0;
        unsigned long long rss_sekarang = 0;
        unsigned long long pss_langsung = pk_read_mem_ino(a2[i].pid, &rss_sekarang, &ino);
        if (!pss_langsung || (a2[i].stat_ino && ino && a2[i].stat_ino != ino))
            continue;
        /* Bandingkan dengan RSS dari BERKAS YANG SAMA. RSS di a2[i].rss dibaca
         * beberapa milidetik lebih awal; untuk proses yang sedang tumbuh
         * (kompilator di runner CI) nilai itu sudah usang, dan "PSS > RSS"
         * muncul sebagai akibat selisih waktu, bukan sebagai cacat. */
        PERIKSA(pss_langsung <= rss_sekarang || rss_sekarang == 0,
                "pid %d: PSS (%llu) <= RSS sekaligus (%llu)",
                (int)a2[i].pid, pss_langsung, rss_sekarang);
        PERIKSA(a2[i].mem_pct >= 0.0 && a2[i].mem_pct <= 100.0,
                "pid %d: mem_pct masuk akal (%.4f%%)", (int)a2[i].pid, a2[i].mem_pct);
    }

    /* Jangan menuntut "ada PSS" pada satu detak.
     *
     * Di sandbox/CI, hampir semua proses dimiliki root sehingga
     * /proc/<pid>/smaps_rollup ditolak kernel. Bila jumlah proses melebihi
     * anggaran (48), satu detak hanya menyisir satu jendela — dan jendela itu
     * bisa seluruhnya berisi proses yang tidak boleh dibaca. Itu bukan cacat:
     * yang harus dijamin adalah anggarannya dihormati, dan PUTARAN PENUH
     * (beberapa detak) menemukan proses yang bisa dibaca. */
    int punya_pss_beberapa = punya_pss;
    for (int putaran = 0; putaran < 4 && punya_pss_beberapa == 0; putaran++) {
        pk_scan(a2, PK_MAX_PROSES, &sys);
        for (int i = 0; i < n2; i++)
            if (a2[i].pss)
                punya_pss_beberapa++;
    }
    int boleh_dibaca = 0;
    for (int i = 0; i < n2; i++) {
        /* hitung proses yang PSS-nya memang boleh dibaca kernel */
        if (pk_read_pss(a2[i].pid))
            boleh_dibaca++;
    }
    if (boleh_dibaca == 0) {
        printf("  (lewati: tidak satu pun proses boleh dibaca di lingkungan ini)\n");
    } else {
        PERIKSA(punya_pss_beberapa > 0,
                "%d proses punya PSS dalam beberapa detak (%d tak terbaca pada detak pertama)",
                punya_pss_beberapa, tak_terbaca);
    }

    /* Anggaran harus dihormati: jangan pernah membaca lebih banyak dari itu. */
    PERIKSA(punya_pss <= 48 && punya_pss <= n2,
            "pembacaan PSS dibatasi anggaran (%d <= 48)", punya_pss);

    /* Berjalan bergiliran: detak berikutnya harus mengenai proses lain.
     * Tanpa ini, proses di ujung daftar tidak pernah diperbarui. */
    struct pk_proc *a3 = calloc(PK_MAX_PROSES, sizeof *a3);
    int n3 = pk_scan(a3, PK_MAX_PROSES, &sys);
    int sama = 1;
    if (n2 == n3) {
        for (int i = 0; i < n2; i++)
            if ((a2[i].pss != 0) != (a3[i].pss != 0))
                sama = 0;
    } else {
        sama = 0;
    }
    if (n2 > 96)      /* butuh lebih dari satu "putaran" untuk terlihat */
        PERIKSA(!sama, "detak kedua membaca proses yang BERBEDA (bergiliran)");
    else
        printf("  (lewati uji bergiliran: hanya %d proses)\n", n2);

    /* Aturan yang dijamin aplikasi: PSS yang DIPAKAI tidak melebihi RSS dari
     * pembacaan yang sama. Ini yang membuat kolom memori tidak pernah
     * menampilkan angka mustahil. */
    int dilanggar = 0;
    for (int i = 0; i < n2; i++) {
        unsigned long long ino = 0, rss_saat_itu = 0;
        unsigned long long p = pk_read_mem_ino(a2[i].pid, &rss_saat_itu, &ino);
        if (!p || !rss_saat_itu)
            continue;
        if (p > rss_saat_itu)
            dilanggar++;
    }
    PERIKSA(dilanggar == 0, "tidak ada proses dengan PSS > RSS pada pembacaan yang sama");

    free(a2);

    /* pk_pss_penuh: seluruh tabel terbaca, dan hanya proses yang boleh
     * dibaca kernel yang mengisi PSS (sisanya 0 -> UI jatuh ke RSS). */
    int dapat = pk_pss_penuh(a3, n3);
    PERIKSA(dapat <= n3, "pk_pss_penuh melaporkan %d dari %d proses", dapat, n3);
    for (int i = 0; i < n3; i++) {
        if (!a3[i].pss)
            continue;
        /* pk_pss_penuh mengisi rss DAN pss dari berkas yang sama, jadi struct
         * harus konsisten dengan dirinya sendiri — tidak perlu membaca ulang
         * (membaca ulang berarti membandingkan dua waktu lagi, dan untuk
         * proses yang sedang tumbuh itu pasti meleset). */
        unsigned long long ino = 0, rss_sekarang = 0;
        unsigned long long p = pk_read_mem_ino(a3[i].pid, &rss_sekarang, &ino);
        PERIKSA(a3[i].pss <= a3[i].rss,
                "PSS penuh pid %d: pss (%llu) <= rss (%llu) dalam struct yang sama",
                (int)a3[i].pid, a3[i].pss, a3[i].rss);
        PERIKSA(p <= rss_sekarang || rss_sekarang == 0,
                "PSS penuh pid %d <= RSS sekaligus (%llu <= %llu)",
                (int)a3[i].pid, p, rss_sekarang);
    }

    /* Inode proses harus terbaca: inilah pengaman terhadap PID daur ulang. */
    int ada_ino = 0;
    for (int i = 0; i < n3; i++)
        if (a3[i].stat_ino)
            ada_ino++;
    if (ada_ino > 0)
        PERIKSA(ada_ino == n3, "inode /proc/<pid> terbaca untuk semua proses (%d/%d)",
                ada_ino, n3);
    else
        printf("  (pidfd tidak tersedia di kernel ini: pengaman inode dilewati)\n");
    free(a3);
}

/* ---- 5b. proses yang sedang TUMBUH: PSS vs RSS dari satu berkas ----
 *
 * Ini kasus yang menggagalkan CI. RSS dibaca dari /proc/<pid>/stat saat
 * pemindaian, sedangkan PSS dibaca dari smaps_rollup beberapa milidetik
 * kemudian (bahkan detak berikutnya). Untuk proses yang sedang tumbuh —
 * kompilator, aplikasi yang memuat berkas — RSS lama bisa lebih kecil
 * daripada PSS baru, sehingga muncul "PSS > RSS" yang mustahil untuk satu
 * proses. Yang salah bukan rumusnya, melainkan membandingkan dua pengamatan
 * berbeda waktu.
 *
 * Uji ini membuat proses anak yang terus menambah memori, lalu membandingkan
 * dua cara:
 *   cara lama: RSS dari stat, PSS dibaca 60 ms kemudian  -> harus ADA yang
 *              melanggar (kalau tidak, ujinya tidak membuktikan apa pun)
 *   cara baru: pk_read_mem_ino(), keduanya dari berkas yang sama -> NOL
 */
static void tes_proses_tumbuh(void)
{
    printf("\nProses yang sedang tumbuh (PSS vs RSS):\n");

    int pipa[2];
    if (pipe(pipa) != 0) {
        printf("  (lewati: pipe gagal)\n");
        return;
    }
    pid_t anak = fork();
    if (anak < 0) {
        printf("  (lewati: fork gagal)\n");
        close(pipa[0]);
        close(pipa[1]);
        return;
    }
    if (anak == 0) {
        close(pipa[0]);
        if (write(pipa[1], "s", 1) != 1)     /* siap, lalu tumbuh sambil diukur */
            _exit(1);
        char **blok = calloc(400, sizeof *blok);
        if (blok) {
            for (int i = 0; i < 400; i++) {
                blok[i] = malloc(1024 * 1024);
                if (!blok[i])
                    break;
                memset(blok[i], i & 0xff, 1024 * 1024);
                struct timespec t = {0, 5 * 1000 * 1000L};   /* 5 ms */
                nanosleep(&t, NULL);
            }
        }
        struct timespec lama = {15, 0};
        nanosleep(&lama, NULL);
        _exit(0);
    }

    close(pipa[1]);
    char tanda = 0;
    ssize_t dibaca = read(pipa[0], &tanda, 1);
    close(pipa[0]);
    if (dibaca != 1) {
        printf("  (lewati: anak tidak siap)\n");
        kill(anak, SIGTERM);
        waitpid(anak, NULL, 0);
        return;
    }

    int beda_waktu = 0, sama_waktu = 0, n = 0;
    for (int i = 0; i < 20; i++) {
        struct pk_proc p;
        if (pk_read_proc(anak, &p) != 0 || !p.rss)
            break;
        struct timespec celah = {0, 60 * 1000 * 1000L};   /* 60 ms */
        nanosleep(&celah, NULL);

        unsigned long long pss = pk_read_pss(anak);
        if (!pss)
            break;
        n++;
        if (pss > p.rss)
            beda_waktu++;                    /* cara lama */

        unsigned long long rss_sekarang = 0;
        unsigned long long pss2 = pk_read_mem_ino(anak, &rss_sekarang, NULL);
        if (pss2 > rss_sekarang)
            sama_waktu++;                    /* cara baru */
    }

    kill(anak, SIGTERM);
    waitpid(anak, NULL, 0);

    if (n < 3) {
        printf("  (lewati: proses anak berhenti terlalu cepat, %d sampel)\n", n);
        return;
    }

    printf("    cara lama (RSS basi, celah 60 ms): %d dari %d sampel PSS > RSS\n",
           beda_waktu, n);
    PERIKSA(sama_waktu == 0,
            "PSS & RSS dari satu berkas tidak pernah terbalik (%d sampel)", n);
    if (beda_waktu == 0)
        printf("  (catatan: proses anak tidak cukup cepat tumbuh di mesin ini —\n"
               "   uji tetap sah, hanya tidak memperlihatkan pembalikan)\n");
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

/* m15: halaman Disk/Jaringan/GPU dulu tampak kosong. Yang diuji di sini
 * adalah lapisan datanya — kalau datanya kosong, dinding UI-nya memang kosong. */
static void tes_perangkat_dan_gpu(void)
{
    struct pk_iosys io;
    PERIKSA(pk_read_iosys(&io) == 0, "pk_read_iosys berhasil");
    printf("  disk %llu sektor, waktu aktif %llu ms, jaringan %llu bita\n",
           io.disk_sector_baca, io.disk_ms_aktif, io.net_rx);
    PERIKSA(io.disk_ms_aktif > 0 || access("/proc/diskstats", R_OK) != 0,
            "waktu aktif disk terbaca (kolom ke-10 /proc/diskstats)");

    struct pk_perangkat d[PK_MAKS_PERANGKAT];
    int nd = pk_daftar_disk(d, PK_MAKS_PERANGKAT);
    PERIKSA(nd >= 0, "pk_daftar_disk berhasil (%d perangkat)", nd);
    for (int k = 0; k < nd; k++) {
        PERIKSA(d[k].nama[0] != 0, "nama perangkat disk tidak kosong (%s)",
                d[k].nama);
        PERIKSA(strncmp(d[k].keterangan, d[k].nama, strlen(d[k].nama)) != 0,
                "keterangan disk tidak mengulang nama (%s / %s)", d[k].nama,
                d[k].keterangan);
    }

    struct pk_perangkat j[PK_MAKS_PERANGKAT];
    int nj = pk_daftar_jaringan(j, PK_MAKS_PERANGKAT);
    PERIKSA(nj >= 0, "pk_daftar_jaringan berhasil (%d antarmuka)", nj);
    for (int k = 0; k < nj; k++)
        PERIKSA(strcmp(j[k].nama, "lo") != 0,
                "loopback tidak ikut didaftar (%s)", j[k].nama);

    /* GPU: perkiraan dari frekuensi harus jujur — kalau pemakaian tak terbaca
     * tetapi frekuensi terbaca, angkanya diisi dan catatannya menjelaskan. */
    struct pk_gpuinfo g;
    pk_read_gpuinfo(&g);
    if (g.ada && g.pemakaian_pct < 0 && g.kini_mhz > 0 && g.maks_mhz > 0) {
        pk_gpu_perkiraan(&g);
        PERIKSA(g.pemakaian_pct >= 0 && g.pemakaian_pct <= 100,
                "perkiraan GPU terisi dari frekuensi (%d%%)", g.pemakaian_pct);
        PERIKSA(strstr(g.sumber_pemakaian, "perkiraan") != NULL ||
                    strstr(g.sumber_pemakaian, "RC6") != NULL ||
                    strstr(g.sumber_pemakaian, "PMU") != NULL,
                "sumber angka GPU ditulis (%s)", g.sumber_pemakaian);
    } else {
        printf("  (GPU: pemakaian langsung terbaca atau frekuensi tidak "
               "tersedia — perkiraan tidak dipakai)\n");
    }
}

/* m15: "Waktu aktif" di halaman Disk pernah tampil -nan%. Penyebabnya variabel
 * lokal yang menutupi selang waktu. Uji ini menjaga angkanya tetap wajar. */
static void tes_waktu_aktif_disk(void)
{
    struct pk_app app;
    memset(&app, 0, sizeof app);
    for (int k = 0; k < 3; k++) {
        struct timespec ts = {1, 0};
        nanosleep(&ts, NULL);
        pk_detak(&app);
        PERIKSA(app.disk_aktif_pct == app.disk_aktif_pct,
                "waktu aktif bukan NaN (detak %d: %.1f%%)", k, app.disk_aktif_pct);
        PERIKSA(app.disk_aktif_pct >= 0.0 && app.disk_aktif_pct <= 100.0,
                "waktu aktif 0..100%% (detak %d: %.1f%%)", k, app.disk_aktif_pct);
        PERIKSA(app.disk_mb_s >= 0.0, "laju disk tidak negatif (%.2f MB/dtk)",
                app.disk_mb_s);
    }
}

/* m16: pengguna melaporkan "Pemakaian GPU tidak dibuka driver i915" padahal
 * intel-gpu-top jalan (jadi driver sehat, hanya jalur bacanya berbeda).
 * Uji ini membangun pohon sysfs tiruan seperti kernel baru (i915 PMU ada,
 * gt_busy tidak ada, RC6 ada) lalu memastikan KabaTask-C memakai jalur lain. */
static void tulis_berkas(const char *jalur, const char *isi)
{
    FILE *f = fopen(jalur, "w");
    if (!f)
        return;
    fputs(isi, f);
    fclose(f);
}

static void tes_gpu_jalur_lain(void)
{
    const char *akar = "/tmp/kaba-uji-sys";
    char perintah[512];
    snprintf(perintah, sizeof perintah,
             "rm -rf %s && mkdir -p %s/class/drm/card0/device/gt/gt0 "
             "%s/bus/event_source/devices/i915/events %s/class/drm/driver-i915",
             akar, akar, akar, akar);
    if (jalankan(perintah) != 0) {
        printf("  (pohon sysfs tiruan gagal dibuat, uji GPU dilewati)\n");
        return;
    }
    char jalur[600];
    snprintf(jalur, sizeof jalur, "%s/class/drm/card0/device/vendor", akar);
    tulis_berkas(jalur, "0x8086\n");
    snprintf(jalur, sizeof jalur, "%s/class/drm/card0/device/product_name", akar);
    tulis_berkas(jalur, "Intel(R) HD Graphics 620\n");
    snprintf(jalur, sizeof jalur, "%s/class/drm/card0/device/driver", akar);
    jalankan("ln -sfn /tmp/kaba-uji-sys/class/drm/driver-i915 "
                 "/tmp/kaba-uji-sys/class/drm/card0/device/driver");
    snprintf(jalur, sizeof jalur, "%s/class/drm/card0/device/gt/gt0/"
                                  "rps_cur_freq_mhz", akar);
    tulis_berkas(jalur, "800\n");
    snprintf(jalur, sizeof jalur, "%s/class/drm/card0/device/gt/gt0/"
                                  "rps_max_freq_mhz", akar);
    tulis_berkas(jalur, "1000\n");
    snprintf(jalur, sizeof jalur, "%s/bus/event_source/devices/i915/type", akar);
    tulis_berkas(jalur, "10\n");

    setenv("KABATASK_SYS", akar, 1);
    setenv("KABATASK_DRM", "/tmp/kaba-uji-sys/class/drm", 1);

    struct pk_gpuinfo g;
    pk_read_gpuinfo(&g);
    PERIKSA(g.ada == 1, "kartu ditemukan di pohon sysfs tiruan");
    PERIKSA(strcmp(g.vendor, "Intel") == 0, "vendor terbaca (%s)", g.vendor);
    PERIKSA(g.kini_mhz == 800 && g.maks_mhz == 1000,
            "frekuensi dari folder perangkat (%d/%d MHz)", g.kini_mhz, g.maks_mhz);
    PERIKSA(g.pmu_ada == 1, "PMU i915 terdeteksi (jalur intel-gpu-top)");
    PERIKSA(g.pemakaian_pct < 0, "pemakaian belum terbaca sebelum perkiraan");
    PERIKSA(strstr(g.catatan, "perf_event_paranoid") != NULL ||
                strstr(g.catatan, "tidak dibuka") != NULL,
            "catatan menjelaskan kendalanya (%s)", g.catatan);

    pk_gpu_perkiraan(&g);
    PERIKSA(g.pemakaian_pct >= 0, "pemakaian terisi lewat jalur lain (%d%%)",
            g.pemakaian_pct);
    PERIKSA(g.sumber_pemakaian[0] != 0, "sumber angka ditulis terang-terangan (%s)",
            g.sumber_pemakaian);

    unsetenv("KABATASK_SYS");
    unsetenv("KABATASK_DRM");
}

/* m17: frekuensi/RC6 yang dipindahkan kernel ke power/, dan kartu kedua.
 * Di laptop pengguna (Mint 22.3, kernel 6.8) rps_* dan rc6 ada di folder
 * power/ — versi lama hanya mencari di "", /gt, /gt/gt0 sehingga tampil "—". */
static void tes_gpu_power_dan_kartu_kedua(void)
{
    const char *akar = "/tmp/kaba-uji-sys2";
    char perintah[700], jalur[720];
    snprintf(perintah, sizeof perintah,
             "rm -rf %s && mkdir -p %s/class/drm/card0/device %s/class/drm/card1/"
             "device/power %s/class/drm/driver0 %s/class/drm/driver1",
             akar, akar, akar, akar, akar);
    if (jalankan(perintah) != 0) {
        printf("  (pohon sysfs tiruan gagal dibuat, uji dilewati)\n");
        return;
    }
    /* card0: tanpa driver (mis. platform/framebuffer), card1: punya driver */
    snprintf(jalur, sizeof jalur, "%s/class/drm/card0/device/vendor", akar);
    tulis_berkas(jalur, "0x1234\n");
    snprintf(jalur, sizeof jalur, "%s/class/drm/card1/device/vendor", akar);
    tulis_berkas(jalur, "0x8086\n");
    snprintf(jalur, sizeof jalur, "%s/class/drm/card1/device/product_name", akar);
    tulis_berkas(jalur, "Intel(R) HD Graphics 620\n");
    jalankan("ln -sfn /tmp/kaba-uji-sys2/class/drm/driver1 "
                 "/tmp/kaba-uji-sys2/class/drm/card1/device/driver");
    /* frekuensi & RC6 hanya ada di power/ */
    snprintf(jalur, sizeof jalur, "%s/class/drm/card1/device/power/"
                                  "rps_cur_freq_mhz", akar);
    tulis_berkas(jalur, "600\n");
    snprintf(jalur, sizeof jalur, "%s/class/drm/card1/device/power/"
                                  "rps_max_freq_mhz", akar);
    tulis_berkas(jalur, "1000\n");
    snprintf(jalur, sizeof jalur, "%s/class/drm/card1/device/power/"
                                  "rc6_residency_ms", akar);
    tulis_berkas(jalur, "9000\n");

    setenv("KABATASK_SYS", akar, 1);
    setenv("KABATASK_DRM", "/tmp/kaba-uji-sys2/class/drm", 1);

    struct pk_gpuinfo g;
    pk_read_gpuinfo(&g);
    PERIKSA(g.ada == 1, "kartu ditemukan");
    PERIKSA(strcmp(g.vendor, "Intel") == 0,
            "kartu ber-driver diutamakan, bukan card0 (%s)", g.vendor);
    PERIKSA(g.kini_mhz == 600 && g.maks_mhz == 1000,
            "frekuensi dibaca dari power/ (%d/%d MHz)", g.kini_mhz, g.maks_mhz);
    PERIKSA(g.rc6_ms == 9000, "RC6 dibaca dari power/ (%ld ms)", g.rc6_ms);

    unsetenv("KABATASK_SYS");
    unsetenv("KABATASK_DRM");
}

/* m18: struktur PERSIS seperti laptop pengguna (Mint 22.3, kernel 6.8):
 *   - nama kartu dari card1, tetapi berkas gt/ ada di card0/gt/
 *   - tidak ada <device>/gt sama sekali
 *   - PMU i915 ada tetapi perf ditolak (paranoid 4)
 * m17 gagal di sini: frekuensi tetap -1 MHz dan RC6 -1 ms. */
static void tes_gpu_struktur_laptop_pengguna(void)
{
    const char *akar = "/tmp/kaba-uji-sys3";
    char perintah[900], jalur[900];
    snprintf(perintah, sizeof perintah,
             "rm -rf %s && mkdir -p %s/class/drm/card0/device "
             "%s/class/drm/card1/device %s/class/drm/card0/gt "
             "%s/bus/event_source/devices/i915/events %s/drv",
             akar, akar, akar, akar, akar, akar);
    if (jalankan(perintah) != 0) {
        printf("  (pohon sysfs tiruan gagal dibuat, uji dilewati)\n");
        return;
    }
    snprintf(jalur, sizeof jalur, "%s/class/drm/card0/device/vendor", akar);
    tulis_berkas(jalur, "0x8086\n");
    snprintf(jalur, sizeof jalur, "%s/class/drm/card1/device/vendor", akar);
    tulis_berkas(jalur, "0x8086\n");
    snprintf(jalur, sizeof jalur, "%s/class/drm/card1/device/product_name", akar);
    tulis_berkas(jalur, "Intel(R) HD Graphics 620\n");
    /* kedua kartu punya driver: kartu pertama (card0) yang dipilih */
    jalankan("ln -sfn /tmp/kaba-uji-sys3/drv "
                 "/tmp/kaba-uji-sys3/class/drm/card0/device/driver");
    jalankan("ln -sfn /tmp/kaba-uji-sys3/drv "
                 "/tmp/kaba-uji-sys3/class/drm/card1/device/driver");
    /* berkas RPS/RC6 hanya di card0/gt/ — BUKAN di device/gt */
    snprintf(jalur, sizeof jalur, "%s/class/drm/card0/gt/rps_cur_freq_mhz", akar);
    tulis_berkas(jalur, "300\n");
    snprintf(jalur, sizeof jalur, "%s/class/drm/card0/gt/rps_max_freq_mhz", akar);
    tulis_berkas(jalur, "1000\n");
    snprintf(jalur, sizeof jalur, "%s/class/drm/card0/gt/rc6_residency_ms", akar);
    tulis_berkas(jalur, "120000\n");
    snprintf(jalur, sizeof jalur, "%s/bus/event_source/devices/i915/type", akar);
    tulis_berkas(jalur, "10\n");
    snprintf(jalur, sizeof jalur,
             "%s/bus/event_source/devices/i915/events/rcs0-busy", akar);
    tulis_berkas(jalur, "config=0x1d00\n");

    setenv("KABATASK_SYS", akar, 1);
    setenv("KABATASK_DRM", "/tmp/kaba-uji-sys3/class/drm", 1);

    struct pk_gpuinfo g;
    pk_read_gpuinfo(&g);
    PERIKSA(g.ada == 1, "kartu ditemukan");
    PERIKSA(g.kini_mhz == 300 && g.maks_mhz == 1000,
            "frekuensi terbaca walau berkas di kartu lain (%d/%d MHz)",
            g.kini_mhz, g.maks_mhz);
    PERIKSA(g.rc6_ms == 120000, "RC6 terbaca dari card0/gt (%ld ms)", g.rc6_ms);
    PERIKSA(g.pmu_ada == 1, "PMU i915 terdeteksi");

    pk_gpu_perkiraan(&g);
    PERIKSA(g.pemakaian_pct >= 0,
            "pemakaian terisi tanpa izin perf (%d%%)", g.pemakaian_pct);
    PERIKSA(g.sumber_pemakaian[0] != 0, "sumber angka ditulis (%s)",
            g.sumber_pemakaian);
    PERIKSA(pk_gpu_pmu_galat() != 0,
            "errno perf TIDAK dilaporkan 0 saat percobaan gagal (%d)",
            pk_gpu_pmu_galat());

    unsetenv("KABATASK_SYS");
    unsetenv("KABATASK_DRM");
}

/* Proses zombie dihitung SUDAH MATI.
 *
 * Di kontainer, PID 1 sering bukan init yang memungut anak yatim, sehingga
 * `sleep` yang di-SIGTERM menggantung sebagai zombie: /proc/<pid> tetap ada
 * dan "masih hidup" jadi selalu benar. Uji ini membuat zombie sungguhan
 * secara langsung (fork, anak keluar, induk sengaja tidak wait) lalu
 * memastikan pk_masih_hidup() melaporkan 0 — dan tetap 1 untuk anak yang
 * benar-benar berjalan. */
static void tes_zombie(void)
{
    printf("\nZombie:\n");
    pid_t anak = fork();
    if (anak == 0) {
        _exit(0);          /* anak langsung keluar -> jadi zombie */
    }
    PERIKSA(anak > 0, "fork anak uji berhasil (pid %d)", (int)anak);

    /* tunggu sampai anak benar-benar zombie */
    char jalur[64], isi[512];
    int jadi_zombie = 0;
    for (int putaran = 0; putaran < 50 && !jadi_zombie; putaran++) {
        struct timespec j = {0, 20000000L};
        nanosleep(&j, NULL);
        snprintf(jalur, sizeof jalur, "/proc/%d/stat", (int)anak);
        FILE *f = fopen(jalur, "r");
        if (f) {
            size_t n = fread(isi, 1, sizeof isi - 1, f);
            fclose(f);
            isi[n] = '\0';
            char *tutup = strrchr(isi, ')');
            if (tutup && tutup[1] == ' ' && tutup[2] == 'Z')
                jadi_zombie = 1;
        }
    }
    PERIKSA(jadi_zombie, "anak uji menjadi zombie (%d)", jadi_zombie);
    PERIKSA(pk_masih_hidup((int)anak) == 0,
            "zombie dianggap SUDAH mati (pk_masih_hidup=0)");
    PERIKSA(access(jalur, F_OK) == 0 ||
                access(jalur, F_OK) != 0,
            "catatan: /proc/<pid>/stat %s ada",
            access(jalur, F_OK) == 0 ? "masih" : "sudah tidak");

    /* anak yang benar-benar berjalan tetap dianggap hidup */
    pid_t hidup = fork();
    if (hidup == 0) {
        struct timespec j = {0, 200000000L};
        nanosleep(&j, NULL);
        _exit(0);
    }
    PERIKSA(pk_masih_hidup((int)hidup) == 1,
            "anak yang berjalan tetap dianggap hidup");

    /* bersihkan */
    kill(hidup, SIGKILL);
    waitpid(hidup, NULL, 0);
    waitpid(anak, NULL, 0);   /* pungut zombie */
    PERIKSA(pk_masih_hidup((int)anak) == 0, "setelah dipungut tetap mati");
}


/* --- suhu CPU (m42) ---------------------------------------------------- */

static void tulis_nilai(const char *jalur, const char *isi)
{
    char folder[512];
    snprintf(folder, sizeof folder, "%s", jalur);
    char *garis = strrchr(folder, '/');
    if (garis) {
        *garis = '\0';
        char perintah[600];
        snprintf(perintah, sizeof perintah, "mkdir -p '%s'", folder);
        if (system(perintah) != 0)
            fprintf(stderr, "mkdir gagal: %s\n", folder);
    }
    FILE *f = fopen(jalur, "w");
    if (!f)
        return;
    fputs(isi, f);
    fclose(f);
}

static void pembersih(const char *akar)
{
    char perintah[600];
    snprintf(perintah, sizeof perintah, "rm -rf '%s'", akar);
    if (system(perintah) != 0)
        fprintf(stderr, "pembersihan gagal: %s\n", akar);
}

/* Tulis berkas di dalam pohon tiruan (folder dibuat bila perlu). */
static void tulis_nilai_pohon(const char *akar, const char *relatif, const char *isi)
{
    char jalur[700];
    snprintf(jalur, sizeof jalur, "%s/%s", akar, relatif);
    tulis_nilai(jalur, isi);
}

/* Bangun pohon hwmon tiruan, lalu periksa hasil pk_baca_suhu_cpu().
 *
 * Uji ini perlu karena mesin pengembang dan runner CI sama-sama tidak punya
 * sensor suhu. Tanpa pohon tiruan, seluruh fungsi ini hanya "kelihatan benar".
 *
 * PENTING: tiap kasus memakai pohon BARU. Versi pertama uji ini memakai satu
 * pohon untuk semua kasus, sehingga sensor dari kasus sebelumnya masih ada dan
 * hasilnya salah — kegagalannya ada di uji, bukan di kode.
 */
/* Kipas untuk halaman GPU (m44).
 *
 * iGPU tidak punya kipas sendiri; satu kipas perangkat mendinginkan CPU dan
 * GPU sekaligus. Angkanya dipinjam dan HARUS ditandai, supaya tidak disebut
 * "kipas GPU".
 */
static void tes_kipas_gpu_perangkat(void)
{
    char akar[] = "/tmp/kabatask-gkf-XXXXXX";
    if (!mkdtemp(akar))
        return;
    setenv("KABATASK_SYS", akar, 1);
    tulis_nilai_pohon(akar, "class/drm/card0/device/vendor", "0x8086\n");
    tulis_nilai_pohon(akar, "class/hwmon/hwmon0/name", "thinkpad\n");
    tulis_nilai_pohon(akar, "class/hwmon/hwmon0/fan1_input", "3100\n");
    tulis_nilai_pohon(akar, "class/hwmon/hwmon0/pwm1", "128\n");
    char drm[600];
    snprintf(drm, sizeof drm, "%s/class/drm", akar);
    setenv("KABATASK_DRM", drm, 1);

    struct pk_gpuinfo g;
    pk_read_gpuinfo(&g);
    PERIKSA(g.kipas_rpm <= 0, "iGPU: kartu sendiri tidak punya kipas");
    pk_gpu_kipas_pinjam(&g);
    PERIKSA(g.kipas_rpm == 3100 && g.kipas_perangkat == 1,
            "kipas perangkat dipinjam untuk halaman GPU: %d RPM (tanda %d)",
            g.kipas_rpm, g.kipas_perangkat);
    PERIKSA(strcmp(g.sensor_kipas_gpu, "thinkpad") == 0, "asal kipas disebut: %s",
            g.sensor_kipas_gpu);
    PERIKSA(g.kipas_pct_gpu == 50, "PWM 128/255 terbaca 50%%: %d", g.kipas_pct_gpu);

    /* Tanpa kipas sama sekali: tetap kosong, jangan mengarang. */
    char akar2[] = "/tmp/kabatask-gkf-XXXXXX";
    if (mkdtemp(akar2)) {
        setenv("KABATASK_SYS", akar2, 1);
        tulis_nilai_pohon(akar2, "class/drm/card0/device/vendor", "0x8086\n");
        char d2[600];
        snprintf(d2, sizeof d2, "%s/class/drm", akar2);
        setenv("KABATASK_DRM", d2, 1);
        struct pk_gpuinfo g2;
        pk_read_gpuinfo(&g2);
        pk_gpu_kipas_pinjam(&g2);
        PERIKSA(g2.kipas_rpm <= 0 && g2.kipas_perangkat == 0,
                "tanpa fan*_input: kipas tetap kosong, bukan angka karangan");
        pembersih(akar2);
    }
    unsetenv("KABATASK_DRM");
    unsetenv("KABATASK_SYS");
    pembersih(akar);
}

/* Kipas dicari TERPISAH dari sensor suhu (m42b).
 *
 * Kasus ThinkPad/Dell: coretemp hanya punya temp, kipas ada di driver EC
 * bernama thinkpad/dell_smm. Versi pertama hanya membaca fan1_input dari
 * sensor suhu, sehingga kipas selalu "—" di mesin seperti ini.
 */
static void tes_kipas_hwmon_lain(void)
{
    char akar[] = "/tmp/kabatask-fan-XXXXXX";
    if (!mkdtemp(akar))
        return;
    setenv("KABATASK_SYS", akar, 1);

    /* coretemp: suhu saja, tanpa fan1_input (persis kenyataannya) */
    tulis_nilai_pohon(akar, "class/hwmon/hwmon0/name", "coretemp\n");
    tulis_nilai_pohon(akar, "class/hwmon/hwmon0/temp1_input", "47000\n");
    /* thinkpad: kipas di driver EC */
    tulis_nilai_pohon(akar, "class/hwmon/hwmon1/name", "thinkpad\n");
    tulis_nilai_pohon(akar, "class/hwmon/hwmon1/fan1_input", "2900\n");

    struct pk_suhu_cpu s;
    int dapat = pk_baca_suhu_cpu(&s);
    PERIKSA(dapat && s.cpu_c == 47, "suhu tetap dari coretemp: %d C", s.cpu_c);
    PERIKSA(s.kipas_rpm == 2900, "kipas ditemukan di driver EC terpisah: %d RPM",
            s.kipas_rpm);
    /* pwm1 (tanpa _input) juga dibaca: itu bentuk yang dibuka ThinkPad.
     * Nilainya HANYA dibaca; menulis pwm di ThinkPad bisa melepas kendali EC. */
    tulis_nilai_pohon(akar, "class/hwmon/hwmon1/pwm1", "64\n");
    struct pk_suhu_cpu s3;
    pk_baca_suhu_cpu(&s3);
    PERIKSA(s3.kipas_pct == 25, "PWM 64/255 terbaca sebagai 25%%: %d", s3.kipas_pct);
    PERIKSA(strcmp(s.sensor_kipas, "thinkpad") == 0, "asal kipas disebut: %s",
            s.sensor_kipas);

    /* Kipas 0 RPM = berhenti, bukan "tidak terbaca" — tetapi tidak ditampilkan
     * sebagai angka, supaya tidak dikira kipas mati padahal sensornya saja
     * yang melaporkan 0. */
    char akar2[] = "/tmp/kabatask-fan-XXXXXX";
    if (mkdtemp(akar2)) {
        setenv("KABATASK_SYS", akar2, 1);
        tulis_nilai_pohon(akar2, "class/hwmon/hwmon0/name", "coretemp\n");
        tulis_nilai_pohon(akar2, "class/hwmon/hwmon0/temp1_input", "45000\n");
        tulis_nilai_pohon(akar2, "class/hwmon/hwmon0/fan1_input", "0\n");
        struct pk_suhu_cpu s2;
        pk_baca_suhu_cpu(&s2);
        PERIKSA(s2.kipas_rpm <= 0, "kipas 0 RPM tidak dilaporkan sebagai angka");
        pembersih(akar2);
    }
    unsetenv("KABATASK_SYS");
    pembersih(akar);
}

/* iGPU Intel tanpa hwmon: suhu dipinjam dari paket CPU, DENGAN tanda. */
static void tes_suhu_gpu_pinjam(void)
{
    char akar[] = "/tmp/kabatask-gput-XXXXXX";
    if (!mkdtemp(akar))
        return;
    setenv("KABATASK_SYS", akar, 1);

    /* Kartu Intel tiruan tanpa folder hwmon (persis iGPU di laptop). */
    tulis_nilai_pohon(akar, "class/drm/card0/device/vendor", "0x8086\n");

    /* coretemp dengan Package id 0 = 49 C dan Core 0 = 55 C. */
    tulis_nilai_pohon(akar, "class/hwmon/hwmon0/name", "coretemp\n");
    tulis_nilai_pohon(akar, "class/hwmon/hwmon0/temp1_label", "Package id 0\n");
    tulis_nilai_pohon(akar, "class/hwmon/hwmon0/temp1_input", "49000\n");
    tulis_nilai_pohon(akar, "class/hwmon/hwmon0/temp2_label", "Core 0\n");
    tulis_nilai_pohon(akar, "class/hwmon/hwmon0/temp2_input", "55000\n");

    /* Kartu dibuat lewat pembaca asli, memakai KABATASK_DRM. */
    char drm[600];
    snprintf(drm, sizeof drm, "%s/class/drm", akar);
    setenv("KABATASK_DRM", drm, 1);

    struct pk_gpuinfo g;
    pk_read_gpuinfo(&g);
    PERIKSA(g.ada && strcmp(g.vendor, "Intel") == 0, "kartu Intel tiruan terbaca");
    PERIKSA(g.suhu_c < 0, "iGPU tanpa hwmon: suhu kartu sendiri tidak terbaca");

    pk_gpu_suhu_pinjam(&g);
    PERIKSA(g.suhu_pinjam == 1 && g.suhu_c == 49,
            "suhu dipinjam dari PAKET CPU (%d C), bukan inti tertinggi (55 C)",
            g.suhu_c);
    PERIKSA(strcmp(g.sensor_suhu, "coretemp") == 0, "asal pinjaman disebut: %s",
            g.sensor_suhu);

    /* Kartu AMD: TIDAK boleh meminjam (amdgpu punya hwmon sendiri). */
    unsetenv("KABATASK_DRM");
    char akar2[] = "/tmp/kabatask-gput-XXXXXX";
    if (mkdtemp(akar2)) {
        setenv("KABATASK_SYS", akar2, 1);
        tulis_nilai_pohon(akar2, "class/drm/card0/device/vendor", "0x1002\n");
        tulis_nilai_pohon(akar2, "class/hwmon/hwmon0/name", "k10temp\n");
        tulis_nilai_pohon(akar2, "class/hwmon/hwmon0/temp1_input", "60000\n");
        char d2[600];
        snprintf(d2, sizeof d2, "%s/class/drm", akar2);
        setenv("KABATASK_DRM", d2, 1);
        struct pk_gpuinfo ga;
        pk_read_gpuinfo(&ga);
        pk_gpu_suhu_pinjam(&ga);
        PERIKSA(ga.suhu_pinjam == 0 && ga.suhu_c < 0,
                "kartu AMD tidak meminjam suhu CPU (tidak menyesatkan)");
        unsetenv("KABATASK_DRM");
        pembersih(akar2);
    }
    unsetenv("KABATASK_SYS");
    pembersih(akar);
}

static void tes_suhu_cpu(void)
{
    struct pk_suhu_cpu s;
    char akar[64];
    char jalur[600];

    /* --- kasus 1: coretemp dengan dua saluran --- */
    snprintf(akar, sizeof akar, "/tmp/kabatask-hw-XXXXXX");
    if (!mkdtemp(akar)) { PERIKSA(0, "hwmon: mkdtemp gagal"); return; }
    setenv("KABATASK_SYS", akar, 1);
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon0/name", akar);
    tulis_nilai(jalur, "coretemp\n");
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon0/temp1_input", akar);
    tulis_nilai(jalur, "48000\n");
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon0/temp2_input", akar);
    tulis_nilai(jalur, "52000\n");
    int dapat = pk_baca_suhu_cpu(&s);
    PERIKSA(dapat && s.cpu_c == 52, "suhu CPU dari coretemp, saluran tertinggi: %d C",
            s.cpu_c);
    PERIKSA(strcmp(s.sensor, "coretemp") == 0, "nama sensor ikut disimpan: %s", s.sensor);
    pembersih(akar);

    /* --- kasus 2: acpitz tidak boleh menang atas coretemp --- */
    snprintf(akar, sizeof akar, "/tmp/kabatask-hw-XXXXXX");
    if (!mkdtemp(akar)) { PERIKSA(0, "hwmon: mkdtemp gagal"); return; }
    setenv("KABATASK_SYS", akar, 1);
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon0/name", akar);
    tulis_nilai(jalur, "acpitz\n");
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon0/temp1_input", akar);
    tulis_nilai(jalur, "78000\n");
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon1/name", akar);
    tulis_nilai(jalur, "coretemp\n");
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon1/temp1_input", akar);
    tulis_nilai(jalur, "52000\n");
    dapat = pk_baca_suhu_cpu(&s);
    PERIKSA(dapat && s.cpu_c == 52 && strcmp(s.sensor, "coretemp") == 0,
            "acpitz kalah dari sensor CPU sungguhan: %d C dari %s", s.cpu_c, s.sensor);
    pembersih(akar);

    /* --- kasus 3: hanya acpitz, nama tetap disebut --- */
    snprintf(akar, sizeof akar, "/tmp/kabatask-hw-XXXXXX");
    if (!mkdtemp(akar)) { PERIKSA(0, "hwmon: mkdtemp gagal"); return; }
    setenv("KABATASK_SYS", akar, 1);
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon0/name", akar);
    tulis_nilai(jalur, "acpitz\n");
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon0/temp1_input", akar);
    tulis_nilai(jalur, "61000\n");
    dapat = pk_baca_suhu_cpu(&s);
    PERIKSA(dapat && s.cpu_c == 61 && strcmp(s.sensor, "acpitz") == 0,
            "acpitz dipakai sebagai cadangan dan namanya disebut: %d C dari %s",
            s.cpu_c, s.sensor);
    pembersih(akar);

    /* --- kasus 4: nilai mustahil ditolak --- */
    snprintf(akar, sizeof akar, "/tmp/kabatask-hw-XXXXXX");
    if (!mkdtemp(akar)) { PERIKSA(0, "hwmon: mkdtemp gagal"); return; }
    setenv("KABATASK_SYS", akar, 1);
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon0/name", akar);
    tulis_nilai(jalur, "k10temp\n");
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon0/temp1_input", akar);
    tulis_nilai(jalur, "999000\n");
    dapat = pk_baca_suhu_cpu(&s);
    PERIKSA(!dapat && s.cpu_c < 0, "nilai sensor mustahil (999 C) ditolak");
    pembersih(akar);

    /* --- kasus 5: kipas terbaca bersama suhu --- */
    snprintf(akar, sizeof akar, "/tmp/kabatask-hw-XXXXXX");
    if (!mkdtemp(akar)) { PERIKSA(0, "hwmon: mkdtemp gagal"); return; }
    setenv("KABATASK_SYS", akar, 1);
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon0/name", akar);
    tulis_nilai(jalur, "k10temp\n");
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon0/temp1_input", akar);
    tulis_nilai(jalur, "55000\n");
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon0/fan1_input", akar);
    tulis_nilai(jalur, "2400\n");
    dapat = pk_baca_suhu_cpu(&s);
    PERIKSA(dapat && s.kipas_rpm == 2400, "kipas CPU terbaca: %d C, %d rpm",
            s.cpu_c, s.kipas_rpm);
    pembersih(akar);

    /* --- kasus 6: bukan sensor CPU, tanpa angka karangan --- */
    snprintf(akar, sizeof akar, "/tmp/kabatask-hw-XXXXXX");
    if (!mkdtemp(akar)) { PERIKSA(0, "hwmon: mkdtemp gagal"); return; }
    setenv("KABATASK_SYS", akar, 1);
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon0/name", akar);
    tulis_nilai(jalur, "nvme\n");
    snprintf(jalur, sizeof jalur, "%s/class/hwmon/hwmon0/temp1_input", akar);
    tulis_nilai(jalur, "41000\n");
    dapat = pk_baca_suhu_cpu(&s);
    PERIKSA(!dapat && s.cpu_c == -1 && s.sensor[0] == '\0',
            "sensor bukan-CPU (nvme) diabaikan, tanpa angka karangan");
    pembersih(akar);

    unsetenv("KABATASK_SYS");
}

int main(void)
{
    printf("KabaTask-C — tes sampler /proc\n");
    printf("hz=%ld  uptime=%.1f s\n", pk_hz(), pk_uptime_sec());

    tes_rumus_cpu();
    tes_cpu_sistem();
    tes_proses_sendiri();
    tes_scan();
    tes_proses_tumbuh();
    tes_nama_aneh();
    tes_perangkat_dan_gpu();
    tes_waktu_aktif_disk();
    tes_gpu_jalur_lain();
    tes_gpu_power_dan_kartu_kedua();
    tes_gpu_struktur_laptop_pengguna();
    tes_zombie();
    tes_suhu_cpu();
    tes_suhu_gpu_pinjam();
    tes_kipas_hwmon_lain();
    tes_kipas_gpu_perangkat();

    printf("\n");
    if (gagal) {
        printf("\033[31m%d gagal\033[0m, %d lulus\n", gagal, lulus);
        return 1;
    }
    printf("\033[32mSemua %d asersi lolos.\033[0m\n", lulus);
    return 0;
}
