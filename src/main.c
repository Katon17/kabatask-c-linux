/* main.c — titik masuk KabaTask-C.
 *
 *   kabatask-c              buka jendela
 *   kabatask-c --ukur       cetak statistik lalu buka jendela
 *   kabatask-c --ukur-saja  cetak statistik lalu keluar (untuk CI)
 */
#define _POSIX_C_SOURCE 200809L
#include "model.h"
#include "proc.h"
#include <tk.h>
#include "tkwrap.h"
#include "ui.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#if defined(KABATASK_VERSI)
#define PK_VERSI KABATASK_VERSI
#elif defined(VERSION_PAKET)
#define PK_VERSI VERSION_PAKET
#else
#define PK_VERSI "0.0.0"
#endif

static long rss_kb(void)
{
    FILE *f = fopen("/proc/self/status", "r");
    char line[256];
    long kb = 0;
    if (!f)
        return 0;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "VmRSS: %ld kB", &kb) == 1)
            break;
    fclose(f);
    return kb;
}

static double kini_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

/* Detak berkala: dipanggil Tk lewat after. */
static int detak(ClientData cd, Tcl_Interp *interp, int argc, const char *argv[])
{
    (void)interp; (void)argc; (void)argv;
    struct pk_ui **ui = cd;
    pk_ui_detak(*ui);
    Tcl_Eval(interp, "after 1000 kabatask_detak");
    return TCL_OK;
}

