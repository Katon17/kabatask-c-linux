/* ui.c — antarmuka KabaTask-C dalam Tk, dibangun dari C.
 *
 * Tampilan mengikuti versi Python: tema gelap, judul halaman, tabel proses
 * dengan kolom Nama/PID/Pengguna/Status/CPU/Memori/Thread, bilah status di
 * bawah, dan kotak cari. Data berasal dari sampler /proc (bukan tiruan).
 */
#define _POSIX_C_SOURCE 200809L
#include "ui.h"
#include "model.h"
#include "tkwrap.h"

#include <stdio.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ---------- tema, sama dengan versi Python ---------- */
#define WARNA_BG      "#1c1c1c"
#define WARNA_PANEL   "#252526"
#define WARNA_FG      "#eaeaea"
#define WARNA_FG_DIM  "#a8a8a8"
#define WARNA_AKSEN   "#4cc2ff"
#define WARNA_GRID    "#383838"
#define WARNA_SEL     "#2b4f66"
#define WARNA_HEAD    "#2d2d30"

/* ---------- teks dua bahasa ---------- */
static const char *T_judul[2]        = {"Proses", "Processes"};
static const char *T_cari[2]         = {"Cari", "Search"};
static const char *T_kol_nama[2]     = {"Nama", "Name"};
static const char *T_kol_pid[2]      = {"PID", "PID"};
static const char *T_kol_user[2]     = {"Pengguna", "User"};
static const char *T_kol_status[2]   = {"Status", "Status"};
static const char *T_kol_cpu[2]      = {"CPU", "CPU"};
static const char *T_kol_mem[2]      = {"Memori", "Memory"};
static const char *T_kol_thread[2]   = {"Thread", "Threads"};
static const char *T_ringkas[2]      = {"%d proses · %d grup · CPU %.0f%% · RAM %.0f%%",
                                        "%d procs · %d groups · CPU %.0f%% · RAM %.0f%%"};
static const char *T_pause[2]        = {"Jeda", "Pause"};
static const char *T_lanjut[2]       = {"Lanjut", "Resume"};
static const char *T_sistem[2]       = {"Tampilkan sistem", "Show system"};

struct pk_ui {
    struct pk_app app;
    Tcl_Interp *interp;
    int jeda;
    int indeks_terpilih;
    double cpu_sistem;
};

/* ---------- pewarnaan tabel ---------- */
static void pasang_gaya(Tcl_Interp *interp)
{
    char skrip[2048];
    snprintf(skrip, sizeof skrip,
        "set bg {%s}; set panel {%s}; set fg {%s}; set dim {%s};"
        "ttk::style theme use clam;"
        "ttk::style configure TFrame -background $bg;"
        "ttk::style configure Dark.Treeview"
        "  -background $bg -fieldbackground $bg -foreground $fg"
        "  -rowheight 21 -borderwidth 0 -font {{DejaVu Sans} 9};"
        "ttk::style configure Dark.Treeview.Heading"
        "  -background %s -foreground $fg -relief flat -font {{DejaVu Sans} 9};"
        "ttk::style map Dark.Treeview -background [list selected %s];"
        "ttk::style map Dark.Treeview -foreground [list selected $fg];"
        "ttk::style layout Dark.Treeview {Treeview.treearea -sticky nswe};"
        "ttk::style configure TLabel -background $bg -foreground $fg;"
        "ttk::style configure Dim.TLabel -background $bg -foreground $dim"
        "  -font {{DejaVu Sans} 8};"
        "ttk::style configure TButton -background %s -foreground $fg;"
        "ttk::style configure TEntry -fieldbackground %s -foreground $fg"
        "  -insertcolor $fg;",
        WARNA_BG, WARNA_PANEL, WARNA_FG, WARNA_FG_DIM,
        WARNA_HEAD, WARNA_SEL, WARNA_PANEL, WARNA_PANEL);
    tk_wajib(interp, skrip);
}

