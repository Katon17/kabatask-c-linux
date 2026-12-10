/* tangkap.c — alat bantu pengujian: bangun UI KabaTask-C, pilih halaman dan
 * bahasa, lalu biarkan jendelanya terbuka supaya bisa di-screenshot.
 *
 * Bukan bagian dari paket. Dipakai untuk membuktikan tampilan yang sebenarnya,
 * bukan menebak dari kode.
 *
 *   TETAP=8 ./tangkap 0 1     # halaman 0 (Proses), bahasa 1 (Inggris)
 *   TETAP=8 ./tangkap 1 0 4   # Kinerja > GPU, bahasa Indonesia
 *   DUMP=1  ./tangkap 1 0     # cetak semua teks widget halaman Kinerja
 */
#define _POSIX_C_SOURCE 200809L
#include <tk.h>
#include "tkwrap.h"
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static void tunggu(Tcl_Interp *i, int kali)
{
    for (int k = 0; k < kali; k++) {
        Tcl_Eval(i, "update");
        struct timespec t = {0, 50000000};
        nanosleep(&t, NULL);
    }
}

int main(int argc, char **argv)
{
    int halaman = argc > 1 ? atoi(argv[1]) : 0;
    int bahasa = argc > 2 ? atoi(argv[2]) : 0;

    Tcl_Interp *i = Tcl_CreateInterp();
    char vt[32] = "", vk[32] = "";
    const char *lt = tk_cari_skrip('t', vt, sizeof vt);
    if (lt)
        Tcl_SetVar(i, "tcl_library", lt, TCL_GLOBAL_ONLY);
    const char *lk = tk_cari_skrip('k', vk, sizeof vk);
    if (lk)
        Tcl_SetVar(i, "tk_library", lk, TCL_GLOBAL_ONLY);
    if (Tcl_Init(i) != TCL_OK || Tk_Init(i) != TCL_OK) {
        fprintf(stderr, "init gagal: %s\n", Tcl_GetStringResult(i));
        return 1;
    }

    struct pk_ui *ui = NULL;
    pk_ui_init(&ui, i);
    pk_ui_detak(ui);

    char cmd[256];
    snprintf(cmd, sizeof cmd, "kabatask_setbhs %d", bahasa);
    Tcl_Eval(i, cmd);
    snprintf(cmd, sizeof cmd, "kabatask_halaman %d", halaman);
    Tcl_Eval(i, cmd);
    /* Sub-halaman Kinerja: 0 CPU, 1 Memori, 2 Disk, 3 Jaringan, 4 GPU. */
    int jenis = argc > 3 ? atoi(argv[3]) : 0;
    snprintf(cmd, sizeof cmd, "kabatask_kinerja %d", jenis);
    Tcl_Eval(i, cmd);
    Tcl_Eval(i, "update idletasks; wm deiconify .; update");
    tunggu(i, 20);

    if (getenv("DUMP")) {
        const char *walk =
            "proc jelajah {w} {\n"
            "  foreach anak [winfo children $w] {\n"
            "    set n [winfo class $anak]\n"
            "    if {![catch {$anak cget -text} t] && $t ne {}} { puts \"$n|$anak|$t\" }\n"
            "    jelajah $anak\n"
            "  }\n"
            "}\n"
            "jelajah .\n";
        Tcl_Eval(i, walk);
    }

    if (getenv("TETAP")) {
        int detik = atoi(getenv("TETAP"));
        tunggu(i, detik * 10);
    }
    return 0;
}
