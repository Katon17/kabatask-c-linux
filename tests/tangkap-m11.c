/* tangkap-m11.c — tangkap layar m11 untuk memeriksa tiga keluhan:
 *   1. garis grafik tidak lagi bertumpuk ("gergaji")
 *   2. kartu CPU/Memori/Disk/Jaringan/GPU bisa diklik
 *   3. tombol ID/EN mengubah SELURUH teks, termasuk Tentang
 *
 * pakai:  tangkap-m11 <sampel> <keluaran.png> [jenis] [bahasa]
 * contoh: tangkap-m11 5 /tmp/k.png 1 1     (jenis Memori, bahasa EN)
 */
#define _POSIX_C_SOURCE 200809L
#include <tk.h>
#include "tkwrap.h"
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void tunggu(int ms)
{
    struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&ts, NULL);
}

int main(int argc, char **argv)
{
    int sampel = argc > 1 ? atoi(argv[1]) : 5;
    const char *keluar = argc > 2 ? argv[2] : "/tmp/kinerja.png";
    int jenis = argc > 3 ? atoi(argv[3]) : 0;
    int bahasa = argc > 4 ? atoi(argv[4]) : 0;
    int halaman = argc > 5 ? atoi(argv[5]) : 1;

    Tcl_Interp *i = Tcl_CreateInterp();
    Tcl_SetVar(i, "tcl_library", "/usr/share/tcltk/tcl8.6", TCL_GLOBAL_ONLY);
    Tcl_SetVar(i, "tk_library", "/usr/share/tcltk/tk8.6", TCL_GLOBAL_ONLY);
    if (Tcl_Init(i) != TCL_OK || Tk_Init(i) != TCL_OK) {
        printf("gagal init: %s\n", Tcl_GetStringResult(i));
        return 1;
    }

    struct pk_ui *ui = NULL;
    pk_ui_init(&ui, i);
    pk_ui_detak(ui);
    Tcl_Eval(i, "update");

    /* pilih bahasa lebih dulu (sebelum halaman digambar) */
    Tcl_Eval(i, bahasa ? "kabatask_setbhs 1" : "kabatask_setbhs 0");
    Tcl_Eval(i, "update");

    char skrip[128];
    snprintf(skrip, sizeof skrip, "kabatask_halaman %d", halaman);
    Tcl_Eval(i, skrip);
    Tcl_Eval(i, "update");

    /* kumpulkan beberapa sampel supaya grafik punya isi */
    for (int k = 0; k < sampel; k++) {
        tunggu(1000);
        pk_ui_detak(ui);
        Tcl_Eval(i, "update");
    }

    if (halaman == 1) {
        snprintf(skrip, sizeof skrip, "kabatask_kinerja %d", jenis);
        Tcl_Eval(i, skrip);
        Tcl_Eval(i, "update");
        tunggu(300);
        snprintf(skrip, sizeof skrip, "kabatask_kinerja %d", jenis);
        Tcl_Eval(i, skrip);
        Tcl_Eval(i, "update");
    }

    /* berapa banyak item di kanvas grafik? kalau "delete all" tidak jalan,
     * jumlahnya bertambah tiap detak. */
    if (Tcl_Eval(i, "llength [.batang.isi.tumpuk.kinerja.badan.kanan.kotak.grafik "
                     "find all]") == TCL_OK)
        printf("item kanvas grafik: %s\n", Tcl_GetStringResult(i));
    if (Tcl_Eval(i, ".batang.isi.tumpuk.kinerja.badan.kanan.gjudul cget -text") == TCL_OK)
        printf("jenis tampil      : %s\n", Tcl_GetStringResult(i));
    if (Tcl_Eval(i, ".batang.isi.tumpuk.tentang.kredit cget -text") == TCL_OK)
        printf("kredit            : %s\n", Tcl_GetStringResult(i));
    if (Tcl_Eval(i, ".batang.sisi.dalam.kinerja.t cget -text") == TCL_OK)
        printf("sidebar           : %s\n", Tcl_GetStringResult(i));

    /* Uji klik: kirim <Button-1> ke tiap kartu, lalu baca judul panel kanan. */
    if (getenv("UJI_KLIK")) {
        static const char *kartu[] = {"cpu", "mem", "disk", "net", "gpu"};
        static const char *harap[] = {"CPU", "Memory", "Disk", "Network", "GPU"};
        for (int k = 0; k < 5; k++) {
            char skrip2[400];
            snprintf(skrip2, sizeof skrip2,
                     "event generate .batang.isi.tumpuk.kinerja.badan.kiri.%s "
                     "<Button-1> -x 20 -y 20; update; "
                     ".batang.isi.tumpuk.kinerja.badan.kanan.gjudul cget -text",
                     kartu[k]);
            if (Tcl_Eval(i, skrip2) == TCL_OK) {
                const char *judul = Tcl_GetStringResult(i);
                printf("klik %-5s -> %-10s %s\n", kartu[k], judul,
                       strcmp(judul, harap[k]) == 0 ? "OK" : "SALAH");
            } else {
                printf("klik %-5s -> GAGAL (%s)\n", kartu[k],
                       Tcl_GetStringResult(i));
            }
        }
    }

    char perintah[512];
    snprintf(perintah, sizeof perintah, "import -window root '%s'", keluar);
    int rc = system(perintah);
    printf("-> %s (rc=%d)\n", keluar, rc);
    return 0;
}