/* ---------- bangun kerangka UI ---------- */
static void bangun(struct pk_ui *ui)
{
    Tcl_Interp *i = ui->interp;
    const char *b = "id";

    char skrip[4096];
    snprintf(skrip, sizeof skrip,
        /* jendela */
        "wm title . {KabaTask-C};"
        "wm geometry . 1000x640;"
        "wm minsize . 760 430;"
        ". configure -background %s;"

        /* judul halaman */
        "ttk::frame .atas;"
        "ttk::label .atas.judul -text {%s} -font {{DejaVu Sans} 16};"
        "pack .atas.judul -side left -pady {10 6} -padx 16;"
        "ttk::button .atas.pause -text {%s} -command {kabatask_pause};"
        "pack .atas.pause -side right -padx {0 16};"
        "pack .atas -fill x;"

        /* kotak cari + sakelar sistem */
        "ttk::frame .cari;"
        "ttk::label .cari.l -text {%s};"
        "pack .cari.l -side left -padx {16 6};"
        "ttk::entry .cari.e -width 34 -textvariable ::cari;"
        "bind .cari.e <KeyRelease> {kabatask_saring};"
        "pack .cari.e -side left;"
        "ttk::checkbutton .cari.c -text {%s} -variable ::tampil_sistem"
        "  -command {kabatask_sistem};"
        "pack .cari.c -side right -padx 16;"
        "pack .cari -fill x -pady {0 8};"

        /* bilah status — dipasang sebelum tabel: pack memberi ruang sesuai urutan */
        "ttk::frame .status;"
        "ttk::label .status.kiri -text {} -style Dim.TLabel;"
        "pack .status.kiri -side left -padx 16 -pady 4;"
        "ttk::label .status.kanan -text {} -style Dim.TLabel;"
        "pack .status.kanan -side right -padx 16 -pady 4;"
        "pack .status -fill x -side bottom;"

        /* tabel proses */
        "ttk::frame .bingkai;"
        "ttk::scrollbar .bingkai.sb -orient vertical -command {.t yview};"
        "ttk::treeview .t -style Dark.Treeview"
        "  -columns {pid user status cpu mem thread} -show {tree headings}"
        "  -yscrollcommand {.bingkai.sb set} -selectmode browse;"
        ".t heading #0 -text {%s} -anchor w;"
        ".t heading pid -text {%s} -anchor e;"
        ".t heading user -text {%s} -anchor w;"
        ".t heading status -text {%s} -anchor w;"
        ".t heading cpu -text {%s} -anchor e;"
        ".t heading mem -text {%s} -anchor e;"
        ".t heading thread -text {%s} -anchor e;"
        ".t column #0 -width 260 -stretch 1;"
        ".t column pid -width 70 -anchor e -stretch 0;"
        ".t column user -width 100 -anchor w -stretch 0;"
        ".t column status -width 90 -anchor w -stretch 0;"
        ".t column cpu -width 65 -anchor e -stretch 0;"
        ".t column mem -width 110 -anchor e -stretch 0;"
        ".t column thread -width 70 -anchor e -stretch 0;"
        "pack .bingkai.sb -side right -fill y;"
        "pack .t -side left -fill both -expand 1;"
        "pack .bingkai -fill both -expand 1 -padx {16 8};"

        /* bilah status (dipasang sebelum tabel, lihat urutan pack) */

        /* tombol bahasa, di baris atas */
        "ttk::button .atas.id -text ID -width 3 -command {kabatask_setbhs 0};"
        "ttk::button .atas.en -text EN -width 3 -command {kabatask_setbhs 1};"
        "pack .atas.en -side right -padx {0 8};"
        "pack .atas.id -side right;",

        WARNA_BG,
        T_judul[0], T_pause[0], T_cari[0], T_sistem[0],
        T_kol_nama[0], T_kol_pid[0], T_kol_user[0], T_kol_status[0],
        T_kol_cpu[0], T_kol_mem[0], T_kol_thread[0]);
    tk_wajib(i, skrip);

    /* variabel yang dipakai tombol */
    tk_wajib(i, "set ::tampil_sistem 1; set ::bhs 0; set ::cari {};");
    (void)b;
}

/* ---------- perintah yang dipanggil dari Tk ---------- */
static int cmd_pause(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    struct pk_ui *ui = cd;
    (void)argc; (void)argv;
    ui->jeda = !ui->jeda;
    char skrip[256];
    snprintf(skrip, sizeof skrip, ".atas.pause configure -text {%s};",
             T_pause[ui->app.bahasa][0] ? (ui->jeda ? T_lanjut[ui->app.bahasa]
                                                   : T_pause[ui->app.bahasa]) : "Pause");
    tk_jalan(i, skrip, NULL, 0);
    return TCL_OK;
}