int main(int argc, char **argv)
{
    int ukur = 0, keluar_segera = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--versi") == 0 || strcmp(argv[i], "-v") == 0) {
            printf("KabaTask-C %s\n", PK_VERSI);
            return 0;
        }
        if (strcmp(argv[i], "--tcl") == 0) {
            /* Diagnostik Tcl/Tk: satu perintah yang menjawab "kenapa uji
             * antarmuka gagal" tanpa perlu menjalankan jendela. Dipakai CI,
             * jadi jawabannya ada di log sebelum kegagalan terjadi. */
            int a = 0, b = 0, c = 0;
            char jenis[32] = "";
            Tcl_GetVersion(&a, &b, &c, NULL);
            printf("== KabaTask-C %s — Tcl/Tk ==\n", PK_VERSI);
            printf("dilink        : Tcl %d.%d.%d\n", a, b, c);
            printf("Tk dilink     : %d.%d\n", TK_MAJOR_VERSION, TK_MINOR_VERSION);
            for (int mana = 0; mana < 2; mana++) {
                char versi[32] = "";
                const char *folder = tk_cari_skrip(mana == 0 ? 't' : 'k',
                                                  versi, sizeof versi);
                const char *nama = mana == 0 ? "Tcl" : "Tk";
                const char *berkas = mana == 0 ? "init.tcl" : "tk.tcl";
                if (folder) {
                    printf("skrip %-4s   : %s/%s (%s)\n", nama, folder, berkas,
                           versi[0] ? versi : "versi tak terbaca");
                } else {
                    printf("skrip %-4s   : TIDAK ADA folder yang cocok", nama);
                    if (versi[0])
                        printf(" (yang ada: %s)", versi);
                    printf("\n");
                }
            }
            const char *e1 = getenv("KABATASK_TCL_LIB");
            const char *e2 = getenv("KABATASK_TK_LIB");
            if (e1 || e2)
                printf("paksaan env   : KABATASK_TCL_LIB=%s KABATASK_TK_LIB=%s\n",
                       e1 ? e1 : "-", e2 ? e2 : "-");
            printf("status        : %s\n",
                   (tk_cari_skrip('t', jenis, sizeof jenis) &&
                    tk_cari_skrip('k', jenis, sizeof jenis))
                       ? "cocok — uji antarmuka bisa jalan"
                       : "TIDAK cocok — uji antarmuka akan berhenti");
            return 0;
        }
        if (strcmp(argv[i], "--periksa") == 0) {
            /* Alat bantu kalau ada halaman yang tampak kosong: cetak angka
             * mentah yang benar-benar terbaca dari /proc dan /sys. */
            struct pk_iosys io;
            memset(&io, 0, sizeof io);
            pk_read_iosys(&io);
            printf("== KabaTask-C %s — pemeriksaan pembacaan ==\n", PK_VERSI);
            printf("disk baca+tulis (sejak boot) : %.2f GB\n",
                   (io.disk_sector_baca + io.disk_sector_tulis) * 512.0 / 1073741824.0);
            printf("waktu aktif disk (sejak boot): %.1f detik\n",
                   io.disk_ms_aktif / 1000.0);
            printf("jaringan terima+kirim        : %.2f MB\n",
                   (io.net_rx + io.net_tx) / 1048576.0);

            struct pk_perangkat d[PK_MAKS_PERANGKAT];
            int nd = pk_daftar_disk(d, PK_MAKS_PERANGKAT);
            printf("perangkat disk (%d)          :", nd < 0 ? 0 : nd);
            for (int k = 0; k < nd; k++)
                printf(" %s", d[k].nama);
            printf("\n");

            struct pk_perangkat jr[PK_MAKS_PERANGKAT];
            int nj = pk_daftar_jaringan(jr, PK_MAKS_PERANGKAT);
            printf("antarmuka jaringan (%d)      :", nj < 0 ? 0 : nj);
            for (int k = 0; k < nj; k++)
                printf(" %s [%s]", jr[k].nama, jr[k].keterangan);
            printf("\n");

            struct pk_gpuinfo g;
            pk_read_gpuinfo(&g);
            printf("GPU ditemukan                : %s\n", g.ada ? "ya" : "tidak");
            printf("  vendor / driver            : %s / %s\n", g.vendor, g.driver);
            printf("  nama                       : %s\n", g.nama);
            printf("  pemakaian gt_busy          : %s\n",
                   g.pemakaian_pct >= 0 ? "terbaca" : "TIDAK dibuka driver");
            printf("  frekuensi kini/maks        : %d / %d MHz\n", g.kini_mhz,
                   g.maks_mhz);
            printf("  suhu / kipas               : %d C / %d rpm\n", g.suhu_c,
                   g.kipas_rpm);
            printf("  PMU i915 (perf)            : %s\n",
                   g.pmu_ada ? "ada di /sys/bus/event_source/devices/i915"
                             : "tidak ada");
            {
                long par = -1;
                FILE *fp = fopen("/proc/sys/kernel/perf_event_paranoid", "r");
                if (fp) {
                    if (fscanf(fp, "%ld", &par) != 1)
                        par = -1;
                    fclose(fp);
                }
                printf("  perf_event_paranoid        : %ld%s\n", par,
                       par > 0 ? "  (semua event perf ditutup untuk pengguna biasa)"
                               : "");
            }
            printf("  RC6 residency              : %ld ms\n", g.rc6_ms);
            printf("  sumber pemakaian           : %s\n",
                   g.sumber_pemakaian[0] ? g.sumber_pemakaian : "belum ada");
            printf("  catatan                    : %s\n", g.catatan);
            pk_gpu_perkiraan(&g);
            printf("  pemakaian setelah perkiraan: %d %%  (%s)\n", g.pemakaian_pct,
                   g.sumber_pemakaian[0] ? g.sumber_pemakaian : "-");
            /* Baru dicetak setelah percobaan perf benar-benar dilakukan. */
            if (g.pmu_ada) {
                int gp = pk_gpu_pmu_galat();
                const char *arti = gp == 0
                    ? "  (perf terbuka, angka dari event RCS0)"
                    : gp == -1
                          ? "  (berkas event busy tidak ada di kernel ini)"
                          : (gp == EACCES || gp == EPERM)
                                ? "  (izin ditolak kernel: perf_event_paranoid)"
                                : "  (perf_event_open gagal)";
                printf("  izin perf (errno)          : %d%s\n", gp, arti);
            }
            {
                int nyata = strstr(g.sumber_pemakaian, "perf") != NULL ||
                            strstr(g.sumber_pemakaian, "gt_busy") != NULL;
                printf("  saran                      : %s\n",
                       nyata ? "angka nyata dari driver, tidak perlu izin tambahan"
                             : "biarkan apa adanya (angka dari RC6/frekuensi). "
                               "Kalau ingin persis seperti intel-gpu-top: "
                               "sudo kabatask-perf sysctl-0");
            }
            printf("\nKalau angka di atas wajar, halamannya memang punya data;\n");
            printf("kalau semua nol, berarti mesin ini belum mencatat I/O apa pun.\n");
            return 0;
        }
        if (strcmp(argv[i], "--ukur") == 0)
            ukur = 1;
        else if (strcmp(argv[i], "--ukur-saja") == 0) {
            ukur = 1;
            keluar_segera = 1;
        }
    }

    double t0 = kini_ms();

    /* --- diagnosa tanpa layar: tidak butuh Tcl/Tk maupun layar --- */
    if (ukur && keluar_segera) {
        struct pk_app app;
        memset(&app, 0, sizeof app);
        pk_detak(&app);
        long kb = rss_kb();
        printf("KabaTask-C versi        : %s\n", PK_VERSI);
        printf("waktu start Tcl+Tk      : %6.1f ms\n", kini_ms() - t0);
        printf("RSS                     : %6ld KiB (%.1f MiB)\n", kb, kb / 1024.0);
        printf("ncpu                    : %d\n", app.sys.ncpu);
        printf("memori total            : %.0f MiB\n", app.sys.mem_total_kb / 1024.0);
        printf("proses                  : %d (grup %d)\n", app.nprocs, app.ngrup);
        printf("CPU sistem              : %.1f %%\n", app.cpu_sistem);
        fflush(stdout);
        return 0;
    }

    /* --- Tcl dengan pustaka skrip yang cocok ---
     *
     * Paket .deb membawa pustaka skrip sebagai SATU berkas .tar.gz
     * (/usr/lib/kabatask-c/skrip.tar.gz). Isinya dibongkar ke folder sementara
     * saat dijalankan. Tujuannya: paket hanya berisi beberapa berkas, sehingga
     * pemasangan lewat GDebi/apt jauh lebih cepat dan tidak terlihat "macet".
     */
    static char tcl_sementara[256];
    static char tk_sementara[256];
    if (!getenv("KABATASK_TCL_LIB") && !getenv("KABATASK_TK_LIB") &&
        access("/usr/lib/kabatask-c/skrip.tar.gz", R_OK) == 0) {
        const char *dasar = getenv("XDG_RUNTIME_DIR");
        if (!dasar || !*dasar)
            dasar = "/tmp";
        char folder[200], penanda[240];
        snprintf(folder, sizeof folder, "%s/kabatask-c-skrip-%u", dasar,
                 (unsigned)getuid());
        snprintf(penanda, sizeof penanda, "%s/.siap", folder);

        /* bongkar sekali saja; penanda mencegah pembongkaran berulang */
        if (access(penanda, R_OK) != 0) {
            char sementara[240];
            char perintah[1500];
            char *tulis = perintah;
            (void)tulis;
            snprintf(sementara, sizeof sementara, "%s.tmp.%u", folder,
                     (unsigned)getpid());
            /* disusun bertahap supaya gcc tidak mengira akan terpotong */
            int n1 = snprintf(perintah, sizeof perintah,
                     "mkdir -p '%s' && tar xzf /usr/lib/kabatask-c/skrip.tar.gz "
                     "-C '%s' && touch '%s/.siap' && "
                     "{ rm -rf '%s'; mv '%s' '%s' 2>/dev/null || "
                     "rm -rf '%s'; }",
                     sementara, sementara, sementara,
                     folder, sementara, folder, sementara);
            if (n1 < 0)
                return 1;
            if (system(perintah) != 0) {
                fprintf(stderr, "gagal membongkar pustaka skrip Tcl/Tk\n");
                return 1;
            }
        }
        snprintf(tcl_sementara, sizeof tcl_sementara, "%s/tcl8.6", folder);
        snprintf(tk_sementara, sizeof tk_sementara, "%s/tk8.6", folder);

        /* PENTING: jangan langsung dipakai.
         *
         * Skrip di dalam .deb berasal dari distro tempat paket DIBANGUN
         * (mis. Ubuntu 22.04 = Tcl 8.6.12), sedangkan pustaka Tcl yang
         * dilink datang dari mesin PENGGUNA (Mint 22.3 / Ubuntu 24.04 =
         * 8.6.16). Kalau langsung dipakai, Tcl menolak:
         *
         *   version conflict for package "Tcl": have 8.6.16,
         *   need exactly 8.6.12
         *
         * ...dan jendela tidak pernah terbuka. Persis bug m32.
         *
         * Jadi folder bawaan hanya dipakai kalau versinya TERBUKTI sama
         * dengan Tcl yang dilink; kalau tidak, dibiarkan dan Tcl memakai
         * bawaannya sendiri (satu paket dengan pustaka → pasti cocok). */
        int a = 0, b = 0, c = 0;
        Tcl_GetVersion(&a, &b, &c, NULL);
        char punya[32];
        snprintf(punya, sizeof punya, "%d.%d.%d", a, b, c);

        char berkas[300], diminta[32] = "";
        snprintf(berkas, sizeof berkas, "%s/init.tcl", tcl_sementara);
        if (versi_diminta_berkas(berkas, "Tcl", diminta, sizeof diminta) &&
            strcmp(diminta, punya) == 0) {
            setenv("KABATASK_TCL_LIB", tcl_sementara, 1);
        }
        snprintf(berkas, sizeof berkas, "%s/tk.tcl", tk_sementara);
        if (versi_diminta_berkas(berkas, "Tk", diminta, sizeof diminta) &&
            strcmp(diminta, punya) == 0) {
            setenv("KABATASK_TK_LIB", tk_sementara, 1);
        }
    }

    /* Folder pustaka skrip Tcl/Tk.
     *
     * Aturannya: JANGAN menebak. Kalau kita menunjuk folder yang salah, Tcl
     * menolak ("version conflict ... have X, need exactly Y") dan aplikasi
     * mati — padahal bawaan Tcl sendiri sudah benar (pustaka dinamis dan
     * skripnya satu paket, dipasang dpkg bersamaan).
     *
     * Jadi tcl_library hanya DiISI kalau kita punya folder yang terbukti
     * cocok: dari env (permintaan pengguna) atau dari folder bawaan paket yang
     * versinya sama. Selain itu dibiarkan kosong dan Tcl memilih sendiri. */
    char versi_tcl[32] = "";
    const char *tcl_lib = getenv("KABATASK_TCL_LIB");
    if (!tcl_lib)
        tcl_lib = tk_cari_skrip('t', versi_tcl, sizeof versi_tcl); /* NULL = biarkan Tcl */

    Tcl_Interp *interp = Tcl_CreateInterp();
    if (tcl_lib)
        Tcl_SetVar(interp, "tcl_library", tcl_lib, TCL_GLOBAL_ONLY);

    char versi_tk[32] = "";
    const char *tk_lib = getenv("KABATASK_TK_LIB");
    if (!tk_lib)
        tk_lib = tk_cari_skrip('k', versi_tk, sizeof versi_tk); /* NULL = biarkan Tk */
    if (tk_lib)
        Tcl_SetVar(interp, "tk_library", tk_lib, TCL_GLOBAL_ONLY);

    /* WM_CLASS. Tanpa ini Tk mendaftarkan jendela sebagai "tk"/"Tk" (bukan
     * nama aplikasi), sehingga panel/taskbar XFCE tidak mencocokkannya dengan
     * berkas .desktop dan jatuh ke ikon bawaan Tk. Dengan argv0 = "kabatask-c"
     * XStoreName/kelas menjadi kabatask-c / Kabatask-c — cocok dengan StartupWMClass
     * di .desktop. */
    Tcl_SetVar(interp, "argv0", "kabatask-c", TCL_GLOBAL_ONLY);

    if (Tcl_Init(interp) != TCL_OK) {
        fprintf(stderr, "Tcl_Init gagal: %s\n", Tcl_GetStringResult(interp));
        return 1;
    }
    if (Tk_Init(interp) != TCL_OK) {
        fprintf(stderr, "Tk_Init gagal: %s\n", Tcl_GetStringResult(interp));
        return 1;
    }


    /* --- UI --- */
    struct pk_ui *ui = NULL;
    pk_ui_init(&ui, interp);
    pk_ui_detak(ui);                    /* sampel pertama, supaya ada isi */
    double t_ui = kini_ms();

    if (ukur) {
        long kb = rss_kb();
        struct pk_system sys;
        pk_read_system(&sys);
        printf("KabaTask-C versi        : %s\n", PK_VERSI);
        printf("waktu start Tcl+Tk      : %6.1f ms\n", t_ui - t0);
        printf("bangun UI + sampel awal : %6.1f ms\n", t_ui - t0);
        printf("RSS                     : %6ld KiB (%.1f MiB)\n", kb, kb / 1024.0);
        printf("ncpu                    : %d\n", sys.ncpu);
        printf("memori total            : %.0f MiB\n", sys.mem_total_kb / 1024.0);
        fflush(stdout);
    }

    /* --- detak + mainloop --- */
    Tcl_CreateCommand(interp, "kabatask_detak", detak, &ui, NULL);
    tk_wajib(interp, "after 1000 kabatask_detak;"
                     "wm protocol . WM_DELETE_WINDOW {set ::selesai 1}");
    tk_wajib(interp, "vwait ::selesai");

    pk_ui_bebas(ui);
    Tcl_DeleteInterp(interp);

    return 0;
}
