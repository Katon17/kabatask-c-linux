/* uji_ui.c — uji antarmuka tanpa manusia: apakah tabel benar-benar terisi
 * proses sungguhan, dan apakah tombol-tombolnya bekerja.
 *
 * Butuh DISPLAY (X asli atau Xvfb):
 *   Xvfb :99 -screen 0 1280x800x24 &
 *   DISPLAY=:99 ./tests/uji_ui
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

static int gagal = 0;

static void periksa(const char *nama, int syarat, const char *catatan)
{
    if (syarat) {
        printf("  [OK]    %s%s%s\n", nama, catatan && *catatan ? ": " : "", catatan ? catatan : "");
    } else {
        printf("  [GAGAL] %s%s%s\n", nama, catatan && *catatan ? ": " : "", catatan ? catatan : "");
        gagal++;
    }
}

/* Jalankan perintah Tcl, kembalikan hasilnya sebagai int. */
static int angka(Tcl_Interp *i, const char *perintah)
{
    if (Tcl_Eval(i, perintah) != TCL_OK)
        return -1;
    return atoi(Tcl_GetStringResult(i));
}

static const char *teks(Tcl_Interp *i, const char *perintah)
{
    static char simpan[4][256];
    static int giliran = 0;
    char *tujuan = simpan[giliran++ % 4];
    tujuan[0] = '\0';
    if (Tcl_Eval(i, perintah) == TCL_OK)
        snprintf(tujuan, 256, "%s", Tcl_GetStringResult(i));
    return tujuan;
}

int main(void)
{
    Tcl_Interp *i = Tcl_CreateInterp();
    if (!i) {
        fprintf(stderr, "Tcl_CreateInterp gagal\n");
        return 1;
    }
    /* pakai pustaka skrip sistem (di mesin pengguna: /usr/share/tcltk) */
    if (access("/usr/share/tcltk/tcl8.6/init.tcl", R_OK) == 0)
        Tcl_SetVar(i, "tcl_library", "/usr/share/tcltk/tcl8.6", TCL_GLOBAL_ONLY);
    if (access("/usr/share/tcltk/tk8.6/tk.tcl", R_OK) == 0)
        Tcl_SetVar(i, "tk_library", "/usr/share/tcltk/tk8.6", TCL_GLOBAL_ONLY);

    if (Tcl_Init(i) != TCL_OK) {
        fprintf(stderr, "Tcl_Init: %s\n", Tcl_GetStringResult(i));
        return 1;
    }
    if (Tk_Init(i) != TCL_OK) {
        fprintf(stderr, "Tk_Init: %s (DISPLAY diset?)\n", Tcl_GetStringResult(i));
        return 1;
    }

    struct pk_ui *ui = NULL;
    pk_ui_init(&ui, i);
    pk_ui_detak(ui);

    printf("Uji antarmuka KabaTask-C\n");

    int semua = angka(i, "llength [.t children {}]");
    char catatan[128];
    snprintf(catatan, sizeof catatan, "%d baris", semua);
    periksa("tabel terisi setelah detak pertama", semua > 5, catatan);

    /* Data tiruan lama berisi p0..p199. Pastikan tidak ada lagi. */
    snprintf(catatan, sizeof catatan, "%s", teks(i, "lindex [.t children {}] 0"));
    periksa("baris pertama punya id grup", strncmp(catatan, "g", 1) == 0, catatan);

    const char *nama_pertama = teks(i, ".t item [lindex [.t children {}] 0] -text");
    periksa("nama proses bukan data tiruan",
            nama_pertama[0] && strncmp(nama_pertama, "p1", 2) != 0, nama_pertama);

    /* Kolom PID berisi angka sungguhan untuk baris satu proses. */
    int pid = angka(i, ".t set [lindex [.t children {}] 0] pid");
    snprintf(catatan, sizeof catatan, "pid=%d", pid);
    periksa("kolom PID terisi", pid > 0, catatan);

    /* PID itu harus benar-benar ada di /proc, dan namanya cocok. */
    {
        char jalur[64], comm[64] = {0};
        snprintf(jalur, sizeof jalur, "/proc/%d/comm", pid);
        FILE *f = fopen(jalur, "r");
        if (f) {
            if (fgets(comm, sizeof comm, f)) {
                size_t n = strlen(comm);
                while (n > 0 && (comm[n - 1] == '\n' || comm[n - 1] == '\r'))
                    comm[--n] = '\0';
            }
            fclose(f);
        }
        snprintf(catatan, sizeof catatan, "/proc/%d/comm = %s", pid, comm[0] ? comm : "(tidak ada)");
        periksa("PID itu ada di /proc dan namanya cocok",
                comm[0] != '\0' && strcmp(comm, nama_pertama) == 0, catatan);
    }

    const char *user = teks(i, ".t set [lindex [.t children {}] 0] user");
    periksa("kolom pengguna terisi", user[0] != '\0', user);

    const char *status = teks(i, ".t set [lindex [.t children {}] 0] status");
    periksa("status terbaca (bukan huruf mentah)",
            strcmp(status, "S") != 0 && strcmp(status, "R") != 0, status);

    /* Kotak cari */
    Tcl_Eval(i, "set ::cari ssh; kabatask_saring");
    int ssh = angka(i, "llength [.t children {}]");
    snprintf(catatan, sizeof catatan, "%d baris", ssh);
    periksa("cari 'ssh' menyaring", ssh > 0 && ssh < semua, catatan);

    Tcl_Eval(i, "set ::cari {}; kabatask_saring");
    periksa("cari dikosongkan memulihkan",
            angka(i, "llength [.t children {}]") == semua, "");

    /* Bahasa */
    Tcl_Eval(i, "kabatask_setbhs 1");
    const char *judul_en = teks(i, ".t heading user -text");
    Tcl_Eval(i, "kabatask_setbhs 0");
    const char *judul_id = teks(i, ".t heading user -text");
    snprintf(catatan, sizeof catatan, "%s / %s", judul_en, judul_id);
    periksa("judul kolom ikut bahasa",
            strcmp(judul_en, "User") == 0 && strcmp(judul_id, "Pengguna") == 0, catatan);

    /* Jeda */
    int sebelum = angka(i, "llength [.t children {}]");
    Tcl_Eval(i, "kabatask_pause");
    pk_ui_detak(ui);
    int sesudah = angka(i, "llength [.t children {}]");
    periksa("jeda menahan gambar ulang", sebelum == sesudah, "");
    Tcl_Eval(i, "kabatask_pause");

    /* Gambar ulang tidak menumpuk baris */
    struct timespec ts = {1, 0};
    nanosleep(&ts, NULL);
    pk_ui_detak(ui);
    int ulang = angka(i, "llength [.t children {}]");
    snprintf(catatan, sizeof catatan, "%d baris", ulang);
    periksa("gambar ulang tidak menumpuk", ulang > 5 && ulang <= semua + 5, catatan);

    pk_ui_bebas(ui);
    Tcl_DeleteInterp(i);

    if (gagal) {
        printf("\n%d uji GAGAL\n", gagal);
        return 1;
    }
    printf("\nSemua uji antarmuka lolos.\n");
    return 0;
}