static int cmd_sistem(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    struct pk_ui *ui = cd;
    (void)argc; (void)argv; (void)i;
    ui->app.tampil_sistem = !ui->app.tampil_sistem;
    return TCL_OK;
}

static void gambar(struct pk_ui *ui);

/* Nama status yang mudah dibaca (huruf /proc/<pid>/stat). */
static const char *nama_status(char kode, int bahasa)
{
    static const char *id[] = {"Berjalan", "Tidur", "Tidur", "Berhenti",
                               "Zombi", "Mati", "Bangun", "Parkir", "Idle"};
    static const char *en[] = {"Running", "Sleeping", "Sleeping", "Stopped",
                               "Zombie", "Dead", "Wakekill", "Parked", "Idle"};
    int i = -1;
    switch (kode) {
    case 'R': i = 0; break;
    case 'S': i = 1; break;
    case 'D': i = 2; break;
    case 'T': i = 3; break;
    case 'Z': i = 4; break;
    case 'X': i = 5; break;
    case 'W': i = 6; break;
    case 'P': i = 7; break;
    case 'I': i = 8; break;
    default: return "?";
    }
    return bahasa ? en[i] : id[i];
}

/* Isi kotak cari disimpan ke model, lalu tabel digambar ulang. */
static int cmd_saring(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    struct pk_ui *ui = cd;
    (void)argc; (void)argv;
    const char *isi = Tcl_GetVar(i, "cari", TCL_GLOBAL_ONLY);
    snprintf(ui->app.cari, sizeof ui->app.cari, "%s", isi ? isi : "");
    gambar(ui);
    return TCL_OK;
}

static int cmd_bahasa(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    struct pk_ui *ui = cd;
    if (argc < 2)
        return TCL_ERROR;
    ui->app.bahasa = atoi(argv[1]) ? 1 : 0;
    /* ganti judul kolom tanpa restart */
    int n = ui->app.bahasa;
    char skrip[1024];
    snprintf(skrip, sizeof skrip,
        ".atas.judul configure -text {%s};"
        ".cari.l configure -text {%s};"
        ".cari.c configure -text {%s};"
        ".t heading #0 -text {%s}; .t heading pid -text {%s};"
        ".t heading user -text {%s}; .t heading status -text {%s};"
        ".t heading cpu -text {%s}; .t heading mem -text {%s};"
        ".t heading thread -text {%s};",
        T_judul[n], T_cari[n], T_sistem[n],
        T_kol_nama[n], T_kol_pid[n], T_kol_user[n], T_kol_status[n],
        T_kol_cpu[n], T_kol_mem[n], T_kol_thread[n]);
    tk_jalan(i, skrip, NULL, 0);
    return TCL_OK;
}

