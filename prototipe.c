#define _POSIX_C_SOURCE 200809L
/* prototipe.c — bukti konsep: Tk dari C tanpa Python, tanpa GTK.
 *
 * Tujuan: mengukur tiga hal yang jadi alasan menulis ulang dalam C
 *   1. waktu start (proses + bangun UI)
 *   2. RSS saat UI sudah tampil
 *   3. biaya membaca /proc dibanding Python
 *
 * Bangun:
 *   gcc -O2 -o prototipe prototipe.c \
 *       $(pkg-config --cflags --libs tk) -lm
 * atau tanpa pkg-config:
 *   gcc -O2 -o prototipe prototipe.c -I/usr/include/tcl8.6 \
 *       -ltk8.6 -ltcl8.6 -lX11 -lm
 */
#include <tcl.h>
#include <tk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* fmod disebut di sini hanya untuk mencegah GCC memanggil versi glibc 2.38
 * lewat ekspansi __builtin_fmod; cukup andalkan implementasi libm lama. */
double fmod(double, double);
#include <unistd.h>

#ifndef PK_VERSI
#define PK_VERSI "1.0.0-m2"
#endif

/* RSS proses ini dalam KiB, dibaca dari /proc/self/status */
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

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

/* satu putaran membaca /proc/<pid>/stat untuk 200 proses */
static int baca_proc_sekali(void)
{
    int berhasil = 0;
    for (int i = 0; i < 200; i++) {
        FILE *f = fopen("/proc/self/stat", "r");
        if (!f)
            continue;
        char buf[512];
        if (fgets(buf, sizeof buf, f))
            berhasil++;
        fclose(f);
    }
    return berhasil;
}

int main(int argc, char **argv)
{
    double t0 = now_ms();

    /* ---- 1. inisialisasi Tcl + Tk ----
     *
     * Tcl mencari init.tcl di beberapa tempat standar. Kalau sistem punya Tcl
     * versi lain (mis. Mint 22.3 punya 8.6.14 sementara biner ini membawa
     * 8.6.16), init.tcl sistem akan menolak dengan "version conflict".
     * Karena itu paket membawa pustaka skripnya sendiri, dan biner ini
     * menunjuk ke situ lebih dulu.
     *
     * Urutan yang dicoba:
     *   1. KABATASK_TCL_LIB (variabel lingkungan, untuk pengujian)
     *   2. /usr/lib/kabatask-c/tcl8.6  <- dibawa paket .deb, versinya PASTI cocok
     *   3. /usr/share/tcltk/tcl8.6     <- milik sistem
     */
    const char *tcl_lib = getenv("KABATASK_TCL_LIB");
    if (!tcl_lib && access("/usr/lib/kabatask-c/tcl8.6/init.tcl", R_OK) == 0)
        tcl_lib = "/usr/lib/kabatask-c/tcl8.6";
    if (!tcl_lib && access("/usr/share/tcltk/tcl8.6/init.tcl", R_OK) == 0)
        tcl_lib = "/usr/share/tcltk/tcl8.6";
    Tcl_Interp *interp = Tcl_CreateInterp();

    if (tcl_lib)
        Tcl_SetVar(interp, "tcl_library", tcl_lib, TCL_GLOBAL_ONLY);

    /* Tk juga perlu tahu letak pustaka skripnya sendiri */
    const char *tk_lib = getenv("KABATASK_TK_LIB");
    if (!tk_lib && access("/usr/lib/kabatask-c/tk8.6/tk.tcl", R_OK) == 0)
        tk_lib = "/usr/lib/kabatask-c/tk8.6";
    if (!tk_lib && access("/usr/share/tcltk/tk8.6/tk.tcl", R_OK) == 0)
        tk_lib = "/usr/share/tcltk/tk8.6";
    if (tk_lib)
        Tcl_SetVar(interp, "tk_library", tk_lib, TCL_GLOBAL_ONLY);
    if (Tcl_Init(interp) != TCL_OK) {
        fprintf(stderr, "Tcl_Init gagal: %s\n", Tcl_GetStringResult(interp));
        return 1;
    }
    if (Tk_Init(interp) != TCL_OK) {
        fprintf(stderr, "Tk_Init gagal: %s\n", Tcl_GetStringResult(interp));
        return 1;
    }
    double t_tk = now_ms();

    /* ---- 2. bangun UI tiruan 200 baris proses ---- */
    const char *skrip =
        "wm title . {KabaTask-C (prototipe)};"
        "wm geometry . 900x560;"
        "ttk::treeview .t -columns {cpu mem} -show {tree headings};"
        ".t heading cpu -text CPU;"
        ".t heading mem -text Memori;"
        "for {set i 0} {$i < 200} {incr i} {"
        "  .t insert {} end -text p$i -values [list 1.2 3.4]"
        "};"
        "pack .t -fill both -expand 1;"
        "update idletasks;";
    if (Tcl_Eval(interp, skrip) != TCL_OK) {
        fprintf(stderr, "bangun UI gagal: %s\n", Tcl_GetStringResult(interp));
        return 1;
    }
    double t_ui = now_ms();

    /* ---- 3. ukur biaya baca /proc ---- */
    double t_a = now_ms();
    int total = 0;
    for (int putaran = 0; putaran < 20; putaran++)
        total += baca_proc_sekali();
    double t_b = now_ms();

    /* ---- 4. laporkan (hanya kalau diminta) ---- */
    long kb = rss_kb();
    int mau_ukur = 0;
    for (int i = 1; i < argc; i++)
        if (strcmp(argv[i], "--ukur") == 0 || strcmp(argv[i], "--ukur-saja") == 0)
            mau_ukur = 1;
    if (!mau_ukur) {
        Tcl_Eval(interp, "wm title . {KabaTask-C}");
    } else {
    printf("waktu start Tcl+Tk      : %6.1f ms\n", t_tk - t0);
    printf("bangun UI (200 baris)   : %6.1f ms\n", t_ui - t_tk);
    printf("total sampai UI tampil  : %6.1f ms\n", t_ui - t0);
    printf("baca /proc 200x x20     : %6.2f ms  (%.3f ms per proses)\n",
           t_b - t_a, (t_b - t_a) / (200.0 * 20.0));
    printf("RSS biner C             : %6ld KiB (%.1f MiB)\n", kb, kb / 1024.0);
    printf("pembacaan /proc berhasil: %d dari 4000\n", total);
    }

    /* Jendela HARUS tetap terbuka. Statistik hanya dicetak kalau diminta
     * lewat --ukur, supaya peluncuran normal (menu/.desktop) membuka jendela
     * seperti aplikasi biasa, bukan keluar seketika.
     *
     *   kabatask-c           -> buka jendela
     *   kabatask-c --ukur    -> cetak statistik lalu buka jendela
     *   kabatask-c --ukur-saja -> cetak statistik lalu keluar (untuk CI)
     */
    int ukur = 0, keluar_segera = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--ukur") == 0)
            ukur = 1;
        else if (strcmp(argv[i], "--ukur-saja") == 0) {
            ukur = 1;
            keluar_segera = 1;
        }
    }
    if (!ukur) {
        printf("KabaTask-C %s (prototipe)\n", PK_VERSI);
        printf("Buka jendela. Tutup jendela untuk keluar.\n");
    }
    fflush(stdout);

    if (keluar_segera) {
        Tcl_DeleteInterp(interp);
        return 0;
    }

    /* mainloop sungguhan: jendela menunggu sampai ditutup pengguna */
    Tcl_Eval(interp, "wm protocol . WM_DELETE_WINDOW {set ::selesai 1}");
    Tcl_Eval(interp, "vwait ::selesai");
    Tcl_DeleteInterp(interp);
    return 0;
}