/* ---------- isi tabel dengan data nyata ---------- */
static void gambar(struct pk_ui *ui)
{
    Tcl_Interp *i = ui->interp;
    struct pk_app *a = &ui->app;

    /* Semua baris disusun lalu dieksekusi dalam SATU Tcl_Eval. Kalau tiap baris
     * memakai Tcl_Eval sendiri-sendiri, isi tabel hilang di antara pemanggilan. */
    size_t kapasitas = 4096;
    char *skrip = malloc(kapasitas);
    if (!skrip)
        return;
    size_t pos = 0;

#define TAMBAH(...)                                                          \
    do {                                                                     \
        for (;;) {                                                           \
            int perlu = snprintf(skrip + pos, kapasitas - pos, __VA_ARGS__);  \
            if (perlu >= 0 && (size_t)perlu < kapasitas - pos) {              \
                pos += (size_t)perlu;                                         \
                break;                                                        \
            }                                                                \
            kapasitas = kapasitas * 2 + (size_t)(perlu > 0 ? perlu : 0);      \
            char *tmp = realloc(skrip, kapasitas);                            \
            if (!tmp) { free(skrip); return; }                                \
            skrip = tmp;                                                      \
        }                                                                     \
    } while (0)

    TAMBAH(".t delete [.t children {}];");

    int baris = 0;
    for (int g = 0; g < a->ngrup && baris < 1000; g++) {
        struct pk_grup *gr = &a->grup[g];
        if (!a->tampil_sistem && gr->kategori == PK_KAT_SISTEM)
            continue;

        /* saring menurut kotak cari (tanpa peduli besar-kecil huruf) */
        if (a->cari[0]) {
            char kecil_nama[PK_NAME_MAX], kecil_cari[64];
            snprintf(kecil_nama, sizeof kecil_nama, "%s", gr->nama);
            snprintf(kecil_cari, sizeof kecil_cari, "%s", a->cari);
            for (char *c = kecil_nama; *c; c++) *c = (char)tolower((unsigned char)*c);
            for (char *c = kecil_cari; *c; c++) *c = (char)tolower((unsigned char)*c);
            if (!strstr(kecil_nama, kecil_cari))
                continue;
        }

        char nama_aman[PK_NAME_MAX * 2];
        tk_aman(gr->nama, nama_aman, sizeof nama_aman);

        if (gr->pertama >= 0 && gr->pertama < a->nprocs) {
            /* satu proses: tampilkan seperti baris proses biasa */
            struct pk_proc *p = &a->procs[gr->pertama];
            char user_aman[64];
            tk_aman(p->user, user_aman, sizeof user_aman);
            TAMBAH(".t insert {} end -id {g%d} -text {%s} "
                   "-values [list %d {%s} {%s} %.1f %.1fM %d];",
                   g, nama_aman, (int)p->pid, user_aman,
                   nama_status(p->state, a->bahasa),
                   gr->cpu, gr->mem / 1048576.0, p->threads);
        } else {
            TAMBAH(".t insert {} end -id {g%d} -text {%s (%d)} "
                   "-values [list {} {} {} %.1f %.1fM {}];",
                   g, nama_aman, gr->jumlah, gr->cpu, gr->mem / 1048576.0);
        }
        baris++;
    }

    /* bilah status */
    double mem_pct = a->sys.mem_total_kb > 0
                         ? (double)(a->sys.mem_total_kb - a->sys.mem_avail_kb)
                               / (double)a->sys.mem_total_kb * 100.0
                         : 0.0;
    TAMBAH(".status.kiri configure -text [format {%s} %d %d %.0f %.0f];",
           T_ringkas[a->bahasa], a->nprocs, a->ngrup, a->cpu_sistem, mem_pct);
    TAMBAH(".status.kanan configure -text \"CPU %dx\" ;", a->sys.ncpu);

#undef TAMBAH

    char galat[512];
    if (tk_jalan(i, skrip, galat, sizeof galat) != 0 && getenv("KABATASK_DEBUG"))
        fprintf(stderr, "galat gambar: %s\n", galat);
    free(skrip);
}

/* ---------- API ---------- */
void pk_ui_init(struct pk_ui **keluar, Tcl_Interp *interp)
{
    struct pk_ui *ui = calloc(1, sizeof *ui);
    if (!ui) {
        fprintf(stderr, "kehabisan memori\n");
        exit(1);
    }
    ui->interp = interp;
    ui->app.bahasa = 0;
    ui->app.tampil_sistem = 1;
    ui->indeks_terpilih = -1;

    pasang_gaya(interp);
    bangun(ui);

    Tcl_CreateCommand(interp, "kabatask_pause", cmd_pause, ui, NULL);
    Tcl_CreateCommand(interp, "kabatask_sistem", cmd_sistem, ui, NULL);
    Tcl_CreateCommand(interp, "kabatask_setbhs", cmd_bahasa, ui, NULL);
    Tcl_CreateCommand(interp, "kabatask_saring", cmd_saring, ui, NULL);

    *keluar = ui;
}

void pk_ui_detak(struct pk_ui *ui)
{
    if (!ui || ui->jeda)
        return;
    pk_detak(&ui->app);
    gambar(ui);
}

int pk_ui_jeda(const struct pk_ui *ui)
{
    return ui ? ui->jeda : 0;
}

void pk_ui_bebas(struct pk_ui *ui)
{
    free(ui);
}
