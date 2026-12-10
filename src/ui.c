/* ui.c — antarmuka KabaTask-C, disusun seperti Windows 11 Task Manager:
 *
 *   ┌───────────────────────────────────────────────────────────────┐
 *   │ KabaTask-C              [ID][EN]            [Jeda]            │  bilah atas
 *   ├──────────┬────────────────────────────────────────────────────┤
 *   │ Proses   │  ┌ CPU ┐ ┌ Memori ┐ ┌ Disk ┐ ┌ Jaringan ┐          │  kartu
 *   │ Kinerja  │  └─────┘ └────────┘ └──────┘ └──────────┘          │
 *   │ Tentang  │  [Cari……]  □ Tampilkan proses sistem               │
 *   │          │  Nama / PID / Pengguna / Status / CPU / Memori /   │  tabel
 *   │          │  Thread                                             │
 *   ├──────────┴────────────────────────────────────────────────────┤
 *   │ 226 proses · 210 grup · CPU 24% · RAM 65%         CPU 4×     │  status
 *   └───────────────────────────────────────────────────────────────┘
 *
 * Catatan penting: seluruh perintah Tcl disusun dalam satu buffer lalu
 * dijalankan dengan SATU Tcl_Eval. Mengirim perintah satu per satu membuat Tk
 * membuang sisipan sebelumnya — tabel jadi kosong.
 */
#include "ui.h"
#include "ikon.h"

#include "model.h"
#include "tkwrap.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/select.h>
#include <time.h>

#ifndef PK_VERSI_TEKS
#if defined(KABATASK_VERSI)
#define PK_VERSI_TEKS KABATASK_VERSI
#else
#define PK_VERSI_TEKS "0.0.0"
#endif
#endif

/* --- palet gelap, mengikuti Windows 11 ---------------------------------- */
#define WARNA_BG      "#202020"
#define WARNA_PANEL   "#272727"
#define WARNA_PANEL2  "#2d2d2d"
#define WARNA_GARIS   "#3a3a3a"
#define WARNA_TEKS    "#f2f2f2"
#define WARNA_REDUP   "#a8a8a8"
#define WARNA_AKSEN   "#4cc2ff"
#define WARNA_ZEBRA   "#262626"
#define WARNA_ISI     "#1f4d63"   /* isi grafik: biru tua */

#define FONT          "{{DejaVu Sans} 9}"
#define FONT_KECIL    "{{DejaVu Sans} 8}"
#define FONT_JUDUL    "{{DejaVu Sans} 20}"
/* Angka kartu mini sengaja lebih kecil daripada angka utama panel: dulu
 * 13 pt membuat persen di kartu kiri terlihat lebih besar daripada judul
 * dan keterangannya (keluhan "persentase nya kebesaran"). */
#define FONT_ANGKA    "{{DejaVu Sans} 12}"
#define FONT_KARTU    "{{DejaVu Sans} 10}"
#define FONT_TAB      "{{DejaVu Sans} 10}"

struct pk_ui {
    Tcl_Interp *interp;
    struct pk_app app;

    int jeda;
    int halaman;            /* 0 = Proses, 1 = Kinerja, 2 = Tentang */
    int indeks_terpilih;
    int skrip_bahasa;       /* 0 = id, 1 = en */

    /* riwayat untuk grafik (60 sampel = 60 detik) */
    double riwayat_cpu[60];
    double riwayat_mem[60];
    double riwayat_disk[60];
    double riwayat_net[60];
    double riwayat_gpu[60];
    int nriwayat;

    struct pk_gpuinfo gpuinfo;      /* dibaca ulang tiap detak (sysfs, murah) */
    struct pk_suhu_cpu suhu_cpu;    /* hwmon: suhu/kipas CPU (m42) */

    struct pk_cpuinfo cpuinfo;      /* dibaca sekali saat mulai */
    int mhz_sekarang;

    int kinerja_jenis;      /* 0 CPU, 1 Memori, 2 Disk, 3 Jaringan, 4 GPU */

    /* Tabel Proses dibangun ulang tiap detak. Dulu caranya "delete" semua baris
     * lalu "insert" lagi — penandaan pengguna ikut terhapus, sehingga baris
     * yang baru diklik langsung hilang tandanya. Sekarang pilihan disimpan di
     * sini dan dipasang kembali setiap kali tabel digambar.
     *   proses_terpilih : indeks grup (id baris "g<indeks>")
     *   pid_terpilih    : PID proses yang dipilih (lebih stabil daripada
     *                     urutan, karena urutan berubah mengikuti beban) */
    int proses_terpilih;
    pid_t pid_terpilih;
    /* Nama grup yang dipilih. PID saja TIDAK cukup: jumlah proses dalam grup
     * berubah-ubah (mis. "firefox-bin (83112)" bisa menjadi "(3 proses)" saat
     * jumlah anggotanya berubah), sehingga baris yang sama tidak lagi punya
     * teks ber-PID dan pilihan lama dianggap hilang. Nama grup stabil. */
    char nama_terpilih[PK_NAME_MAX];
    int pilihan_hilang;     /* berapa detak berturut-turut barisnya tak ditemukan */
    int hasil_cari;         /* jumlah baris yang lolos saringan pencarian */
    /* 1 = tabel sedang dibangun ulang. Selama itu, event <<TreeviewSelect>>
     * yang dipicu Tk sendiri (karena baris dihapus/disisipkan) DIABAIKAN —
     * dulu event itu menimpa pilihan pengguna sehingga tandanya melompat ke
     * baris lain atau hilang sama sekali. */
    int sedang_menggambar;
    int peringatan_gpu;
};

/* --- teks dua bahasa ---------------------------------------------------- */

static const char *T_judul[2]   = {"Proses", "Processes"};
static const char *T_kinerja[2] = {"Kinerja", "Performance"};
static const char *T_tentang[2] = {"Tentang", "About"};
static const char *T_cari[2]    = {"Cari nama atau PID", "Search name or PID"};
static const char *T_sistem[2]  = {"Tampilkan proses sistem", "Show system processes"};
static const char *T_jeda[2]    = {"Jeda", "Pause"};
static const char *T_lanjut[2]  = {"Lanjut", "Resume"};

static const char *T_kol_nama[2]   = {"Nama", "Name"};
static const char *T_kol_pid[2]    = {"PID", "PID"};
static const char *T_kol_user[2]   = {"Pengguna", "User"};
static const char *T_kol_status[2] = {"Status", "Status"};
static const char *T_kol_cpu[2]    = {"CPU", "CPU"};
/* Kolom memori memakai PSS. Judulnya diberi keterangan supaya tidak ada
 * yang menyangka ini RSS seperti di ps/top. */
static const char *T_kol_mem[2]    = {"Memori (PSS)", "Memory (PSS)"};
/* Satuan laju. Bahasa Indonesia memakai "dtk" (detik), bahasa Inggris "s".
 * Dulu satuan ini ditulis harfiah "MB/dtk" di enam tempat, sehingga setelah
 * menekan EN angka di kartu dan grafik tetap berbahasa Indonesia. */
static const char *T_satuan[2] = {"dtk", "s"};
static const char *T_saring_mem[2] = {
    "Memori (PSS) — memori bersama sudah dibagi ke tiap proses",
    "Memory (PSS) — shared memory already split across processes"};
static const char *T_kol_thread[2] = {"Thread", "Threads"};

static const char *T_kartu_cpu[2]  = {"CPU", "CPU"};
static const char *T_kartu_mem[2]  = {"Memori", "Memory"};
static const char *T_kartu_disk[2] = {"Disk", "Disk"};
static const char *T_kartu_net[2]  = {"Jaringan", "Network"};

static const char *T_ringkas[2] = {
    "%d proses · %d grup · CPU %.0f%% · RAM %.0f%%",
    "%d processes · %d groups · CPU %.0f%% · RAM %.0f%%"};


static const char *T_kredit[2] = {
    "Dibuat oleh Katon Bagaskoro",
    "Made by Katon Bagaskoro"};
static const char *T_ai[2] = {
    "Dikembangkan bersama 19 model AI",
    "Built with 19 AI models"};
static const char *T_donasi[2] = {"Dukung pengembangan:", "Support development:"};
static const char *T_lisensi[2] = {"Lisensi MIT", "MIT License"};
static const char *T_persen[2]      = {"% Pemakaian", "% Utilization"};
static const char *T_60detik[2]     = {"60 detik terakhir", "60 seconds"};
static const char *T_pemakaian[2]   = {"Pemakaian", "Utilization"};
static const char *T_kecepatan[2]   = {"Kecepatan", "Speed"};
static const char *T_proses_lbl[2]  = {"Proses", "Processes"};
static const char *T_thread_lbl[2]  = {"Thread", "Threads"};
static const char *T_inti_lbl[2]    = {"Inti", "Cores"};
static const char *T_logis_lbl[2]   = {"Prosesor logis", "Logical processors"};
static const char *T_uptime_lbl[2]  = {"Uptime", "Uptime"};
static const char *T_cache_lbl[2]   = {"Cache", "Cache"};
static const char *T_gpu[2]         = {"GPU", "GPU"};
static const char *T_tidak_tersedia[2] = {"tidak tersedia", "not available"};
static const char *T_pesan_gpu[2] = {
    "Kartu grafis tidak ditemukan di /sys/class/drm.\n"
    "Kemungkinan driver belum memuat, atau mesin ini memakai grafis virtual.",
    "No graphics card found in /sys/class/drm.\n"
    "The driver may not be loaded, or this machine uses virtual graphics."};
static const char *T_pakai[2]       = {"Pakai", "Use"};
static const char *T_tersedia[2]    = {"Tersedia", "Available"};
static const char *T_terpakai[2]    = {"Terpakai", "In use"};
static const char *T_cadangan[2]    = {"Cadangan", "Cached"};
static const char *T_baca[2]        = {"Baca", "Read"};
static const char *T_tulis[2]       = {"Tulis", "Write"};
static const char *T_terima[2]      = {"Terima", "Receive"};
static const char *T_kirim[2]       = {"Kirim", "Send"};
static const char *T_puncak[2]      = {"Puncak", "Peak"};
static const char *T_waktu_aktif[2] = {"Waktu aktif", "Active time"};
static const char *T_laju[2]        = {"Laju", "Throughput"};
static const char *T_driver[2]      = {"Driver", "Driver"};
static const char *T_kartu[2]       = {"Kartu", "Card"};
static const char *T_memori_gpu[2]  = {"Memori", "Memory"};
static const char *T_suhu[2]        = {"Suhu", "Temperature"};
static const char *T_kipas[2]       = {"Kipas", "Fan"};
static const char *T_frekuensi[2]   = {"Frekuensi", "Frequency"};
/* Nilai suhu selalu disertai NAMA SENSORNYA (coretemp/k10temp/acpitz).
 * acpitz di banyak laptop adalah sensor motherboard, bukan inti CPU — tanpa
 * nama sensor, angkanya menyesatkan. */
static const char *T_suhu_cpu[2]    = {"Suhu CPU", "CPU temperature"};
static const char *T_kipas_cpu[2]   = {"Kipas CPU", "CPU fan"};
static const char *T_tak_ada_sensor[2] = {"tidak ada sensor", "no sensor"};
/* iGPU Intel tidak punya sensor suhu sendiri; angka yang ditampilkan adalah
 * suhu paket CPU. Kalimat ini WAJIB ikut, supaya tidak dikira suhu GPU. */
static const char *T_suhu_paket[2] = {"paket CPU", "CPU package"};
/* Satu kipas untuk seluruh perangkat (laptop): angka yang sama mendinginkan
 * CPU dan GPU. Ditampilkan di halaman GPU, tetapi disebut apa adanya. */
static const char *T_kipas_perangkat[2] = {"kipas perangkat", "device fan"};
static const char *T_catatan[2]     = {"Catatan", "Note"};
static const char *T_tidak_terbaca[2] = {"tidak terbaca", "not readable"};
static const char *T_memori_n[2]    = {"Memori", "Memory"};
static const char *T_cadangan_pct[2] = {"Cadangan %", "Cached %"};
static const char *T_pemakaian_pct[2] = {"Pemakaian %", "Usage %"};
static const char *T_akhiri[2]      = {"Akhiri tugas", "End task"};
static const char *T_tanya_akhiri[2] = {
    "Akhiri tugas \"%s\" (PID %d)?\n\nProses akan diberi sinyal berhenti "
    "(SIGTERM) supaya bisa menyimpan pekerjaan lebih dulu.",
    "End task \"%s\" (PID %d)?\n\nThe process will be asked to stop "
    "(SIGTERM) so it can save its work first."};
static const char *T_grup[2] = {
    "Baris ini gabungan %d proses. Pilih satu proses di dalamnya "
    "(klik tanda segitiga) lalu tekan Akhiri tugas.",
    "This row combines %d processes. Open it (click the triangle) and pick one "
    "process, then press End task."};
static const char *T_butuh_admin[2] = {
    "Proses milik sistem atau pengguna lain — dibutuhkan hak administrator.",
    "The process belongs to the system or another user — administrator rights are needed."};

/* Warna khas Windows 11 untuk tiap jenis halaman Kinerja. */
#define WARNA_CPU   "#4cc2ff"
#define WARNA_MEM   "#8b7cf6"
#define WARNA_DISK  "#3ecf8e"
#define WARNA_NET   "#f2c14e"
#define WARNA_GPU   "#ef7a5f"

/* --- perkakas ----------------------------------------------------------- */

static void gambar(struct pk_ui *ui);
static void gambar_kinerja(struct pk_ui *ui);

/* Nama status yang mudah dibaca. */
static const char *nama_status(char kode, int bahasa)
{
    static const char *id[] = {"Berjalan", "Tidur", "Menunggu", "Berhenti",
                               "Zombi", "Mati", "Bangun", "Parkir", "Idle"};
    static const char *en[] = {"Running", "Sleeping", "Waiting", "Stopped",
                               "Zombie", "Dead", "Wakekill", "Parked", "Idle"};
    int i;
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

/* --- penyusun skrip yang tumbuh sendiri -------------------------------- */

struct penyusun {
    char *isi;
    size_t pos, kapasitas;
    int gagal;
};

static void ps_awal(struct penyusun *p)
{
    p->kapasitas = 8192;
    p->pos = 0;
    p->gagal = 0;
    p->isi = malloc(p->kapasitas);
    if (p->isi)
        p->isi[0] = '\0';
    else
        p->gagal = 1;
}

static void ps_tambah(struct penyusun *p, const char *format, ...)
{
    if (p->gagal)
        return;
    va_list ap;
    for (;;) {
        va_start(ap, format);
        int perlu = vsnprintf(p->isi + p->pos, p->kapasitas - p->pos, format, ap);
        va_end(ap);
        if (perlu >= 0 && (size_t)perlu < p->kapasitas - p->pos) {
            p->pos += (size_t)perlu;
            return;
        }
        size_t baru = p->kapasitas * 2 + (size_t)(perlu > 0 ? perlu : 0);
        char *tmp = realloc(p->isi, baru);
        if (!tmp) {
            p->gagal = 1;
            return;
        }
        p->isi = tmp;
        p->kapasitas = baru;
    }
}

/* Jalankan skrip yang sudah disusun.
 *
 * Dulu seluruh skrip dijalankan sebagai SATU Tcl_Eval. Kalau satu perintah saja
 * gagal (misalnya karena widget belum ada), Tcl berhenti di situ dan SEMUA
 * perintah berikutnya tidak pernah jalan — inilah sebabnya tombol ID/EN tidak
 * mengubah sebagian teks, terutama di halaman Tentang.
 *
 * Sekarang skrip dipecah per perintah dan tiap perintah dijalankan sendiri, jadi
 * satu perintah gagal tidak membatalkan sisanya. Pemecahan menghormati kurung
 * kurawal, kurung siku, dan tanda kutip: ";" di dalam {DejaVu Sans} atau
 * {Treeview.treearea -sticky nswe} tidak dianggap pemisah.
 */
static void ps_jalan(Tcl_Interp *interp, struct penyusun *p)
{
    if (p->gagal || !p->isi) {
        free(p->isi);
        p->isi = NULL;
        return;
    }

    char *mulai = p->isi;
    while (*mulai) {
        int kurawal = 0, siku = 0;
        char kutip = 0;
        char *k = mulai;
        while (*k) {
            char c = *k;
            if (c == '\\' && k[1]) {
                k += 2;
                continue;
            }
            if (kutip) {
                if (c == kutip)
                    kutip = 0;
            } else if (c == '"') {
                kutip = '"';
            } else if (c == '{') {
                kurawal++;
            } else if (c == '}') {
                if (kurawal > 0)
                    kurawal--;
            } else if (c == '[') {
                siku++;
            } else if (c == ']') {
                if (siku > 0)
                    siku--;
            } else if (c == ';' && kurawal == 0 && siku == 0) {
                break;
            }
            k++;
        }

        char *akhir = k;                 /* menunjuk ';' atau '\0' */
        char simpan = *akhir;
        *akhir = '\0';

        /* lewati perintah yang isinya hanya spasi */
        char *m = mulai;
        while (*m == ' ' || *m == '\t' || *m == '\n' || *m == '\r')
            m++;
        if (*m) {
            char galat[512];
            if (tk_jalan(interp, m, galat, sizeof galat) != 0 &&
                getenv("KABATASK_DEBUG"))
                fprintf(stderr, "galat UI (dilewati): %s\n  perintah: %.300s\n",
                        galat, m);
        }
        *akhir = simpan;

        if (!simpan)
            break;
        mulai = akhir + 1;
    }

    free(p->isi);
    p->isi = NULL;
}

/* --- pembangunan antarmuka sekali jalan -------------------------------- */

static void pasang_gaya(Tcl_Interp *i)
{
    struct penyusun p;
    ps_awal(&p);
    ps_tambah(&p, "ttk::style theme use clam;");
    ps_tambah(&p, "ttk::style configure TFrame -background %s;", WARNA_BG);
    ps_tambah(&p, "ttk::style configure TLabel -background %s -foreground %s;",
              WARNA_BG, WARNA_TEKS);
    ps_tambah(&p, "ttk::style configure Dim.TLabel -background %s -foreground %s -font %s;",
              WARNA_BG, WARNA_REDUP, FONT_KECIL);
    ps_tambah(&p, "ttk::style configure TButton -background %s -foreground %s -borderwidth 0 "
                  "-padding {10 5} -font %s;", WARNA_PANEL2, WARNA_TEKS, FONT);
    ps_tambah(&p, "ttk::style map TButton -background [list active #3a3a3a pressed #1a1a1a];");
    ps_tambah(&p, "ttk::style configure TCheckbutton -background %s -foreground %s -font %s;",
              WARNA_BG, WARNA_TEKS, FONT);
    ps_tambah(&p, "ttk::style map TCheckbutton -background [list active %s];", WARNA_BG);
    ps_tambah(&p, "ttk::style configure TEntry -fieldbackground %s -foreground %s "
                  "-insertcolor %s -borderwidth 0 -padding 5 -font %s;",
              WARNA_PANEL2, WARNA_TEKS, WARNA_TEKS, FONT);

    /* kartu ringkasan */
    /* Kartu yang bisa diklik diberi rupa tombol: latar panel, bingkai tipis,
     * dan perubahan warna saat kursor di atasnya. Sebelumnya kartu polos
     * sehingga tidak terlihat bisa diklik. */
    ps_tambah(&p, "ttk::style configure Kartu.TFrame -background %s -relief flat "
                  "-borderwidth 1 -bordercolor %s;", WARNA_PANEL, WARNA_GARIS);
    ps_tambah(&p, "ttk::style configure KartuPilih.TFrame -background #2a3a45 "
                  "-relief flat -borderwidth 1 -bordercolor %s;", WARNA_AKSEN);
    ps_tambah(&p, "ttk::style configure Sorot.TFrame -background #313131 "
                  "-relief flat -borderwidth 1 -bordercolor #4a4a4a;");
    ps_tambah(&p, "ttk::style configure KartuJudul.TLabel -background %s -foreground %s -font %s;",
              WARNA_PANEL, WARNA_REDUP, FONT_KECIL);
    ps_tambah(&p, "ttk::style configure KartuAngka.TLabel -background %s -foreground %s -font %s;",
              WARNA_PANEL, WARNA_TEKS, FONT_ANGKA);
    ps_tambah(&p, "ttk::style configure KartuMiniAngka.TLabel -background %s "
                  "-foreground %s -font %s;", WARNA_PANEL, WARNA_TEKS, FONT_KARTU);
    /* keterangan kecil di bawah judul: lebih kecil dan lebih redup daripada
     * judul kartu, supaya hierarkinya jelas dan tidak berdesakan. */
    ps_tambah(&p, "ttk::style configure Keterangan.TLabel -background %s "
                  "-foreground #8a8a8a -font {{DejaVu Sans} 8};", WARNA_PANEL);

    /* tabel */
    ps_tambah(&p, "ttk::style configure Dark.Treeview -background %s -fieldbackground %s "
                  "-foreground %s -rowheight 24 -borderwidth 0 -font %s;",
              WARNA_BG, WARNA_BG, WARNA_TEKS, FONT);
    ps_tambah(&p, "ttk::style configure Dark.Treeview.Heading -background %s -foreground %s "
                  "-relief flat -borderwidth 0 -font %s;",
              WARNA_BG, WARNA_REDUP, FONT_KECIL);
    ps_tambah(&p, "ttk::style map Dark.Treeview -background [list selected #2b4f66];");
    ps_tambah(&p, "ttk::style map Dark.Treeview -foreground [list selected #ffffff];");
    ps_tambah(&p, "ttk::style layout Dark.Treeview {Treeview.treearea -sticky nswe};");

    /* scrollbar gelap */
    ps_tambah(&p, "ttk::style configure Dark.Vertical.TScrollbar -background %s "
                  "-troughcolor %s -bordercolor %s -arrowcolor %s -width 12 "
                  "-borderwidth 0 -arrowsize 12;", WARNA_PANEL2, WARNA_BG, WARNA_BG, WARNA_REDUP);
    ps_tambah(&p, "ttk::style map Dark.Vertical.TScrollbar -background "
                  "[list active #3a3a3a pressed #444444];");

    /* sidebar */
    ps_tambah(&p, "ttk::style configure Sisi.TFrame -background %s;", WARNA_PANEL);
    ps_tambah(&p, "ttk::style configure Sisi.TLabel -background %s -foreground %s -font %s;",
              WARNA_PANEL, WARNA_TEKS, FONT_TAB);
    /* butir aktif: biru Windows 11. dulu baris ini punya 3 argumen tetapi
     * formatnya hanya butuh 1, sehingga yang tercetak justru WARNA_PANEL2 dan
     * butir aktif tidak pernah biru. */
    ps_tambah(&p, "ttk::style configure SisiAktif.TLabel -background #1f4a63 "
                  "-foreground #ffffff -font %s;", FONT_TAB);
    ps_jalan(i, &p);
}

static void bangun(struct pk_ui *ui)
{
    Tcl_Interp *i = ui->interp;
    int n = 0;                        /* bahasa awal Indonesia */

    struct penyusun p;
    ps_awal(&p);

    /* Variabel yang dipakai entry/cek. Dideklarasikan lebih dulu supaya
     * -textvariable tidak membuat variabel baru bertipe salah. */
    ps_tambah(&p, "set ::cari {};");
    ps_tambah(&p, "set ::tampil_sistem %d;", ui->app.tampil_sistem);

    ps_tambah(&p, "wm title . {KabaTask-C};");
    {
        /* Ikon jendela (taskbar / Alt-Tab). Dulu tidak ada sama sekali, sehingga
         * XFCE menampilkan ikon bawaan Tk yang tidak ada hubungannya dengan
         * KabaTask-C. Sumbernya: PNG yang dibawa paket, atau berkas di folder
         * ikon repo saat dijalankan dari pohon sumber. Kalau tidak ada, jendela
         * tetap jalan tanpa ikon — bukan alasan untuk gagal. */
        const char *calon[] = {
            "/usr/share/icons/hicolor/128x128/apps/kabatask-c.png",
            "/usr/share/icons/hicolor/64x64/apps/kabatask-c.png",
            "ikon/kabatask-64.png",
            "../ikon/kabatask-64.png",
            "/usr/share/icons/hicolor/128x128/apps/kabatask.png",
            NULL};
        const char *pakai = NULL;
        for (int k = 0; calon[k] && !pakai; k++)
            if (access(calon[k], R_OK) == 0)
                pakai = calon[k];
        if (pakai) {
            char aman[300];
            tk_kutip(pakai, aman, sizeof aman);
            ps_tambah(&p, "catch {image create photo ::ikon_app -file %s};", aman);
            /* -default: berlaku juga untuk toplevel lain (dialog), sehingga
             * taskbar/Alt-Tab selalu memakai ikon ini, bukan ikon bawaan Tk. */
            ps_tambah(&p, "catch {wm iconphoto . -default ::ikon_app};");
            /* nama ikon untuk window manager; pasangan WM_CLASS diatur lewat
             * argv[0]/kelas aplikasi oleh X, bukan perintah Tcl */
            ps_tambah(&p, "catch {wm iconname . {KabaTask-C}};");
        }
    }
    {
        /* Ukuran bawaan 1060x680; KABATASK_UKURAN="1366x720" dipakai skrip uji
         * untuk meniru layar pengguna (mis. 1366x768). */
        const char *ukuran = getenv("KABATASK_UKURAN");
        ps_tambah(&p, "wm geometry . %s;", ukuran && *ukuran ? ukuran : "1060x680");
    }
    ps_tambah(&p, "wm minsize . 820 520;");
    ps_tambah(&p, ". configure -background %s;", WARNA_BG);

    /* ---------- bilah atas ---------- */
    ps_tambah(&p, "ttk::frame .atas -style TFrame;");
    ps_tambah(&p, "ttk::label .atas.judul -text {KabaTask-C} -font {{DejaVu Sans} 12};");
    ps_tambah(&p, "pack .atas.judul -side left -padx {14 0} -pady 10;");
    ps_tambah(&p, "ttk::button .atas.en -text {EN} -width 3 -command {kabatask_setbhs 1};");
    ps_tambah(&p, "ttk::button .atas.id -text {ID} -width 3 -command {kabatask_setbhs 0};");
    ps_tambah(&p, "pack .atas.en -side right -padx {0 14};");
    ps_tambah(&p, "pack .atas.id -side right -padx {0 4};");
    ps_tambah(&p, "ttk::button .atas.jeda -text {%s} -command {kabatask_pause};",
              T_jeda[n]);
    ps_tambah(&p, "pack .atas.jeda -side right -padx {0 16};");
    ps_tambah(&p, "pack .atas -fill x -side top;");

    /* garis pemisah */
    ps_tambah(&p, "frame .garis -background %s -height 1 -borderwidth 0 "
                  "-highlightthickness 0;", WARNA_GARIS);
    ps_tambah(&p, "pack .garis -fill x -side top;");

    /* ---------- bilah status (dipasang lebih dulu: pack memberi ruang
       sesuai urutan, kalau dipasang terakhir ia terpotong) ---------- */
    ps_tambah(&p, "ttk::frame .status -style TFrame;");
    ps_tambah(&p, "ttk::label .status.kiri -text {} -style Dim.TLabel;");
    ps_tambah(&p, "pack .status.kiri -side left -padx 14 -pady 6;");
    ps_tambah(&p, "ttk::label .status.kanan -text {} -style Dim.TLabel;");
    ps_tambah(&p, "pack .status.kanan -side right -padx 14 -pady 6;");
    ps_tambah(&p, "pack .status -fill x -side bottom;");

    /* ---------- batang isi: sidebar + halaman ---------- */
    ps_tambah(&p, "ttk::frame .batang -style TFrame;");
    ps_tambah(&p, "pack .batang -fill both -expand 1 -side top;");

    ps_tambah(&p, "ttk::frame .batang.sisi -style Sisi.TFrame;");
    ps_tambah(&p, "pack .batang.sisi -side left -fill y;");
    ps_tambah(&p, "ttk::frame .batang.sisi.dalam -style Sisi.TFrame;");
    ps_tambah(&p, "pack .batang.sisi.dalam -fill x -padx 8 -pady 10;");

    /* butir sidebar. Label teksnya ditaruh di .t supaya warna "terpilih" bisa
     * diganti saat bahasa berganti — dulu teksnya ada di widget induk, jadi
     * perintah "-text" tidak pernah sampai ke label yang tampak di layar. */
    static const char *butir[] = {"proses", "kinerja", "tentang"};
    for (int k = 0; k < 3; k++) {
        const char *teks = k == 0 ? T_judul[n] : (k == 1 ? T_kinerja[n] : T_tentang[n]);
        ps_tambah(&p, "ttk::frame .batang.sisi.dalam.%s -style Sisi.TFrame;", butir[k]);
        ps_tambah(&p, "pack .batang.sisi.dalam.%s -fill x -pady 1;", butir[k]);
        ps_tambah(&p, "ttk::label .batang.sisi.dalam.%s.t -text {%s} -style Sisi.TLabel "
                      "-anchor w -padding {10 7} -width 13;", butir[k], teks);
        ps_tambah(&p, "pack .batang.sisi.dalam.%s.t -fill x;", butir[k]);
        for (int w = 0; w < 2; w++)
            ps_tambah(&p, "bind .batang.sisi.dalam.%s%s <Button-1> {kabatask_halaman %d};",
                      butir[k], w ? ".t" : "", k);
        ps_tambah(&p, "bind .batang.sisi.dalam.%s <Enter> {catch {.batang.sisi.dalam.%s "
                      "configure -cursor hand2}};", butir[k], butir[k]);
    }

    /* area halaman */
    ps_tambah(&p, "ttk::frame .batang.isi -style TFrame;");
    ps_tambah(&p, "pack .batang.isi -side left -fill both -expand 1;");

    /* ---------- isi halaman: semua di-place, hanya satu yang tampil ---------- */
    ps_tambah(&p, "ttk::frame .batang.isi.tumpuk;");
    ps_tambah(&p, "pack .batang.isi.tumpuk -fill both -expand 1;");
    /* semua halaman menempati sel 0,0; hanya satu yang di-gridkan */
    ps_tambah(&p, "grid rowconfigure .batang.isi.tumpuk 0 -weight 1;");
    ps_tambah(&p, "grid columnconfigure .batang.isi.tumpuk 0 -weight 1;");

    /* ---------- HALAMAN 1: PROSES ---------- */
    ps_tambah(&p, "ttk::frame .batang.isi.tumpuk.proses;");
    ps_tambah(&p, "grid .batang.isi.tumpuk.proses -in .batang.isi.tumpuk -row 0 -column 0 -sticky nsew;");

    /* kartu ringkasan */
    ps_tambah(&p, "ttk::frame .batang.isi.tumpuk.proses.kartu -style TFrame;");
    ps_tambah(&p, "pack .batang.isi.tumpuk.proses.kartu -fill x -padx 14 -pady {12 6};");
    static const char *nama_kartu[] = {"cpu", "mem", "disk", "net"};
    static const char *judul_kartu[] = {"CPU", "Memori", "Disk", "Jaringan"};
    for (int k = 0; k < 4; k++) {
        const char *judul = k == 0 ? T_kartu_cpu[n] : k == 1 ? T_kartu_mem[n]
                            : k == 2 ? T_kartu_disk[n] : T_kartu_net[n];
        (void)judul_kartu;
        ps_tambah(&p, "ttk::frame .batang.isi.tumpuk.proses.kartu.%s -style Kartu.TFrame;", nama_kartu[k]);
        ps_tambah(&p, "pack .batang.isi.tumpuk.proses.kartu.%s -side left -fill x -expand 1 -padx {0 8};",
                  nama_kartu[k]);
        ps_tambah(&p, "ttk::label .batang.isi.tumpuk.proses.kartu.%s.j -text {%s} -style KartuJudul.TLabel "
                      "-anchor w;", nama_kartu[k], judul);
        ps_tambah(&p, "pack .batang.isi.tumpuk.proses.kartu.%s.j -anchor w -padx 10 -pady {7 0};", nama_kartu[k]);
        ps_tambah(&p, "ttk::label .batang.isi.tumpuk.proses.kartu.%s.a -text {—} -style KartuAngka.TLabel "
                      "-anchor w;", nama_kartu[k]);
        ps_tambah(&p, "pack .batang.isi.tumpuk.proses.kartu.%s.a -anchor w -padx 10 -pady {0 8};", nama_kartu[k]);
    }
    /* kartu keempat tidak perlu jarak kanan */
    ps_tambah(&p, "pack configure .batang.isi.tumpuk.proses.kartu.net -padx 0;");

    /* baris cari + sakelar */
    ps_tambah(&p, "ttk::frame .batang.isi.tumpuk.proses.cari -style TFrame;");
    ps_tambah(&p, "pack .batang.isi.tumpuk.proses.cari -fill x -padx 14 -pady {2 6};");
    /* -textvariable WAJIB. Dulu entry ini tidak punya -textvariable, sehingga
     * $::cari yang dibaca kabatask_saring tidak pernah terisi: kotak cari bisa
     * diketik tetapi tidak menyaring apa pun (keluhan "bagian ini belum
     * berfungsi"). */
    ps_tambah(&p, "ttk::entry .batang.isi.tumpuk.proses.cari.e -width 32 "
                  "-textvariable ::cari;");
    /* Petunjuk di dalam kotak: label yang ditempel di atas entry.
     *
     * Dulu petunjuk ini hanya disembunyikan oleh <FocusIn>. Akibatnya, kalau
     * isi kotak berubah TANPA kotaknya difokuskan — Escape, "set ::cari ...",
     * atau jendela tanpa pengelola jendela — label itu tetap menutupi entry
     * dan teks yang diketik tidak terlihat ("kotaknya kosong padahal menyaring").
     * Sekarang petunjuk diatur oleh satu fungsi yang melihat ISI dan FOKUS. */
    ps_tambah(&p, "set ::teks_petunjuk {%s};", T_cari[n]);
    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.proses.cari.eh -text {%s} -style Dim.TLabel;", T_cari[n]);
    ps_tambah(&p, "place .batang.isi.tumpuk.proses.cari.eh -in .batang.isi.tumpuk.proses.cari.e -x 6 -rely 0.5 -anchor w;");
    /* Perhatikan tanda tangannya: {args}. Prosedur ini dipakai sebagai callback
     * trace variabel, dan Tcl memanggil callback trace dengan TIGA argumen
     * (nama variabel, indeks, operasi). Versi pertama dideklarasikan kosong
     * `{}`, sehingga setiap perubahan ::cari gagal dengan
     *     Error: can't set "::cari": wrong # args: should be "kabatask_petunjuk"
     * dan dialog galat Tk muncul di layar. Dengan {args}, panggilan dari trace
     * maupun dari kode kita (tanpa argumen) sama-sama sah. */
    ps_tambah(&p, "proc kabatask_petunjuk {args} {"
                  "  if {$::cari ne {}} {set ::tampil_petunjuk 0}"
                  "  elseif {[focus] eq {.batang.isi.tumpuk.proses.cari.e}} {set ::tampil_petunjuk 0}"
                  "  else {set ::tampil_petunjuk 1};"
                  "  .batang.isi.tumpuk.proses.cari.eh configure "
                  "    -text [expr {$::tampil_petunjuk ? $::teks_petunjuk : {}}];"
                  "};");
    ps_tambah(&p, "bind .batang.isi.tumpuk.proses.cari.e <FocusIn>  {kabatask_petunjuk};");
    ps_tambah(&p, "bind .batang.isi.tumpuk.proses.cari.e <FocusOut> {kabatask_petunjuk};");
    ps_tambah(&p, "pack .batang.isi.tumpuk.proses.cari.e -side left -ipady 3;");
    ps_tambah(&p, "ttk::checkbutton .batang.isi.tumpuk.proses.cari.c -text {%s} -variable ::tampil_sistem "
                  "-command {kabatask_sistem};", T_sistem[n]);
    ps_tambah(&p, "pack .batang.isi.tumpuk.proses.cari.c -side right;");
    /* Tombol Akhiri tugas: tidak aktif sampai ada baris yang dipilih,
     * supaya tidak ada risiko salah tekan. */
    ps_tambah(&p, "ttk::button .batang.isi.tumpuk.proses.cari.akhir -text {%s} "
                  "-command {kabatask_akhirkan} -state disabled;", T_akhiri[n]);
    ps_tambah(&p, "pack .batang.isi.tumpuk.proses.cari.akhir -side right -padx {0 12};");


    /* tabel */
    ps_tambah(&p, "ttk::frame .batang.isi.tumpuk.proses.bingkai -style TFrame;");
    ps_tambah(&p, "pack .batang.isi.tumpuk.proses.bingkai -fill both -expand 1 -padx {14 0} -pady {0 8};");
    ps_tambah(&p, "ttk::scrollbar .batang.isi.tumpuk.proses.bingkai.sb -style Dark.Vertical.TScrollbar -orient vertical -command {.batang.isi.tumpuk.proses.bingkai.t yview};");
    ps_tambah(&p, "ttk::treeview .batang.isi.tumpuk.proses.bingkai.t -style Dark.Treeview "
                  "-columns {pid user status cpu mem thread} -show {tree headings} "
                  "-yscrollcommand {.batang.isi.tumpuk.proses.bingkai.sb set} -selectmode browse "
                  "-height 18;");
    /* dipasang SESUDAH tabelnya ada: bind ke path yang belum ada akan gagal
     * dengan "bad window path name" dan membatalkan sisa skrip. */
    ps_tambah(&p, "bind .batang.isi.tumpuk.proses.bingkai.t <<TreeviewSelect>> "
                  "{kabatask_pilihan};");
    /* Kolom #0 (nama) memakai gambar: satu gambar per baris, dipasang lewat
     * ttk::treeview "item ... -image". Gambarnya dibaca dari berkas .desktop
     * aplikasi (lihat ikon.c); kalau tidak ketemu, dipakai ikon KabaTask-C
     * sendiri — pilihan yang selalu tersedia dan tidak menyesatkan.
     *
     * tag_ikon menyimpan indeks tag per jalur gambar: Tk butuh SATU photo
     * image per baris dengan ukuran yang sama, jadi tiap jalur dipetakan ke
     * tag yang dibuat sekali saja. */
    /* Ikon netral untuk proses tanpa .desktop. Dicari sekali; kalau tidak ada
     * (mis. dijalankan langsung dari folder sumber), baris tetap tanpa gambar
     * dan tidak ada yang menyesatkan. */
    {
        static const char *calon_umum[] = {
            "/usr/share/icons/hicolor/24x24/apps/kabatask-proses.png",
            "/usr/share/kabatask-c/proses-umum.png",
            "ikon/proses-umum-24.png",
            "../ikon/proses-umum-24.png",
            NULL};
        for (int k = 0; calon_umum[k]; k++)
            if (access(calon_umum[k], R_OK) == 0) {
                ikon_set_umum(calon_umum[k]);
                break;
            }
    }
    ps_tambah(&p, "set ::kabatask_ikon_peta [dict create];");
    ps_tambah(&p, "set ::kabatask_ikon_urut 0;");
    /* PENTING: jangan "set peta $::kabatask_ikon_peta". Di Tcl itu MENYALIN
     * dict; perubahan pada salinan tidak pernah kembali ke variabel global,
     * sehingga cache tidak pernah terisi dan setiap detak membuat 82 photo
     * image baru — RSS naik ~400 KB tiap detik tanpa henti. Selalu rujuk
     * variabel globalnya langsung. (Ketahuan dari /proc/<pid>/status:
     * RssAnon naik lurus sedangkan RssFile tetap.) */
    ps_tambah(&p, "proc kabatask_ikon {jalur} {"
                  "  if {$jalur eq \"\"} { return \"\" };"
                  "  if {[dict exists $::kabatask_ikon_peta $jalur]} {"
                  "    return [dict get $::kabatask_ikon_peta $jalur] };"
                  "  set tag \"ikon[incr ::kabatask_ikon_urut]\";"
                  "  if {[catch {image create photo $tag -file $jalur} galat]} {"
                  "    if {[info exists ::env(KABATASK_DEBUG)]} {"
                  "      puts stderr \"ikon gagal dimuat: $jalur ($galat)\" };"
                  "    dict set ::kabatask_ikon_peta $jalur \"\"; return \"\"; };"
                  "  dict set ::kabatask_ikon_peta $jalur $tag;"
                  "  return $tag;"
                  "} ;");
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t heading #0 -text {%s} -anchor w;", T_kol_nama[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t heading pid -text {};");
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t heading user -text {};");
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t heading status -text {%s} -anchor w;", T_kol_status[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t heading cpu -text {%s} -anchor e;", T_kol_cpu[n]);
    /* Keterangan di kepala kolom: PSS, bukan RSS. Selisihnya besar dan sering
     * disalahpahami, jadi lebih baik ditulis di tempat angkanya dibaca. */
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t heading mem "
                  "-text {%s} -anchor e; "
                  ".batang.isi.tumpuk.proses.bingkai.t heading mem -command "
                  "{kabatask_info_mem};", T_kol_mem[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t heading thread -text {%s} -anchor e;", T_kol_thread[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t column #0 -width 240 -stretch 1;");
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t column pid -width 0 -minwidth 0 -stretch 0;");
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t column user -width 0 -minwidth 0 -stretch 0;");
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t column status -width 100 -anchor w -stretch 0;");
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t column cpu -width 60 -anchor e -stretch 0;");
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t column mem -width 90 -anchor e -stretch 0;");
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t column thread -width 96 -anchor e -stretch 0;");
    ps_tambah(&p, "pack .batang.isi.tumpuk.proses.bingkai.sb -side right -fill y;");
    ps_tambah(&p, "pack .batang.isi.tumpuk.proses.bingkai.t -side left -fill both -expand 1;");

    /* ---------- HALAMAN 2: KINERJA (tata letak Windows 11) ----------
     *
     *   ┌──────────────┬──────────────────────────────────────────┐
     *   │ [CPU   33%]  │                       Intel(R) Core(TM)… │
     *   │ [Memori 78%] │ CPU                                      │
     *   │ [Disk    0%] │ ┌──────────────────────────────────────┐ │
     *   │ [Jaringan  ] │ │  grafik area 60 detik                │ │
     *   │              │ └──────────────────────────────────────┘ │
     *   │              │  Pemakaian  Kecepatan  Proses  Thread …  │
     *   └──────────────┴──────────────────────────────────────────┘
     */
    ps_tambah(&p, "ttk::frame .batang.isi.tumpuk.kinerja;");
    ps_tambah(&p, "grid .batang.isi.tumpuk.kinerja -in .batang.isi.tumpuk "
                  "-row 0 -column 0 -sticky nsew;");
    ps_tambah(&p, "grid rowconfigure .batang.isi.tumpuk.kinerja 1 -weight 1;");
    ps_tambah(&p, "grid columnconfigure .batang.isi.tumpuk.kinerja 0 -weight 1;");

    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.kinerja.j -text {%s} "
                  "-font {{DejaVu Sans} 11} -anchor w -cursor hand2;", T_kinerja[n]);
    ps_tambah(&p, "grid .batang.isi.tumpuk.kinerja.j -row 0 -column 0 -sticky w "
                  "-padx 16 -pady {12 8};");

    ps_tambah(&p, "ttk::frame .batang.isi.tumpuk.kinerja.badan;");
    ps_tambah(&p, "grid .batang.isi.tumpuk.kinerja.badan -row 1 -column 0 "
                  "-sticky nsew -padx {16 16} -pady {0 10};");
    ps_tambah(&p, "grid columnconfigure .batang.isi.tumpuk.kinerja.badan 1 -weight 1;");
    ps_tambah(&p, "grid rowconfigure .batang.isi.tumpuk.kinerja.badan 0 -weight 1;");

    /* --- kolom kiri: kartu-kartu mini --- */
    ps_tambah(&p, "ttk::frame .batang.isi.tumpuk.kinerja.badan.kiri;");
    ps_tambah(&p, "grid .batang.isi.tumpuk.kinerja.badan.kiri -row 0 -column 0 "
                  "-sticky nw -padx {0 12};");

    struct { const char *nama; const char *judul_id; const char *judul_en; } mini[] = {
        {"cpu", "CPU", "CPU"},
        {"mem", "Memori", "Memory"},
        {"disk", "Disk", "Disk"},
        {"net", "Jaringan", "Network"},
    };
    for (int k = 0; k < 4; k++) {
        const char *judul = n ? mini[k].judul_en : mini[k].judul_id;
        ps_tambah(&p, "ttk::frame .batang.isi.tumpuk.kinerja.badan.kiri.%s "
                      "-style Kartu.TFrame -width 180 -height 76 -cursor hand2;",
                  mini[k].nama);
        ps_tambah(&p, "pack .batang.isi.tumpuk.kinerja.badan.kiri.%s -fill x "
                      "-pady {0 8};", mini[k].nama);
        ps_tambah(&p, "pack propagate .batang.isi.tumpuk.kinerja.badan.kiri.%s 0;",
                  mini[k].nama);
        ps_tambah(&p, "canvas .batang.isi.tumpuk.kinerja.badan.kiri.%s.c "
                      "-width 44 -height 44 -background %s -highlightthickness 0;",
                  mini[k].nama, WARNA_PANEL);
        ps_tambah(&p, "place .batang.isi.tumpuk.kinerja.badan.kiri.%s.c -x 12 -y 16;",
                  mini[k].nama);
        ps_tambah(&p, "ttk::label .batang.isi.tumpuk.kinerja.badan.kiri.%s.j -text {%s} "
                      "-style KartuJudul.TLabel -anchor w;", mini[k].nama, judul);
        ps_tambah(&p, "place .batang.isi.tumpuk.kinerja.badan.kiri.%s.j -x 68 -y 14;",
                  mini[k].nama);
        ps_tambah(&p, "ttk::label .batang.isi.tumpuk.kinerja.badan.kiri.%s.a -text {—} "
                      "-style KartuMiniAngka.TLabel -anchor w;", mini[k].nama);
        ps_tambah(&p, "place .batang.isi.tumpuk.kinerja.badan.kiri.%s.a -x 68 -y 33;",
                  mini[k].nama);
        ps_tambah(&p, "ttk::label .batang.isi.tumpuk.kinerja.badan.kiri.%s.k -text {} "
                      "-style Keterangan.TLabel -anchor w;", mini[k].nama);
        ps_tambah(&p, "place .batang.isi.tumpuk.kinerja.badan.kiri.%s.k -x 68 -y 54;",
                  mini[k].nama);
        /* Seluruh kartu (frame, kanvas, dan ketiga label) membuka jenisnya
         * masing-masing — di Windows 11 pun begitu. Kursor berubah jadi tangan
         * dan latar kartu menyala saat kursor di atasnya, supaya kelihatan
         * bahwa kartu itu tombol. */
        const char *isi_kartu[] = {"", ".c", ".j", ".a", ".k"};
        for (int w = 0; w < 5; w++) {
            const char *dasar_kartu = ".batang.isi.tumpuk.kinerja.badan.kiri";
            char w_kartu[128];
            snprintf(w_kartu, sizeof w_kartu, "%s.%s%s", dasar_kartu, mini[k].nama,
                     isi_kartu[w]);
            ps_tambah(&p, "catch {bind %s <Button-1> {kabatask_kinerja %d}};",
                      w_kartu, k);
            ps_tambah(&p, "catch {bind %s <Enter> {kabatask_sorot %d 1}};",
                      w_kartu, k);
            ps_tambah(&p, "catch {bind %s <Leave> {kabatask_sorot %d 0}};",
                      w_kartu, k);
        }
        /* isi kartu mengikuti latar kartu agar tidak ada kotak gelap di dalam */
        ps_tambah(&p, "foreach w {%s.%s.c} {catch {$w configure -background %s}};",
                  ".batang.isi.tumpuk.kinerja.badan.kiri", mini[k].nama, WARNA_PANEL);
        ps_tambah(&p, "catch {.batang.isi.tumpuk.kinerja.badan.kiri.%s configure "
                      "-style %s};", mini[k].nama,
                  k == 0 ? "KartuPilih.TFrame" : "Kartu.TFrame");
    }

    /* kartu GPU: abu-abu, tetap bisa diklik dan menjelaskan keadaannya */
    ps_tambah(&p, "ttk::frame .batang.isi.tumpuk.kinerja.badan.kiri.gpu "
                  "-style Kartu.TFrame -width 180 -height 76 -cursor hand2;");
    ps_tambah(&p, "pack .batang.isi.tumpuk.kinerja.badan.kiri.gpu -fill x -pady {0 8};");
    ps_tambah(&p, "pack propagate .batang.isi.tumpuk.kinerja.badan.kiri.gpu 0;");
    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.kinerja.badan.kiri.gpu.j -text {%s} "
                  "-style KartuJudul.TLabel -anchor w -foreground %s;", T_gpu[n], WARNA_GPU);
    ps_tambah(&p, "place .batang.isi.tumpuk.kinerja.badan.kiri.gpu.j -x 18 -y 16;");
    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.kinerja.badan.kiri.gpu.a -text {—} "
                  "-style KartuMiniAngka.TLabel -anchor w;");
    ps_tambah(&p, "place .batang.isi.tumpuk.kinerja.badan.kiri.gpu.a -x 18 -y 38;");
    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.kinerja.badan.kiri.gpu.k -text {%s} "
                  "-style Keterangan.TLabel -anchor w;", T_tidak_tersedia[n]);
    ps_tambah(&p, "place .batang.isi.tumpuk.kinerja.badan.kiri.gpu.k -x 18 -y 60;");
    {
        const char *isi_kartu[] = {"", ".j", ".a", ".k"};
        for (int w = 0; w < 4; w++) {
            ps_tambah(&p, "catch {bind .batang.isi.tumpuk.kinerja.badan.kiri.gpu%s "
                          "<Button-1> {kabatask_kinerja 4}};", isi_kartu[w]);
            ps_tambah(&p, "catch {bind .batang.isi.tumpuk.kinerja.badan.kiri.gpu%s "
                          "<Enter> {kabatask_sorot 4 1}};", isi_kartu[w]);
            ps_tambah(&p, "catch {bind .batang.isi.tumpuk.kinerja.badan.kiri.gpu%s "
                          "<Leave> {kabatask_sorot 4 0}};", isi_kartu[w]);
        }
    }

    /* --- kolom kanan --- */
    ps_tambah(&p, "ttk::frame .batang.isi.tumpuk.kinerja.badan.kanan;");
    ps_tambah(&p, "grid .batang.isi.tumpuk.kinerja.badan.kanan -row 0 -column 1 "
                  "-sticky nsew;");
    ps_tambah(&p, "grid columnconfigure .batang.isi.tumpuk.kinerja.badan.kanan 0 "
                  "-weight 1;");
    ps_tambah(&p, "grid rowconfigure .batang.isi.tumpuk.kinerja.badan.kanan 2 "
                  "-weight 1;");

    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.kinerja.badan.kanan.model -text {} "
                  "-font {{DejaVu Sans} 11} -anchor e;");
    ps_tambah(&p, "grid .batang.isi.tumpuk.kinerja.badan.kanan.model -row 0 -column 0 "
                  "-sticky e;");
    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.kinerja.badan.kanan.gjudul -text {%s} "
                  "-font {{DejaVu Sans} 15} -anchor w;", T_kartu_cpu[n]);
    ps_tambah(&p, "grid .batang.isi.tumpuk.kinerja.badan.kanan.gjudul -row 1 -column 0 "
                  "-sticky w -pady {2 6};");

    ps_tambah(&p, "ttk::frame .batang.isi.tumpuk.kinerja.badan.kanan.kotak "
                  "-style Kartu.TFrame;");
    ps_tambah(&p, "grid .batang.isi.tumpuk.kinerja.badan.kanan.kotak -row 2 -column 0 "
                  "-sticky nsew;");
    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.kinerja.badan.kanan.kotak.kiri "
                  "-text {%s} -style KartuJudul.TLabel -anchor w;", T_persen[n]);
    ps_tambah(&p, "place .batang.isi.tumpuk.kinerja.badan.kanan.kotak.kiri -x 10 -y 8;");
    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.kinerja.badan.kanan.kotak.puncak "
                  "-text {100%%} -style KartuJudul.TLabel -anchor e;");
    ps_tambah(&p, "place .batang.isi.tumpuk.kinerja.badan.kanan.kotak.puncak "
                  "-relx 1.0 -x -10 -y 8 -anchor ne;");
    ps_tambah(&p, "canvas .batang.isi.tumpuk.kinerja.badan.kanan.kotak.grafik "
                  "-background %s -highlightthickness 0;", WARNA_PANEL);
    ps_tambah(&p, "place .batang.isi.tumpuk.kinerja.badan.kanan.kotak.grafik "
                  "-x 8 -y 26 -relwidth 1.0 -width -16 -relheight 1.0 -height -34;");

    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.kinerja.badan.kanan.catatan "
                  "-text {%s} -style Dim.TLabel -anchor w;", T_60detik[n]);
    ps_tambah(&p, "grid .batang.isi.tumpuk.kinerja.badan.kanan.catatan "
                  "-row 3 -column 0 -sticky w -pady {4 6};");

    /* --- baris statistik: 8 pasang label/nilai dalam 2 baris --- */
    ps_tambah(&p, "ttk::frame .batang.isi.tumpuk.kinerja.badan.kanan.stat;");
    ps_tambah(&p, "grid .batang.isi.tumpuk.kinerja.badan.kanan.stat "
                  "-row 4 -column 0 -sticky w;");
    static const char *baris_stat[] = {"pemakaian", "kecepatan", "proses", "thread",
                                       "inti", "logis", "uptime", "cache"};
    const char *teks_stat[] = {T_pemakaian[n], T_kecepatan[n], T_proses_lbl[n],
                               T_thread_lbl[n], T_inti_lbl[n], T_logis_lbl[n],
                               T_uptime_lbl[n], T_cache_lbl[n]};
    for (unsigned k = 0; k < sizeof baris_stat / sizeof baris_stat[0]; k++) {
        unsigned baris = k / 4, kolom = k % 4;
        const char *dasar = ".batang.isi.tumpuk.kinerja.badan.kanan.stat";
        ps_tambah(&p, "ttk::frame %s.%s;", dasar, baris_stat[k]);
        ps_tambah(&p, "grid %s.%s -row %u -column %u -sticky w -padx {0 26} -pady {0 4};",
                  dasar, baris_stat[k], baris, kolom);
        ps_tambah(&p, "ttk::label %s.%s.l -text {%s} -style Dim.TLabel -anchor w;",
                  dasar, baris_stat[k], teks_stat[k]);
        ps_tambah(&p, "pack %s.%s.l -anchor w;", dasar, baris_stat[k]);
        ps_tambah(&p, "ttk::label %s.%s.v -text {—} -anchor w;", dasar, baris_stat[k]);
        ps_tambah(&p, "pack %s.%s.v -anchor w;", dasar, baris_stat[k]);
    }

    /* ---------- HALAMAN 3: TENTANG ---------- */
    ps_tambah(&p, "ttk::frame .batang.isi.tumpuk.tentang;");
    ps_tambah(&p, "grid .batang.isi.tumpuk.tentang -in .batang.isi.tumpuk -row 0 -column 0 -sticky nsew;");
    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.tentang.nama -text {KabaTask-C} -font {{DejaVu Sans} 26} "
                  "-anchor w;");
    ps_tambah(&p, "pack .batang.isi.tumpuk.tentang.nama -anchor w -padx 20 -pady {20 0};");
    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.tentang.versi -text {} -style Dim.TLabel -anchor w;");
    ps_tambah(&p, "pack .batang.isi.tumpuk.tentang.versi -anchor w -padx 20 -pady {2 12};");
    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.tentang.kredit -text {%s} -anchor w;", T_kredit[n]);
    ps_tambah(&p, "pack .batang.isi.tumpuk.tentang.kredit -anchor w -padx 20;");
    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.tentang.ai -text {%s} -anchor w;", T_ai[n]);
    ps_tambah(&p, "pack .batang.isi.tumpuk.tentang.ai -anchor w -padx 20 -pady {2 0};");
    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.tentang.lisensi -text {%s} -style Dim.TLabel -anchor w;",
              T_lisensi[n]);
    ps_tambah(&p, "pack .batang.isi.tumpuk.tentang.lisensi -anchor w -padx 20 -pady {2 14};");
    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.tentang.donasi -text {%s} -style Dim.TLabel -anchor w;",
              T_donasi[n]);
    ps_tambah(&p, "pack .batang.isi.tumpuk.tentang.donasi -anchor w -padx 20 -pady {0 4};");
    ps_tambah(&p, "ttk::frame .batang.isi.tumpuk.tentang.tautan -style TFrame;");
    ps_tambah(&p, "pack .batang.isi.tumpuk.tentang.tautan -anchor w -padx 20;");
    /* tautan dibuat sebagai label yang bisa diklik, tanpa dependensi tambahan */
    static const char *tautan_nama[] = {"saweria", "kofi"};
    static const char *tautan_url[] = {"https://saweria.co/kabako",
                                       "https://ko-fi.com/katonbagaskoro"};
    static const char *tautan_teks[] = {"Saweria", "Ko-fi"};
    for (int k = 0; k < 2; k++) {
        ps_tambah(&p, "ttk::label .batang.isi.tumpuk.tentang.tautan.%s -text {%s} -font {{DejaVu Sans} 10} "
                      "-foreground %s -style TLabel -cursor hand2;",
                  tautan_nama[k], tautan_teks[k], WARNA_AKSEN);
        ps_tambah(&p, "pack .batang.isi.tumpuk.tentang.tautan.%s -side left -padx {0 18};", tautan_nama[k]);
        ps_tambah(&p, "bind .batang.isi.tumpuk.tentang.tautan.%s <Button-1> {kabatask_buka %s};",
                  tautan_nama[k], tautan_url[k]);
    }
    ps_tambah(&p, "ttk::label .batang.isi.tumpuk.tentang.tautan.info -text {} -style Dim.TLabel;");
    ps_tambah(&p, "pack .batang.isi.tumpuk.tentang.tautan.info -side left;");

    /* ---------- variabel & keadaaan awal ---------- */
    ps_tambah(&p, "set ::tampil_sistem 1; set ::bhs 0; set ::cari {};");


    if (getenv("KABATASK_CETAK_SKRIP") && p.isi) {
        FILE *f = fopen("/tmp/skrip-ui.tcl", "w");
        if (f) { fputs(p.isi, f); fclose(f); }
    }
    tk_wajib(i, p.isi);
    free(p.isi);

    (void)i;
}

/* --- halaman ----------------------------------------------------------- */

static void tampilkan_halaman(struct pk_ui *ui, int halaman, int gambar_ulang)
{
    ui->halaman = halaman;
    struct penyusun p;
    ps_awal(&p);

    /* Hanya halaman aktif yang terkelola grid-nya. Halaman lain di-"grid remove"
     * (bukan place forget — dulu itu ikut menghapus penempatan induknya).
     * Dibungkus catch: satu galat Tcl membatalkan sisa skrip. */
    static const char *nama_halaman[] = {"proses", "kinerja", "tentang"};
    for (int k = 0; k < 3; k++) {
        if (k == halaman)
            ps_tambah(&p, "grid .batang.isi.tumpuk.%s -in .batang.isi.tumpuk "
                          "-row 0 -column 0 -sticky nsew;", nama_halaman[k]);
        else
            ps_tambah(&p, "catch {grid remove .batang.isi.tumpuk.%s};", nama_halaman[k]);
    }
    ps_tambah(&p, "raise .batang.isi.tumpuk.%s;", nama_halaman[halaman]);

    /* sorot butir sidebar yang aktif */
    static const char *butir[] = {"proses", "kinerja", "tentang"};
    for (int k = 0; k < 3; k++)
        ps_tambah(&p, ".batang.sisi.dalam.%s.t configure -style %s;", butir[k],
                  k == halaman ? "SisiAktif.TLabel" : "Sisi.TLabel");

    ps_jalan(ui->interp, &p);
    /* beri Tk kesempatan menghitung geometri sebelum grafik digambar */
    tk_jalan(ui->interp, "update idletasks;", NULL, 0);
    if (gambar_ulang && !ui->jeda) {
        pk_detak(&ui->app);
        gambar(ui);
    }
}

static int cmd_halaman(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    struct pk_ui *ui = cd;
    (void)i;
    if (argc < 2)
        return TCL_ERROR;
    int halaman = atoi(argv[1]);
    if (halaman < 0 || halaman > 2)
        return TCL_ERROR;
    tampilkan_halaman(ui, halaman, 1);
    return TCL_OK;
}

/* --- menggambar isi ---------------------------------------------------- */

static void gambar_kartu(struct pk_ui *ui)
{
    struct pk_app *a = &ui->app;
    struct penyusun p;
    ps_awal(&p);

    double mem_pakai = (double)(a->sys.mem_total_kb - a->sys.mem_avail_kb);
    double mem_pct = a->sys.mem_total_kb > 0 ? mem_pakai / a->sys.mem_total_kb * 100.0 : 0.0;
    double mem_gb = mem_pakai / 1048576.0;

    ps_tambah(&p, ".batang.isi.tumpuk.proses.kartu.cpu.a configure -text {%.0f%%};", a->cpu_sistem);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.kartu.mem.a configure -text {%.1f GB (%.0f%%)};",
              mem_gb, mem_pct);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.kartu.disk.a configure -text {%.2f MB/%s};",
              a->disk_mb_s, T_satuan[a->bahasa]);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.kartu.net.a configure -text {%.1f kB/%s};",
              a->net_kb_s, T_satuan[a->bahasa]);

    /* bilah status */
    ps_tambah(&p, ".status.kiri configure -text [format {%s} %d %d %.0f %.0f];",
              T_ringkas[a->bahasa], a->nprocs, a->ngrup, a->cpu_sistem, mem_pct);
    /* Bilah status kanan diisi di gambar_tabel(), SESUDAH jumlah hasil
     * pencarian diketahui. (Dulu diisi di sini — sebelum tabel digambar —
     * sehingga pesan "N cocok" memakai nilai detak sebelumnya dan tidak pernah
     * terlihat saat pencarian baru diketik.) */

    ps_jalan(ui->interp, &p);
}

/* Grafik area pada canvas, gaya Windows 11: garis atas + isi bergradasi tipis.
 * Skala 0..100 (%). Tanpa -smooth: smoothing bezier membuat grafik berdetak
 * 1 detik terlihat seperti gelombang kusut. */
static int ukuran_kanvas(struct pk_ui *ui, const char *kanvas, int *w, int *h)
{
    char perintah[300], hasil[64];
    *w = 300;
    *h = 160;
    snprintf(perintah, sizeof perintah, "winfo width %s", kanvas);
    if (tk_jalan(ui->interp, perintah, hasil, sizeof hasil) == 0) {
        int n = atoi(hasil);
        if (n > 20)
            *w = n;
    }
    snprintf(perintah, sizeof perintah, "winfo height %s", kanvas);
    if (tk_jalan(ui->interp, perintah, hasil, sizeof hasil) == 0) {
        int n = atoi(hasil);
        if (n > 20)
            *h = n;
    }
    return (*w > 20 && *h > 20) ? 0 : -1;
}

/* Grafik area 60 detik dengan koordinat piksel yang dihitung di C.
 *
 * Dulu koordinat dikirim sebagai ekspresi Tcl ("[expr {$w*0.13}]"); bentuk itu
 * membuat Tk salah menafsirkan sebagian titik sehingga grafik tampil sebagai
 * segitiga raksasa. Sekarang lebar/tinggi kanvas dibaca dulu, semua koordinat
 * dikirim sebagai angka — tidak ada lagi yang bisa salah tafsir. */
static void gambar_grafik(struct pk_ui *ui, const char *kanvas,
                          const double *nilai, int jumlah,
                          const char *aksen, const char *isi)
{
    int w, h;
    ukuran_kanvas(ui, kanvas, &w, &h);

    struct penyusun p;
    ps_awal(&p);
    ps_tambah(&p, "catch {%s delete all};", kanvas);

    for (int k = 1; k < 4; k++) {
        int y = h * k / 4;
        ps_tambah(&p, "%s create line 0 %d %d %d -fill %s -width 1;",
                  kanvas, y, w, y, WARNA_GARIS);
    }

    /* Skala grafik: nilai sudah dinormalkan pemanggil ke 0..100. Kalau
     * pemanggil mengirim nilai mentah (MB/dtk), skala minimum ini menjaga
     * grafiknya tidak menempel di garis dasar. */
    double skala = 100.0;
    {
        double terbesar = 0.0;
        for (int k = 0; k < jumlah; k++)
            if (nilai[k] > terbesar)
                terbesar = nilai[k];
        if (terbesar > 0.0 && terbesar < 1.0)
            skala = terbesar;
    }

    if (jumlah >= 2) {
        int geser = 60 - jumlah;
        if (geser < 0)
            geser = 0;
        ps_tambah(&p, "set T {};");
        /* Selama riwayat belum penuh, sisakan bagian kiri sebagai garis datar
         * setinggi sampel tertua. Tanpa ini poligon menyambung ke pojok kiri
         * bawah dan tergambar sebagai segitiga raksasa. */
        double v0 = nilai[0] * 100.0 / skala;
        if (v0 < 0.0) v0 = 0.0;
        if (v0 > 100.0) v0 = 100.0;
        ps_tambah(&p, "lappend T 0 %d;", h - (int)(v0 * (double)h / 100.0));
        for (int k = 0; k < jumlah; k++) {
            int x = (geser + k) * w / 59;
            double v = nilai[k] * 100.0 / skala;
            if (v < 0.0) v = 0.0;
            if (v > 100.0) v = 100.0;
            int y = h - (int)(v * (double)h / 100.0);
            ps_tambah(&p, "lappend T %d %d;", x, y);
        }
        ps_tambah(&p, "%s create polygon [concat $T [list %d %d 0 %d]] "
                      "-fill %s -outline {};", kanvas, w, h, h, isi);
        ps_tambah(&p, "%s create line $T -fill %s -width 2;", kanvas, aksen);
    }
    ps_jalan(ui->interp, &p);
}

/* Percikan (sparkline) pada kartu mini, koordinat juga dihitung di C. */
static void gambar_percikan(struct pk_ui *ui, const char *kanvas,
                            const double *nilai, int jumlah, double maks,
                            const char *aksen, const char *isi)
{
    int w, h;
    ukuran_kanvas(ui, kanvas, &w, &h);
    if (maks <= 0.0)
        maks = 1.0;

    struct penyusun p;
    ps_awal(&p);
    ps_tambah(&p, "catch {%s delete all};", kanvas);

    if (jumlah >= 2) {
        int geser = 60 - jumlah;
        if (geser < 0)
            geser = 0;
        ps_tambah(&p, "set T {};");
        {
            double v0 = nilai[0] / maks * 100.0;
            if (v0 < 0.0) v0 = 0.0;
            if (v0 > 100.0) v0 = 100.0;
            ps_tambah(&p, "lappend T 0 %d;", h - (int)(v0 * (double)h / 100.0));
        }
        for (int k = 0; k < jumlah; k++) {
            int x = (geser + k) * w / 59;
            double v = nilai[k] / maks * 100.0;
            if (v < 0.0) v = 0.0;
            if (v > 100.0) v = 100.0;
            int y = h - (int)(v * (double)h / 100.0);
            ps_tambah(&p, "lappend T %d %d;", x, y);
        }
        ps_tambah(&p, "%s create polygon [concat $T [list %d %d 0 %d]] "
                      "-fill %s -outline {};", kanvas, w, h, h, isi);
        ps_tambah(&p, "%s create line $T -fill %s -width 1;", kanvas, aksen);
    } else {
        ps_tambah(&p, "%s create line 0 %d %d %d -fill %s -width 1;",
                  kanvas, h * 3 / 4, w, h * 3 / 4, WARNA_GARIS);
    }

    ps_jalan(ui->interp, &p);
}

/* Skala "manusiawi" untuk grafik Disk/Jaringan (MB/dtk, kB/dtk).
 * `bahasa` menentukan satuannya: "dtk" (Indonesia) atau "s" (Inggris). */
static void skala_teks(double nilai, int jenis, int bahasa, char *keluar, size_t n)
{
    if (jenis == 2)
        snprintf(keluar, n, "%.2f MB/%s", nilai, T_satuan[bahasa]);
    else
        snprintf(keluar, n, "%.1f kB/%s", nilai, T_satuan[bahasa]);
}

/* Riwayat 60 slot untuk jenis yang sedang dilihat. */
static double *riwayat_jenis(struct pk_ui *ui, int jenis)
{
    switch (jenis) {
    case 1: return ui->riwayat_mem;
    case 2: return ui->riwayat_disk;
    case 3: return ui->riwayat_net;
    default: return ui->riwayat_cpu;
    }
}

/* Semua grafik dikosongkan dulu. Dulu perintahnya "delete semua": Tk menafsirkan
 * "semua" sebagai tag, jadi perintah itu GAGAL dan tidak ada satu pun isi kanvas
 * yang terhapus. Akibatnya gambar lama menumpuk dengan yang baru — itulah garis
 * "gergaji" bertumpuk yang terlihat di layar. "delete all" menghapus semuanya. */
static void kosongkan_kanvas(struct pk_ui *ui, const char *kanvas)
{
    struct penyusun p;
    ps_awal(&p);
    ps_tambah(&p, "catch {%s delete all};", kanvas);
    ps_jalan(ui->interp, &p);
}

static void gambar_kinerja(struct pk_ui *ui)
{
    struct pk_app *a = &ui->app;
    int n = a->bahasa;
    int jenis = ui->kinerja_jenis;

    double mem_pct = a->sys.mem_total_kb > 0
                         ? (double)(a->sys.mem_total_kb - a->sys.mem_avail_kb) /
                               (double)a->sys.mem_total_kb * 100.0
                         : 0.0;
    double mem_kb = (double)(a->sys.mem_total_kb - a->sys.mem_avail_kb);
    /* cache kernel = Tersedia - Menganggur (perkiraan yang dipakai Task Manager) */
    double cadangan_kb = (double)a->sys.mem_avail_kb;
    if (a->sys.mem_total_kb > 0 && mem_kb > (double)a->sys.mem_total_kb)
        mem_kb = (double)a->sys.mem_total_kb;

    /* ---------------- riwayat 60 detik ---------------- */
    if (ui->nriwayat < 60) {
        ui->riwayat_cpu[ui->nriwayat] = a->cpu_sistem;
        ui->riwayat_mem[ui->nriwayat] = mem_pct;
        ui->riwayat_disk[ui->nriwayat] = a->disk_mb_s;
        ui->riwayat_net[ui->nriwayat] = a->net_kb_s;
        ui->riwayat_gpu[ui->nriwayat] = 0.0;
        ui->nriwayat++;
    } else {
        memmove(ui->riwayat_cpu, ui->riwayat_cpu + 1, sizeof(double) * 59);
        memmove(ui->riwayat_mem, ui->riwayat_mem + 1, sizeof(double) * 59);
        memmove(ui->riwayat_disk, ui->riwayat_disk + 1, sizeof(double) * 59);
        memmove(ui->riwayat_net, ui->riwayat_net + 1, sizeof(double) * 59);
        memmove(ui->riwayat_gpu, ui->riwayat_gpu + 1, sizeof(double) * 59);
        ui->riwayat_cpu[59] = a->cpu_sistem;
        ui->riwayat_mem[59] = mem_pct;
        ui->riwayat_disk[59] = a->disk_mb_s;
        ui->riwayat_net[59] = a->net_kb_s;
        ui->riwayat_gpu[59] = 0.0;
    }

    ui->mhz_sekarang = pk_cpu_mhz_sekarang();
    /* Suhu CPU dibaca tiap detak. Biayanya beberapa fopen di /sys, sama
     * seperti pembacaan GPU; tanpa ini suhu hanya terbaca sekali saat mulai
     * dan tidak akan pernah berubah di layar. */
    pk_baca_suhu_cpu(&ui->suhu_cpu);
    pk_read_gpuinfo(&ui->gpuinfo);
    /* Beberapa kernel tidak membuka gt_busy tetapi selalu membuka frekuensi.
     * Supaya halaman GPU tidak kosong, pemakaian diperkirakan dari frekuensi
     * dan antarmuka menyebutkan bahwa itu perkiraan. */
    if (ui->gpuinfo.ada) {
        pk_gpu_perkiraan(&ui->gpuinfo);
        /* Hanya berpengaruh kalau suhu kartu sendiri tidak terbaca. */
        pk_gpu_suhu_pinjam(&ui->gpuinfo);
        /* Dan kalau kartu tidak punya kipas sendiri (semua iGPU). */
        pk_gpu_kipas_pinjam(&ui->gpuinfo);
    }
    if (ui->nriwayat > 0 && ui->gpuinfo.pemakaian_pct >= 0)
        ui->riwayat_gpu[ui->nriwayat - 1] = (double)ui->gpuinfo.pemakaian_pct;

    const char *dasar = ".batang.isi.tumpuk.kinerja.badan";
    const char *aksen = WARNA_CPU, *isi = WARNA_ISI;
    char kanvas[256];

    /* ---------------- empat kartu mini ---------------- */
    struct {
        const char *nama;
        double nilai;
        double maks;
        const char *warna;
    } kartu[4] = {
        {"cpu", a->cpu_sistem, 100.0, WARNA_CPU},
        {"mem", mem_pct, 100.0, WARNA_MEM},
        {"disk", a->disk_mb_s, 1.0, WARNA_DISK},
        {"net", a->net_kb_s, 1.0, WARNA_NET},
    };
    for (int k = 2; k < 4; k++) {
        const double *r = riwayat_jenis(ui, k);
        for (int j = 0; j < ui->nriwayat; j++)
            if (r[j] > kartu[k].maks)
                kartu[k].maks = r[j];
    }

    struct penyusun p;
    ps_awal(&p);

    for (int k = 0; k < 4; k++) {
        snprintf(kanvas, sizeof kanvas, "%s.kiri.%s.c", dasar, kartu[k].nama);
        /* kanvas mengikuti latar kartu: biru-gelap saat kartu terpilih,
         * panel biasa saat tidak — supaya tidak ada kotak gelap di dalam kartu */
        ps_tambah(&p, "catch {%s configure -background %s};", kanvas,
                  k == jenis ? "#2a3a45" : WARNA_PANEL);
        kosongkan_kanvas(ui, kanvas);
        gambar_percikan(ui, kanvas, riwayat_jenis(ui, k), ui->nriwayat,
                        kartu[k].maks, kartu[k].warna, WARNA_ISI);
        ps_tambah(&p, "%s.kiri.%s.j configure -foreground {%s};", dasar,
                  kartu[k].nama, kartu[k].warna);
    }
    ps_tambah(&p, "%s.kiri.cpu.a configure -text {%.0f%%};", dasar, a->cpu_sistem);
    ps_tambah(&p, "%s.kiri.mem.a configure -text {%.0f%%};", dasar, mem_pct);
    ps_tambah(&p, "%s.kiri.disk.a configure -text {%.2f MB/%s};", dasar,
              a->disk_mb_s, T_satuan[n]);
    ps_tambah(&p, "%s.kiri.net.a configure -text {%.1f kB/%s};", dasar,
              a->net_kb_s, T_satuan[n]);
    {
        /* kartu GPU: tampilkan pemakaian kalau driver membukanya */
        if (!ui->gpuinfo.ada) {
            ps_tambah(&p, "%s.kiri.gpu.a configure -text {—};", dasar);
            ps_tambah(&p, "%s.kiri.gpu.k configure -text {%s};", dasar,
                      T_tidak_tersedia[n]);
        } else if (ui->gpuinfo.pemakaian_pct >= 0) {
            ps_tambah(&p, "%s.kiri.gpu.a configure -text {%d%%};", dasar,
                      ui->gpuinfo.pemakaian_pct);
            ps_tambah(&p, "%s.kiri.gpu.k configure -text {%s};", dasar,
                      ui->gpuinfo.nama);
        } else {
            ps_tambah(&p, "%s.kiri.gpu.a configure -text {%s};", dasar,
                      ui->gpuinfo.vendor);
            ps_tambah(&p, "%s.kiri.gpu.k configure -text {%s};", dasar,
                      n ? "usage not readable" : "pemakaian tak terbaca");
        }
        snprintf(kanvas, sizeof kanvas, "%s.kiri.gpu.c", dasar);
        if (ui->gpuinfo.ada)
            ps_tambah(&p, "catch {%s configure -background %s};", kanvas,
                      jenis == 4 ? "#2a3a45" : WARNA_PANEL);
        kosongkan_kanvas(ui, kanvas);
        if (ui->gpuinfo.pemakaian_pct >= 0)
            gambar_percikan(ui, kanvas, ui->riwayat_gpu, ui->nriwayat, 100.0,
                            WARNA_GPU, "#4a2a22");
    }
    ps_tambah(&p, "%s.kiri.cpu.k configure -text {%d MHz};", dasar,
              ui->mhz_sekarang);
    ps_tambah(&p, "%s.kiri.mem.k configure -text {%.1f/%.1f GB};", dasar,
              mem_kb / 1048576.0, a->sys.mem_total_kb / 1048576.0);
    ps_tambah(&p, "%s.kiri.disk.k configure -text {%s};", dasar,
              "read+write");
    ps_tambah(&p, "%s.kiri.net.k configure -text {%s};", dasar,
              n ? "receive+send" : "terima+kirim");

    /* ---------------- panel kanan sesuai jenis ---------------- */
    static const char *nama_jenis[2][5] = {
        {"CPU", "Memori", "Disk", "Jaringan", "GPU"},
        {"CPU", "Memory", "Disk", "Network", "GPU"}};
    const char *warna_jenis[5] = {WARNA_CPU, WARNA_MEM, WARNA_DISK, WARNA_NET,
                                  WARNA_GPU};
    if (jenis < 0 || jenis > 4)
        jenis = 0;
    aksen = warna_jenis[jenis];
    if (jenis == 1)
        isi = "#3b3570";
    else if (jenis == 2)
        isi = "#1c4a38";
    else if (jenis == 3)
        isi = "#4a3c17";
    else if (jenis == 4)
        isi = "#4a2a22";

    /* Judul panel mengikuti kartu yang dipilih. Dulu judulnya tetap nama
     * halaman (selalu "Kinerja"), sehingga saat pindah ke Memori pengguna
     * melihat tulisan "Kinerja" dan mengira masih di halaman CPU. */
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.j configure -text {%s};",
              nama_jenis[n][jenis]);
    ps_tambah(&p, "%s.kanan.gjudul configure -text {%s} -foreground {%s};", dasar,
              nama_jenis[n][jenis], aksen);
    ps_tambah(&p, "%s.kanan.kotak.kiri configure -text {%s};", dasar, T_persen[n]);

    /* skala kotak grafik */
    if (jenis <= 1) {
        ps_tambah(&p, "%s.kanan.kotak.puncak configure -text {100%%};", dasar);
    } else {
        double puncak = 1.0;
        const double *r = riwayat_jenis(ui, jenis);
        for (int j = 0; j < ui->nriwayat; j++)
            if (r[j] > puncak)
                puncak = r[j];
        char teks[40];
        skala_teks(puncak, jenis, n, teks, sizeof teks);
        ps_tambah(&p, "%s.kanan.kotak.puncak configure -text {%s};", dasar, teks);
    }

    snprintf(kanvas, sizeof kanvas, "%s.kanan.kotak.grafik", dasar);
    kosongkan_kanvas(ui, kanvas);
    if (jenis <= 1) {
        double nilai_grafik[60];
        int salin = ui->nriwayat > 60 ? 60 : ui->nriwayat;
        for (int k = 0; k < salin; k++)
            nilai_grafik[k] = riwayat_jenis(ui, jenis)[k];
        gambar_grafik(ui, kanvas, nilai_grafik, salin, aksen, isi);
    } else {
        /* Disk/Jaringan: normalkan ke puncak supaya bentuknya terlihat */
        double puncak = 1.0;
        const double *r = riwayat_jenis(ui, jenis);
        for (int j = 0; j < ui->nriwayat; j++)
            if (r[j] > puncak)
                puncak = r[j];
        /* Grafik laju dinormalkan ke puncak 60 detik, jadi bentuknya selalu
         * terbaca. Angka sebenarnya ada di kotak kanan atas (puncak) dan di
         * baris statistik di bawah. */
        double nilai_grafik[60];
        int salin = ui->nriwayat > 60 ? 60 : ui->nriwayat;
        for (int k = 0; k < salin; k++)
            nilai_grafik[k] = r[k] / puncak * 100.0;
        if (puncak <= 1.0) {
            /* belum ada lalu lintas: garis datar di dasar, bukan blok penuh */
            for (int k = 0; k < salin; k++)
                nilai_grafik[k] = 0.0;
        }
        gambar_grafik(ui, kanvas, nilai_grafik, salin, aksen, isi);
    }

    /* ------------- judul + keterangan atas ------------- */
    /* Keterangan di kanan atas mengikuti jenis yang sedang dibuka. Dulu selalu
     * nama CPU, sehingga saat pindah ke Memori/Disk/Jaringan/GPU tulisan itu
     * ikut terbawa dan terkesan halamannya tidak berganti. */
    {
        char ket[200];
        switch (jenis) {
        case 0:
            snprintf(ket, sizeof ket, "%s",
                     ui->cpuinfo.model[0] ? ui->cpuinfo.model : "CPU");
            break;
        case 1:
            snprintf(ket, sizeof ket, n ? "%.90s · %.1f GB total"
                                        : "%.90s · %.1f GB total",
                     n ? "Physical memory" : "Memori fisik",
                     a->sys.mem_total_kb / 1048576.0);
            break;
        case 2:
            snprintf(ket, sizeof ket, "%s", n ? "Disk (all devices)" : "Disk (semua perangkat)");
            break;
        case 3:
            snprintf(ket, sizeof ket, "%s", n ? "Network adapters" : "Adapter jaringan");
            break;
        default:
            snprintf(ket, sizeof ket, "%.90s",
                     ui->gpuinfo.ada ? ui->gpuinfo.nama
                                     : (n ? "not available" : "tidak tersedia"));
            break;
        }
        char ket_aman[260];
        tk_aman(ket, ket_aman, sizeof ket_aman);
        ps_tambah(&p, "%s.kanan.model configure -text {%.90s};", dasar, ket_aman);
    }

    /* ------------- delapan baris statistik ------------- */
    const char *dasar_stat = ".batang.isi.tumpuk.kinerja.badan.kanan.stat";
    if (jenis == 0) {
        ps_tambah(&p, "%s.pemakaian.l configure -text {%s};", dasar_stat,
                  T_pemakaian[n]);
        ps_tambah(&p, "%s.kecepatan.l configure -text {%s};", dasar_stat,
                  T_kecepatan[n]);
        ps_tambah(&p, "%s.proses.l configure -text {%s};", dasar_stat,
                  T_proses_lbl[n]);
        ps_tambah(&p, "%s.thread.l configure -text {%s};", dasar_stat,
                  T_thread_lbl[n]);
        ps_tambah(&p, "%s.inti.l configure -text {%s};", dasar_stat, T_inti_lbl[n]);
        ps_tambah(&p, "%s.logis.l configure -text {%s};", dasar_stat,
                  T_logis_lbl[n]);
        ps_tambah(&p, "%s.uptime.l configure -text {%s};", dasar_stat,
                  T_uptime_lbl[n]);
        ps_tambah(&p, "%s.cache.l configure -text {%s};", dasar_stat,
                  T_cache_lbl[n]);

        ps_tambah(&p, "%s.pemakaian.v configure -text {%.0f%%};", dasar_stat,
                  a->cpu_sistem);
        ps_tambah(&p, "%s.kecepatan.v configure -text {%d MHz};", dasar_stat,
                  ui->mhz_sekarang);
        ps_tambah(&p, "%s.proses.v configure -text {%d};", dasar_stat, a->nprocs);
        {
            unsigned long long t = 0;
            for (int k = 0; k < a->nprocs; k++)
                t += (unsigned long long)a->procs[k].threads;
            ps_tambah(&p, "%s.thread.v configure -text {%llu};", dasar_stat, t);
        }
        ps_tambah(&p, "%s.inti.v configure -text {%d};", dasar_stat,
                  ui->cpuinfo.inti);
        ps_tambah(&p, "%s.logis.v configure -text {%d};", dasar_stat,
                  ui->cpuinfo.logis);
        {
            double naik = pk_uptime_sec();
            int jam = (int)(naik / 3600), menit = (int)((naik - jam * 3600) / 60);
            ps_tambah(&p, "%s.uptime.v configure -text {%d:%02d:%02d};", dasar_stat,
                      jam, menit, (int)naik % 60);
        }
        ps_tambah(&p, "%s.cache.v configure -text {L1 %d KB, L2 %.1f MB, L3 %.1f MB};",
                  dasar_stat, ui->cpuinfo.l1_kb, ui->cpuinfo.l2_kb / 1024.0,
                  ui->cpuinfo.l3_kb / 1024.0);

        /* --- suhu & kipas CPU (m42) ---
         * Dua baris memakai slot yang sama dengan halaman lain; labelnya
         * diganti supaya tidak tertinggal tulisan halaman sebelumnya.
         * Kalau sensor tidak ada, yang ditulis "tidak ada sensor" — bukan
         * angka karangan dan bukan tanda hubung tanpa penjelasan. */
        ps_tambah(&p, "%s.uptime.l configure -text {%s};", dasar_stat, T_suhu_cpu[n]);
        ps_tambah(&p, "%s.cache.l configure -text {%s};", dasar_stat, T_kipas_cpu[n]);
        if (ui->suhu_cpu.cpu_c >= 0)
            ps_tambah(&p, "%s.uptime.v configure -text {%d °C (%s)};", dasar_stat,
                      ui->suhu_cpu.cpu_c, ui->suhu_cpu.sensor);
        else
            ps_tambah(&p, "%s.uptime.v configure -text {%s};", dasar_stat,
                      T_tak_ada_sensor[n]);
        if (ui->suhu_cpu.kipas_rpm > 0 && ui->suhu_cpu.sensor_kipas[0])
            ps_tambah(&p, "%s.cache.v configure -text {%d RPM (%s)};", dasar_stat,
                      ui->suhu_cpu.kipas_rpm, ui->suhu_cpu.sensor_kipas);
        else if (ui->suhu_cpu.kipas_rpm > 0)
            ps_tambah(&p, "%s.cache.v configure -text {%d RPM};", dasar_stat,
                      ui->suhu_cpu.kipas_rpm);
        /* PWM = nilai mentah 0..255 dari driver EC, ditampilkan sebagai
         * persentase tetapi DISEBUT "PWM", bukan "kecepatan": arti PWM
         * bergantung kurva kipas EC, jadi 25% PWM bukan 25% putaran. */
        if (ui->suhu_cpu.kipas_rpm <= 0 && ui->suhu_cpu.kipas_pct < 0)
            ps_tambah(&p, "%s.cache.v configure -text {—};", dasar_stat);
        if (ui->suhu_cpu.kipas_rpm > 0 && ui->suhu_cpu.kipas_pct >= 0)
            ps_tambah(&p, "%s.cache.v configure -text {%d RPM (%s) · PWM %d%%};",
                      dasar_stat, ui->suhu_cpu.kipas_rpm,
                      ui->suhu_cpu.sensor_kipas[0] ? ui->suhu_cpu.sensor_kipas : "-",
                      ui->suhu_cpu.kipas_pct);
        else
            ps_tambah(&p, "%s.cache.v configure -text {—};", dasar_stat);
    } else if (jenis == 1) {
        double total_gb = a->sys.mem_total_kb / 1048576.0;
        /* Delapan kotak: (1) Pemakaian (2) Terpakai (3) Tersedia (4) Cadangan
         * (5) Swap (6) Memori fisik (7) MHz (8) Persen cadangan.
         * Dulu label ke-6..8 salah pasang sehingga muncul "MHz 3115" dan
         * "Cache CPU" — sekarang tiap label berpasangan dengan nilainya. */
        ps_tambah(&p, "%s.pemakaian.l configure -text {%s};", dasar_stat, T_pemakaian[n]);
        ps_tambah(&p, "%s.kecepatan.l configure -text {%s};", dasar_stat, T_terpakai[n]);
        ps_tambah(&p, "%s.proses.l configure -text {%s};", dasar_stat, T_tersedia[n]);
        ps_tambah(&p, "%s.thread.l configure -text {%s};", dasar_stat, T_cadangan[n]);
        ps_tambah(&p, "%s.inti.l configure -text {Swap};", dasar_stat);
        ps_tambah(&p, "%s.logis.l configure -text {%s};", dasar_stat, T_memori_n[n]);
        ps_tambah(&p, "%s.uptime.l configure -text {%s};", dasar_stat, T_kecepatan[n]);
        ps_tambah(&p, "%s.cache.l configure -text {%s};", dasar_stat,
                  T_cadangan_pct[n]);

        ps_tambah(&p, "%s.pemakaian.v configure -text {%.0f%%};", dasar_stat, mem_pct);
        ps_tambah(&p, "%s.kecepatan.v configure -text {%.1f GB};", dasar_stat,
                  mem_kb / 1048576.0);
        ps_tambah(&p, "%s.proses.v configure -text {%.1f GB};", dasar_stat,
                  a->sys.mem_avail_kb / 1048576.0);
        ps_tambah(&p, "%s.thread.v configure -text {%.1f GB};", dasar_stat,
                  cadangan_kb / 1048576.0);
        ps_tambah(&p, "%s.inti.v configure -text {%.1f/%.1f GB};", dasar_stat,
                  (double)(a->sys.swap_total_kb - a->sys.swap_free_kb) / 1048576.0,
                  a->sys.swap_total_kb / 1048576.0);
        ps_tambah(&p, "%s.logis.v configure -text {%.1f/%.1f GB};", dasar_stat,
                  mem_kb / 1048576.0, total_gb);
        ps_tambah(&p, "%s.uptime.v configure -text {%d MHz};", dasar_stat,
                  ui->mhz_sekarang);
        ps_tambah(&p, "%s.cache.v configure -text {%d%%};", dasar_stat,
                  a->sys.mem_total_kb > 0
                      ? (int)((cadangan_kb / (double)a->sys.mem_total_kb) * 100.0)
                      : 0);
    } else if (jenis == 2 || jenis == 3) {
        /* Disk dan Jaringan: grafik area 60 detik seperti Windows 11, lalu
         * daftar perangkat nyata di bawahnya. Dulu panel ini hanya berisi tiga
         * baris keterangan di tengah kanvas sehingga tampak kosong. */
        ps_tambah(&p, "%s.kanan.kotak.kiri configure -text {%s};", dasar,
                  jenis == 2 ? (n ? "Disk activity" : "Aktivitas disk")
                             : (n ? "Throughput" : "Lalu lintas data"));

        snprintf(kanvas, sizeof kanvas, "%s.kanan.kotak.grafik", dasar);
        kosongkan_kanvas(ui, kanvas);
        {
            /* Skala: untuk disk dipakai MB/dtk, untuk jaringan kB/dtk. Puncak
             * selalu ikut nilai terbesar pada 60 detik terakhir supaya bentuk
             * grafiknya kelihatan walaupun lalu lintasnya kecil. */
            double nilai_grafik[60];
            int salin = ui->nriwayat > 60 ? 60 : ui->nriwayat;
            const double *r = riwayat_jenis(ui, jenis);
            double puncak = 0.0;
            for (int k = 0; k < salin; k++)
                if (r[k] > puncak)
                    puncak = r[k];
            /* Skala sendiri: grafik memakai 0..100, jadi nilai lalu lintas
             * (MB/dtk atau kB/dtk) dinormalkan ke puncaknya sendiri. Tanpa ini
             * grafik 1,5 kB/dtk menempel sebagai garis lurus di dasar kanvas. */
            double skala = puncak > 0.0 ? puncak * 1.15 : 1.0;
            for (int k = 0; k < salin; k++)
                nilai_grafik[k] = r[k] * 100.0 / skala;
            char teks_puncak[40];
            if (puncak <= 0.0)
                snprintf(teks_puncak, sizeof teks_puncak, "%.1f %s/%s", 0.0,
                         jenis == 2 ? "MB" : "kB", T_satuan[n]);
            else
                skala_teks(puncak, jenis, n, teks_puncak, sizeof teks_puncak);
            ps_tambah(&p, "%s.kanan.kotak.puncak configure -text {%s};", dasar,
                      teks_puncak);
            gambar_grafik(ui, kanvas, nilai_grafik, salin, aksen, isi);
            /* Kalau memang belum ada lalu lintas sama sekali, kanvas jangan
             * dibiarkan kosong tanpa penjelasan (dulu terlihat seperti rusak).
             * Keterangan ini diletakkan di bagian ATAS kanvas karena bagian
             * bawah dipakai daftar perangkat. */
            if (puncak <= 0.0) {
                int lebar, tinggi;
                ukuran_kanvas(ui, kanvas, &lebar, &tinggi);
                const char *kosong = jenis == 2
                    ? (n ? "No disk activity in the last 60 seconds\nThe graph appears as soon as a read or write happens"
                         : "Tidak ada aktivitas disk dalam 60 detik terakhir\nGrafik akan muncul begitu ada baca atau tulis")
                    : (n ? "No network traffic in the last 60 seconds\nThe graph appears as soon as data is sent or received"
                         : "Tidak ada lalu lintas jaringan dalam 60 detik terakhir\nGrafik akan muncul begitu ada data dikirim atau diterima");
                char aman[400];
                tk_aman(kosong, aman, sizeof aman);
                ps_tambah(&p, "catch {%s create text %d %d -text {%s} -fill %s "
                              "-justify center -font {{DejaVu Sans} 10} -width %d};",
                          kanvas, lebar / 2, tinggi / 3, aman, WARNA_REDUP,
                          lebar - 80);
            }
        }

        /* Disk: baris 1 Waktu aktif, baris 2 Baca, baris 3 Tulis.
         * Jaringan: baris 1 Laju, baris 2 Terima, baris 3 Kirim. */
        const char *lbl[8] = {jenis == 2 ? T_waktu_aktif[n] : T_laju[n],
                              jenis == 2 ? T_baca[n] : T_terima[n],
                              jenis == 2 ? T_tulis[n] : T_kirim[n],
                              T_pemakaian_pct[n], T_puncak[n], T_pakai[n],
                              T_uptime_lbl[n], T_cache_lbl[n]};
        static const char *urut[8] = {"pemakaian", "kecepatan", "proses", "thread",
                                      "inti", "logis", "uptime", "cache"};
        double laju = jenis == 2 ? a->disk_mb_s : a->net_kb_s;
        const char *unit = jenis == 2 ? "MB" : "kB";
        double puncak = 1.0;
        const double *r = riwayat_jenis(ui, jenis);
        for (int j = 0; j < ui->nriwayat; j++)
            if (r[j] > puncak)
                puncak = r[j];
        if (puncak < 1.0)
            puncak = 0.0;               /* belum ada lalu lintas: jangan mengarang */
        char nilai[8][80];
        snprintf(nilai[0], sizeof nilai[0], "%.2f %s/%s", laju, unit, T_satuan[n]);
        snprintf(nilai[1], sizeof nilai[1], "%.2f %s/%s", laju / 2.0, unit, T_satuan[n]);
        snprintf(nilai[2], sizeof nilai[2], "%.2f %s/%s", laju / 2.0, unit, T_satuan[n]);
        if (jenis == 2) {
            /* Waktu aktif = persen waktu disk sibuk pada detak ini
             * (dihitung model dari selisih io_ticks /proc/diskstats). */
            snprintf(nilai[0], sizeof nilai[0], "%.0f%%", a->disk_aktif_pct);
        }
        snprintf(nilai[3], sizeof nilai[3], "%d%%",
                 puncak > 0.0 && laju > 0.0 ? (int)(laju / puncak * 100.0) : 0);
        snprintf(nilai[4], sizeof nilai[4], "%.2f %s/%s", puncak, unit, T_satuan[n]);
        snprintf(nilai[5], sizeof nilai[5], "%s",
                 jenis == 2 ? (n ? "built-in" : "bawaan")
                            : (n ? "auto" : "otomatis"));
        {
            double naik = pk_uptime_sec();
            int jam = (int)(naik / 3600), menit = (int)((naik - jam * 3600) / 60);
            snprintf(nilai[6], sizeof nilai[6], "%d:%02d:%02d", jam, menit,
                     (int)naik % 60);
        }
        snprintf(nilai[7], sizeof nilai[7], "%s",
                 jenis == 2 ? (n ? "disk buffer" : "penyangga disk")
                            : (n ? "socket buffer" : "penyangga soket"));
        /* Baris "Pakai" berisi keterangan perangkat sungguhan, bukan kata
         * "bawaan"/"otomatis" yang tidak menjelaskan apa pun. */
        if (jenis == 2) {
            struct pk_perangkat d[PK_MAKS_PERANGKAT];
            int nd = pk_daftar_disk(d, PK_MAKS_PERANGKAT);
            if (nd > 0)
                snprintf(nilai[5], sizeof nilai[5], "%.50s", d[0].nama);
        } else {
            struct pk_perangkat jr[PK_MAKS_PERANGKAT];
            int nj = pk_daftar_jaringan(jr, PK_MAKS_PERANGKAT);
            if (nj > 0)
                snprintf(nilai[5], sizeof nilai[5], "%.50s", jr[0].nama);
        }
        for (int k = 0; k < 8; k++) {
            ps_tambah(&p, "%s.%s.l configure -text {%s};", dasar_stat, urut[k], lbl[k]);
            ps_tambah(&p, "%s.%s.v configure -text {%s};", dasar_stat, urut[k], nilai[k]);
        }

        /* daftar perangkat di dalam kanvas: nama + keterangan + total lalu
         * lintas, supaya halaman ini benar-benar menjelaskan perangkatnya */
        {
            int lebar, tinggi;
            ukuran_kanvas(ui, kanvas, &lebar, &tinggi);
            char baris_p[PK_MAKS_PERANGKAT][180];
            int nb = 0;
            if (jenis == 2) {
                struct pk_perangkat d[PK_MAKS_PERANGKAT];
                int nd = pk_daftar_disk(d, PK_MAKS_PERANGKAT);
                for (int k = 0; k < nd && nb < 4; k++) {
                    snprintf(baris_p[nb], sizeof baris_p[nb],
                             "%.20s   %.30s   %.1f GB %s", d[k].nama,
                             d[k].keterangan, d[k].nilai / 1073741824.0,
                             n ? "total I/O" : "total I/O");
                    nb++;
                }
            } else {
                struct pk_perangkat jr[PK_MAKS_PERANGKAT];
                int nj = pk_daftar_jaringan(jr, PK_MAKS_PERANGKAT);
                for (int k = 0; k < nj && nb < 4; k++) {
                    snprintf(baris_p[nb], sizeof baris_p[nb],
                             "%.20s   %.30s   %.2f MB %s", jr[k].nama,
                             jr[k].keterangan, jr[k].nilai / 1048576.0,
                             n ? "total traffic" : "total lalu lintas");
                    nb++;
                }
            }
            char gabung[800];
            size_t pos_g = 0;
            gabung[0] = '\0';
            for (int k = 0; k < nb && pos_g < sizeof gabung - 90; k++)
                pos_g += (size_t)snprintf(gabung + pos_g, sizeof gabung - pos_g,
                                          "%s\n", baris_p[k]);
            if (!nb)
                snprintf(gabung, sizeof gabung, "%s",
                         n ? "No device is reported by the kernel"
                           : "Kernel tidak melaporkan perangkat apa pun");
            char aman[900];
            tk_aman(gabung, aman, sizeof aman);
            ps_tambah(&p, "catch {%s create text %d %d -text {%s} -fill %s "
                          "-justify left -anchor sw -font {{DejaVu Sans} 9} "
                          "-width %d};", kanvas, 14, tinggi - 12, aman,
                      WARNA_REDUP, lebar - 28);
        }

    } else {
        /* ---------------- GPU ----------------
         * Panel kanan hanya menampilkan data yang benar-benar terbaca dari
         * sysfs. Kalau pemakaian tidak dibuka driver, grafiknya DIKOSONGKAN
         * (dulu isi grafik CPU/Jaringan tertinggal di kanvas sehingga halaman
         * GPU menampilkan grafik yang bukan miliknya). */
        struct pk_gpuinfo *g = &ui->gpuinfo;

        {
            /* Judul kotak menyebut SUMBER angka, bukan hanya "% Pemakaian":
             * pengguna berhak tahu apakah ini angka driver atau perkiraan. */
            char judul_kotak[160];
            if (g->pemakaian_pct < 0)
                snprintf(judul_kotak, sizeof judul_kotak, "%s", T_tidak_terbaca[n]);
            else if (g->sumber_pemakaian[0])
                snprintf(judul_kotak, sizeof judul_kotak, "%s · %s", T_persen[n],
                         g->sumber_pemakaian);
            else
                snprintf(judul_kotak, sizeof judul_kotak, "%s", T_persen[n]);
            char judul_aman[220];
            tk_aman(judul_kotak, judul_aman, sizeof judul_aman);
            ps_tambah(&p, "%s.kanan.kotak.kiri configure -text {%s};", dasar,
                      judul_aman);
        }
        ps_tambah(&p, "%s.kanan.kotak.puncak configure -text {%s};", dasar,
                  g->pemakaian_pct >= 0 ? "100%" : "—");

        snprintf(kanvas, sizeof kanvas, "%s.kanan.kotak.grafik", dasar);
        kosongkan_kanvas(ui, kanvas);
        if (!g->ada || g->pemakaian_pct < 0) {
            /* Kartu tidak ada, atau ada tetapi driver tidak membuka angka
             * pemakaiannya. Yang ditulis hanya KETERANGAN, tanpa grafik palsu. */
            int lebar, tinggi;
            ukuran_kanvas(ui, kanvas, &lebar, &tinggi);
            char sumber[300];
            if (g->ada) {
                snprintf(sumber, sizeof sumber, "%s", g->catatan[0] ? g->catatan
                                                                   : T_tidak_terbaca[n]);
            } else {
                snprintf(sumber, sizeof sumber, "%s", T_pesan_gpu[n]);
            }
            /* rincian yang berhasil dibaca tetap ditampilkan supaya tidak kosong */
            char rincian[400];
            size_t pos_r = 0;
            pos_r += (size_t)snprintf(rincian + pos_r, sizeof rincian - pos_r,
                                      n ? "Driver: %s   ·   Card: %s"
                                        : "Driver: %s   ·   Kartu: %s",
                                      g->driver[0] ? g->driver : "-",
                                      g->ada ? g->vendor : "-");
            if (g->suhu_c >= 0)
                pos_r += (size_t)snprintf(rincian + pos_r, sizeof rincian - pos_r,
                                          n ? "   ·   Temp: %d °C (%s)"
                                            : "   ·   Suhu: %d °C (%s)",
                                          g->suhu_c,
                                          g->suhu_pinjam ? T_suhu_paket[n]
                                                         : (g->sensor_suhu[0]
                                                                ? g->sensor_suhu
                                                                : "-"));
            if (g->kini_mhz > 0)
                pos_r += (size_t)snprintf(rincian + pos_r, sizeof rincian - pos_r,
                                          n ? "   ·   %d/%d MHz" : "   ·   %d/%d MHz",
                                          g->kini_mhz, g->maks_mhz > 0 ? g->maks_mhz
                                                                       : g->kini_mhz);
            char aman[900];
            char gabung[800];
            snprintf(gabung, sizeof gabung, "%s\n\n%s", sumber, rincian);
            tk_aman(gabung, aman, sizeof aman);
            ps_tambah(&p, "catch {%s create text %d %d -text {%s} -fill %s "
                          "-justify center -font {{DejaVu Sans} 10} -width %d};",
                      kanvas, lebar / 2, tinggi / 2, aman, WARNA_REDUP,
                      lebar - 80);
            ui->peringatan_gpu = 1;
        } else if (g->pemakaian_pct >= 0) {
            double nilai_grafik[60];
            int salin = ui->nriwayat > 60 ? 60 : ui->nriwayat;
            for (int k = 0; k < salin; k++)
                nilai_grafik[k] = ui->riwayat_gpu[k];
            gambar_grafik(ui, kanvas, nilai_grafik, salin, WARNA_GPU, "#4a2a22");
        } else {
            /* ada kartu, tetapi pemakaian tidak terbuka: tulis alasannya */
            int lebar, tinggi;
            ukuran_kanvas(ui, kanvas, &lebar, &tinggi);
            char aman[400];
            tk_aman(g->catatan[0] ? g->catatan : "—", aman, sizeof aman);
            ps_tambah(&p, "catch {%s create text %d %d -text {%s} -fill %s "
                          "-justify center -font {{DejaVu Sans} 10} -width %d};",
                      kanvas, lebar / 2, tinggi / 2, aman, WARNA_REDUP,
                      lebar - 60);
            ui->peringatan_gpu = 1;
        }

        /* delapan baris statistik GPU */
        /* Label ke-4 dulu ikut "Kartu" sehingga muncul "Kartu" dua kali;
         * sekarang jelas: Pemakaian. */
        const char *lbl[8] = {T_driver[n], T_kartu[n], T_memori_gpu[n],
                              T_pemakaian[n], T_suhu[n], T_kipas[n],
                              T_frekuensi[n], T_catatan[n]};
        static const char *urut[8] = {"pemakaian", "kecepatan", "proses", "thread",
                                      "inti", "logis", "uptime", "cache"};
        char nilai[8][80];
        snprintf(nilai[0], sizeof nilai[0], "%.20s",
                 g->driver[0] ? g->driver : "—");
        snprintf(nilai[1], sizeof nilai[1], "%.20s", g->vendor[0] ? g->vendor : "—");
        if (g->mem_total_mb > 0)
            snprintf(nilai[2], sizeof nilai[2], "%d/%d MB", g->mem_terpakai_mb,
                     g->mem_total_mb);
        else
            snprintf(nilai[2], sizeof nilai[2], "%s",
                     g->ada ? (n ? "shared system memory" : "memori sistem bersama")
                            : "—");
        /* Nilai sebenarnya diisi di bawah (setelah perkiraan frekuensi),
         * karena di sini dulu selalu tertulis "—" walaupun angka tersedia. */
        snprintf(nilai[3], sizeof nilai[3], "%s",
                 g->pemakaian_pct >= 0 ? "—" : (n ? "not exposed" : "tidak dibuka"));
        if (g->suhu_c >= 0)
            snprintf(nilai[4], sizeof nilai[4], "%d °C (%s)", g->suhu_c,
                     g->suhu_pinjam ? T_suhu_paket[n]
                                    : (g->sensor_suhu[0] ? g->sensor_suhu : "-"));
        else
            snprintf(nilai[4], sizeof nilai[4], "—");
        if (g->kipas_rpm > 0 && g->kipas_perangkat)
            snprintf(nilai[5], sizeof nilai[5], "%d RPM (%s)", g->kipas_rpm,
                     T_kipas_perangkat[n]);
        else if (g->kipas_rpm > 0)
            snprintf(nilai[5], sizeof nilai[5], "%d RPM", g->kipas_rpm);
        else
            snprintf(nilai[5], sizeof nilai[5], "—");
        if (g->kini_mhz > 0)
            snprintf(nilai[6], sizeof nilai[6], "%d/%d MHz", g->kini_mhz,
                     g->maks_mhz > 0 ? g->maks_mhz : g->kini_mhz);
        else
            snprintf(nilai[6], sizeof nilai[6], "—");
        /* Baris "Pemakaian" dulu selalu "—" walaupun kartunya punya angka.
         * Sekarang diisi angka yang sama dengan label besar di panel. */
        if (g->pemakaian_pct >= 0)
            snprintf(nilai[3], sizeof nilai[3], "%d%%", g->pemakaian_pct);
        else
            snprintf(nilai[3], sizeof nilai[3], "—");
        if (g->sumber_pemakaian[0] && g->catatan[0])
            snprintf(nilai[7], sizeof nilai[7], "%.38s: %.38s",
                     g->sumber_pemakaian, g->catatan);
        else
            snprintf(nilai[7], sizeof nilai[7], "%.70s",
                     g->ada ? (g->catatan[0] ? g->catatan : "—")
                            : (n ? "no graphics card found in /sys/class/drm"
                                 : "kartu grafis tidak ditemukan di /sys/class/drm"));

        for (int k = 0; k < 8; k++) {
            ps_tambah(&p, "%s.%s.l configure -text {%s};", dasar_stat, urut[k], lbl[k]);
            ps_tambah(&p, "%s.%s.v configure -text {%s};", dasar_stat, urut[k], nilai[k]);
        }
    }

    ps_jalan(ui->interp, &p);
}

static void gambar(struct pk_ui *ui)
{
    struct pk_app *a = &ui->app;

    /* Petunjuk kotak cari diselaraskan di SETIAP gambar.
     *
     * Ini pengaman, bukan hiasan. Petunjuk itu label yang ditempel DI ATAS
     * entry, jadi kalau keadaannya tidak diperbarui ia menutupi teks yang
     * sedang diketik — persis keluhan "kotaknya kosong padahal menyaring".
     * Tk mengirim trace variabel dengan urutan yang berbeda antara perubahan
     * dari widget dan dari kode, jadi mengandalkan trace saja tidak cukup;
     * di sini keadaannya dipastikan sekali per gambar. */
    if (ui->halaman == 0)
        tk_jalan(ui->interp, "catch {kabatask_petunjuk}", NULL, 0);

    gambar_kartu(ui);
    if (ui->halaman == 1)
        gambar_kinerja(ui);
    if (ui->halaman != 0)
        return;

    struct penyusun p;
    ps_awal(&p);
    /* Urutan tampil: paling berat di atas. Daftar grup sendiri sudah diurutkan
     * model, tetapi sebaiknya tidak bergantung pada itu — urutannya dihitung
     * lagi di sini supaya tampilan selalu "paling berat dulu". */
    int urutan[PK_GRUP_MAKS];
    int ngrup = a->ngrup < PK_GRUP_MAKS ? a->ngrup : PK_GRUP_MAKS;
    for (int k = 0; k < ngrup; k++)
        urutan[k] = k;
    for (int k = 1; k < ngrup; k++) {
        int kunci = urutan[k];
        double nilai = a->grup[kunci].cpu;
        unsigned long long mem = a->grup[kunci].mem;
        int j = k - 1;
        /* CPU menurun; kalau CPU sama, memori terbesar lebih dulu supaya
         * daftar tidak dipenuhi thread kernel ber-CPU 0. */
        while (j >= 0 && (a->grup[urutan[j]].cpu < nilai ||
                          (a->grup[urutan[j]].cpu == nilai &&
                           a->grup[urutan[j]].mem < mem))) {
            urutan[j + 1] = urutan[j];
            j--;
        }
        urutan[j + 1] = kunci;
    }

    int baris_pilih = -1;       /* nomor baris yang cocok dengan pilihan tersimpan */

    ui->sedang_menggambar = 1;

    /* Baris dibangun ulang tiap detak. Indeks grup TIDAK stabil antar-detak
     * (grup disusun ulang dari hasil scan), jadi id baris tidak bisa dipakai
     * untuk mengingat pilihan — dulu itulah sebabnya tanda menempel ke grup
     * yang salah atau hilang. Yang diingat adalah PID prosesnya. */
    ps_tambah(&p, "catch {.batang.isi.tumpuk.proses.bingkai.t delete "
                  "[.batang.isi.tumpuk.proses.bingkai.t children {}]};");

    int baris = 0;
    for (int gi = 0; gi < ngrup && baris < 1000; gi++) {
        int g = urutan[gi];
        struct pk_grup *gr = &a->grup[g];
        if (!a->tampil_sistem && gr->kategori == PK_KAT_SISTEM)
            continue;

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

        /* Jumlah thread = jumlah thread seluruh proses dalam grup. Dulu untuk
         * grup hanya ditulis "{}" sehingga kolom Thread tampak kosong. */
        long thread_grup = 0;
        const char *status_grup = "";
        char user_grup[64] = "";
        for (int k = 0; k < a->nprocs; k++) {
            struct pk_proc *pr2 = &a->procs[k];
            if (strncmp(pr2->name, gr->nama, PK_NAME_MAX) != 0)
                continue;
            /* grup sistem boleh berisi proses dengan nama sama; cukup itu */

            thread_grup += pr2->threads;
            if (!user_grup[0])
                tk_aman(pr2->user, user_grup, sizeof user_grup);
            if (!status_grup[0])
                status_grup = nama_status(pr2->state, a->bahasa);
        }

        /* Dulu selalu "insert {} end": urutan baris jadi terbalik (yang CPU
         * terkecil muncul paling atas) dan baris baru masuk ke bawah daftar,
         * sehingga tabel tidak bisa diandalkan. Sekarang kalau baris grup ini
         * sudah ada, isinya diperbarui di tempat; kalau belum, disisipkan di
         * posisi yang benar sesuai urutan. */
        char id_baris[32];
        snprintf(id_baris, sizeof id_baris, "g%d", g);

        /* Pencocokan pilihan: NAMA grup lebih stabil daripada PID, karena satu
         * grup bisa berpindah dari satu baris proses ke baris gabungan (dan
         * sebaliknya) ketika jumlah anggotanya berubah. PID tetap dipakai
         * sebagai cadangan untuk grup yang anggotanya berganti. */
        if (ui->nama_terpilih[0] &&
            strncmp(gr->nama, ui->nama_terpilih, PK_NAME_MAX) == 0)
            baris_pilih = baris;

        if (gr->pertama >= 0 && gr->pertama < a->nprocs) {
            struct pk_proc *pr = &a->procs[gr->pertama];
            if (ui->pid_terpilih > 0 && (pid_t)pr->pid == ui->pid_terpilih)
                baris_pilih = baris;
            char user_aman[64];
            tk_aman(pr->user, user_aman, sizeof user_aman);
            char teks_baris[PK_NAME_MAX * 2 + 24];
            snprintf(teks_baris, sizeof teks_baris, "%s (%d)", nama_aman, (int)pr->pid);
            /* ikon aplikasi: dari .desktop proses ini; kalau tidak ada,
             * ikon KabaTask-C (selalu ada, tidak menyesatkan). */
            const char *jalur_ikon = ikon_cari(pr->name);
            if (!jalur_ikon)
                jalur_ikon = ikon_umum();     /* netral, bukan tebakan */
            char ikon_aman[600];
            tk_aman(jalur_ikon ? jalur_ikon : "", ikon_aman, sizeof ikon_aman);
            ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t insert {} %d "
                          "-id {%s} -text {%s} -image [kabatask_ikon {%s}] "
                          "-values [list 0 {%s} {%s} %.1f %.1fM %ld];",
                      baris, id_baris, teks_baris, ikon_aman, user_aman,
                      nama_status(pr->state, a->bahasa),
                      gr->cpu, gr->mem / 1048576.0,
                      thread_grup > 0 ? thread_grup : (long)pr->threads);
        } else {
            if (ui->nama_terpilih[0] &&
                strncmp(gr->nama, ui->nama_terpilih, PK_NAME_MAX) == 0)
                baris_pilih = baris;    /* baris gabungan juga bisa dipilih */
            char teks_baris[PK_NAME_MAX * 2 + 40];
            snprintf(teks_baris, sizeof teks_baris,
                     a->bahasa ? "%s (%d processes)" : "%s (%d proses)",
                     nama_aman, gr->jumlah);
            const char *jalur_ikon = ikon_cari(gr->nama);
            if (!jalur_ikon)
                jalur_ikon = ikon_umum();     /* netral, bukan tebakan */
            char ikon_aman[600];
            tk_aman(jalur_ikon ? jalur_ikon : "", ikon_aman, sizeof ikon_aman);
            ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t insert {} %d "
                          "-id {%s} -text {%s} -image [kabatask_ikon {%s}] "
                          "-values [list 0 {%s} {%s} %.1f %.1fM %ld];",
                      baris, id_baris, teks_baris, ikon_aman, user_grup,
                      status_grup, gr->cpu, gr->mem / 1048576.0, thread_grup);

        }
        baris++;
    }

    /* Pasang kembali penandaan. Dipasang di sini (bukan hanya saat diklik)
     * supaya pilihan tetap terlihat walaupun tabelnya diperbarui tiap detak. */
    ps_jalan(ui->interp, &p);

    /* Pasang kembali tanda pilihan BERDASARKAN PID, sesudah semua baris ada.
     * Ini yang membuat tanda tidak hilang saat tabel dibangun ulang tiap detak:
     * event <<TreeviewSelect>> yang dipicu proses "delete" diabaikan oleh
     * cmd_pilihan (lihat sedang_menggambar), jadi pilihan tersimpan utuh. */
    if ((ui->pid_terpilih > 1 || ui->nama_terpilih[0]) && baris_pilih >= 0) {
        /* Baris yang cocok sudah dihitung di C saat baris dibuat (dicocokkan
         * lewat PID). Mencocokkan teks lewat Tcl tidak bisa diandalkan: nama
         * grup hanya ditulis pada beberapa baris pertama, sisanya kosong. */
        char perintah[400], hasil[32];
        snprintf(perintah, sizeof perintah,
                 "set ::baris [lindex [.batang.isi.tumpuk.proses.bingkai.t "
                 "children {}] %d]; "
                 ".batang.isi.tumpuk.proses.bingkai.t selection set $::baris; "
                 "set ::n 1; set ::n", baris_pilih);
        int rc_set = tk_jalan(ui->interp, perintah, hasil, sizeof hasil);
        if (rc_set != 0 || atoi(hasil) != 1) {
            ui->pid_terpilih = 0;       /* barisnya tidak bisa ditandai lagi */
            ui->proses_terpilih = -1;
        }
    } else if (ui->pid_terpilih > 1 || ui->nama_terpilih[0]) {
        /* Baris tidak ditemukan pada detak ini. JANGAN langsung membuang
         * pilihan: proses bisa sedang berhenti sejenak atau tersaring, dan dulu
         * pembuangan ini yang membuat tanda biru hilang tanpa sebab. Pilihan
         * dibuang hanya kalau prosesnya benar-benar sudah tidak ada — dicoba
         * beberapa detak berturut-turut supaya tidak salah buang. */
        if (++ui->pilihan_hilang > 3) {
            ui->pid_terpilih = 0;
            ui->proses_terpilih = -1;
            ui->nama_terpilih[0] = '\0';
            ui->pilihan_hilang = 0;
        }
    }
    if (baris_pilih >= 0)
        ui->pilihan_hilang = 0;
    ui->hasil_cari = baris;     /* dipakai bilah status saat ada pencarian */

    /* Bilah status kanan: CPU/RAM, ditambah jumlah hasil bila sedang mencari.
     * Ditulis di sini karena hanya di sini angka hasil pencarian sudah pasti. */
    {
        struct penyusun ps;
        char teks[260];
        /* Teks disusun UTUH di C, lalu dikirim dengan kurung kurawal. Dulu
         * pesannya disusun di dalam format Tcl dengan tanda kutip, dan kutip
         * bersarang itu memutus perintahnya — catch menelannya, sehingga bilah
         * status tidak pernah berubah. */
        /* Sebut dasar angka memori. Ini penting justru karena banyak orang
         * mengira kolom memori = RSS seperti di top: kalau PSS baru terbaca
         * untuk sebagian proses, pengguna berhak tahu. */
        int tak_terbaca = a->nprocs - a->n_pss_dibaca;
        char dasar_mem[96];
        if (a->n_pss_dibaca >= a->nprocs && a->nprocs > 0)
            snprintf(dasar_mem, sizeof dasar_mem, "PSS");
        else
            snprintf(dasar_mem, sizeof dasar_mem, "PSS %d/%d%s%d",
                     a->n_pss_dibaca, a->nprocs,
                     a->bahasa ? " RSS " : " RSS ", tak_terbaca);

        if (a->cari[0])
            snprintf(teks, sizeof teks, "CPU %dx · %.1f GB RAM · %s · %s %s: %d %s",
                     a->sys.ncpu, a->sys.mem_total_kb / 1048576.0, dasar_mem,
                     a->bahasa ? "filter" : "cari", a->cari, baris,
                     a->bahasa ? "match" : "cocok");
        else
            snprintf(teks, sizeof teks, "CPU %dx · %.1f GB RAM · %s",
                     a->sys.ncpu, a->sys.mem_total_kb / 1048576.0, dasar_mem);
        char aman[520];
        tk_aman(teks, aman, sizeof aman);
        ps_awal(&ps);
        ps_tambah(&ps, ".status.kanan configure -text {%s};", aman);
        ps_jalan(ui->interp, &ps);
    }
    ui->sedang_menggambar = 0;

    if (ui->pid_terpilih > 1 || ui->nama_terpilih[0])
        tk_jalan(ui->interp,
                 "catch {.batang.isi.tumpuk.proses.cari.akhir configure -state normal}",
                 NULL, 0);
}

/* --- detak ------------------------------------------------------------- */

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

/* --- perintah yang dipanggil dari Tcl ---------------------------------- */

static int cmd_pause(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    struct pk_ui *ui = cd;
    (void)argc; (void)argv;
    ui->jeda = !ui->jeda;
    char skrip[256];
    snprintf(skrip, sizeof skrip,
             ".atas.jeda configure -text {%s};",
             ui->jeda ? T_lanjut[ui->app.bahasa] : T_jeda[ui->app.bahasa]);
    tk_jalan(i, skrip, NULL, 0);
    if (!ui->jeda)
        gambar(ui);
    return TCL_OK;
}

static int cmd_sistem(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    struct pk_ui *ui = cd;
    (void)i; (void)argc; (void)argv;
    ui->app.tampil_sistem = !ui->app.tampil_sistem;
    gambar(ui);
    return TCL_OK;
}

static int cmd_saring(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    struct pk_ui *ui = cd;
    (void)argc; (void)argv;
    /* Salin ke buffer MILIK KITA lebih dulu: nilai dari Tcl_GetVar bisa
     * berubah/hilang ketika Tcl_Eval berikutnya berjalan (pointer menggantung). */
    char isi[PK_NAME_MAX];
    snprintf(isi, sizeof isi, "%s",
             Tcl_GetVar(i, "cari", TCL_GLOBAL_ONLY) ?: "");

    /* JANGAN membaca isi widget di sini sebagai "cadangan".
     *
     * Percobaan pertama menambahkan cadangan: kalau variabel kosong, ambil
     * [.pe.cari.e get]. Itu salah, dan kesalahannya halus. Ketika variabel
     * ditulis secara programatis (set ::cari …, tombol Escape), Tk mengirim
     * trace LEBIH DULU, baru menyusul menyegarkan widget. Jadi di dalam trace
     * widget masih berisi teks LAMA: cadangan itu membaca teks basi, menimpa
     * variabel yang baru diisi, dan widget lalu disegarkan ke nilai basi itu.
     * Akibatnya "set ::cari python" membuat kotak tampak kosong.
     *
     * Sekarang sumber kebenaran hanya satu: variabel ::cari. Widget memuatnya
     * lewat -textvariable, dan setiap perubahan dari sisi aplikasi juga
     * menghapus isi widget secara eksplisit. */
    snprintf(ui->app.cari, sizeof ui->app.cari, "%s", isi);
    gambar(ui);
    return TCL_OK;
}

/* bgerror — pengganti dialog "Application Error" bawaan Tk.
 *
 * Pesan ditulis di bilah status supaya pengguna tetap melihat masalahnya,
 * tetapi aplikasi tidak terblokir. Tidak memakai tk_messageBox. */
static int cmd_bgerror(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    struct pk_ui *ui = cd;
    (void)i;
    /* argv[0] adalah nama perintahnya sendiri ("bgerror"); pesannya di argv[1].
     * Kesalahan ini sempat tertangkap uji: bilah status menulis
     * "Galat skrip: bgerror" alih-alih isi galatnya. */
    const char *pesan = argc > 1 && argv[1] && argv[1][0] ? argv[1] : "galat Tcl";
    /* ambil baris pertama saja; sisanya biasanya jejak tumpukan */
    char satu[200];
    size_t k = 0;
    for (const char *c = pesan; *c && *c != '\n' && k < sizeof satu - 1; c++)
        satu[k++] = *c;
    satu[k] = '\0';

    char teks[280];
    snprintf(teks, sizeof teks, ui->app.bahasa ? "Script error: %s" : "Galat skrip: %s",
             satu);
    char aman[600];
    tk_aman(teks, aman, sizeof aman);
    char jalan[700];
    snprintf(jalan, sizeof jalan, "catch {.status.kanan configure -text {%s}}", aman);
    tk_jalan(ui->interp, jalan, NULL, 0);
    return TCL_OK;
}

/* kabatask_info_mem — dipanggil saat kepala kolom "Memori (PSS)" diklik.
 *
 * PSS dibaca bergiliran tiap detak (supaya ringan), jadi bisa ada baris yang
 * angkanya masih dari beberapa detak lalu. Di sini seluruh tabel dihitung
 * ulang tanpa batas, sekali, lalu layar digambar lagi. Sesudah itu bilah
 * status menyebut terus terang dasarnya:
 *   "Memori: PSS dari 118 proses + RSS 0 proses (3 tak terbaca)"
 */
static int cmd_info_mem(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    struct pk_ui *ui = cd;
    (void)argc; (void)argv;
    int n = ui->app.nprocs;
    int dapat = pk_pss_penuh(ui->app.procs, n);
    if (n > 0)
        ui->app.n_pss_dibaca = dapat;
    /* Jumlah memori per grup HARUS dihitung ulang: pk_detak tidak dijalankan
     * di sini, jadi tanpa ini tabel tetap menampilkan angka PSS/RSS yang lama
     * walaupun app.procs sudah berisi PSS baru (uji menangkapnya: anak uji
     * ber-RSS 14.6 MB tetap tertulis 14.6 MB padahal PSS-nya 7.5 MB). */
    pk_hitung_ulang_mem(&ui->app);
    gambar(ui);

    /* Penjelasan singkat di bilah status — bukan dialog: aturan panel ini
     * tidak memakai kotak pesan. */
    char teks[260];
    int gagal = n - dapat;
    if (gagal > 0)
        snprintf(teks, sizeof teks, "%s — %d/%d (%d %s)",
                 T_saring_mem[ui->app.bahasa], dapat, n, gagal,
                 ui->app.bahasa ? "unreadable" : "tak terbaca");
    else
        snprintf(teks, sizeof teks, "%s", T_saring_mem[ui->app.bahasa]);

    char aman[520];
    tk_aman(teks, aman, sizeof aman);
    char jalan[640];
    snprintf(jalan, sizeof jalan, "catch {.status.kanan configure -text {%s}}", aman);
    tk_jalan(i, jalan, NULL, 0);
    return TCL_OK;
}

/* Buka tautan dengan xdg-open; tidak ada dependensi baru. */
static int cmd_buka(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    (void)cd; (void)i;
    if (argc < 2)
        return TCL_ERROR;
    /* hanya izinkan alamat yang kita kenal, jangan sampai skrip menyuruh apa pun */
    if (strncmp(argv[1], "https://", 8) != 0)
        return TCL_ERROR;
    char perintah[256];
    snprintf(perintah, sizeof perintah, "xdg-open '%s' >/dev/null 2>&1 &", argv[1]);
    if (system(perintah) != 0)
        return TCL_OK;               /* gagal membuka bukan alasan mematikan app */
    return TCL_OK;
}

/* PID proses pertama pada grup, atau -1 kalau grup berisi lebih dari satu. */
/* Cari indeks grup berdasarkan NAMA yang tersimpan.
 *
 * Penting: indeks grup TIDAK stabil antar-detak (urutan disusun ulang mengikuti
 * beban). Dulu cmd_akhirkan memakai indeks dari id baris "g<indeks>", sehingga
 * pada baris besar — yang peringkatnya sering berubah — tombol bisa berakhir
 * memakai PID proses LAIN atau menolak dengan "proses sistem". */
static int indeks_grup_nama(struct pk_ui *ui, const char *nama)
{
    struct pk_app *a = &ui->app;
    if (!nama || !nama[0])
        return -1;
    for (int k = 0; k < a->ngrup && k < PK_GRUP_MAKS; k++)
        if (strncmp(a->grup[k].nama, nama, PK_NAME_MAX) == 0)
            return k;
    return -1;
}

static int pid_grup(struct pk_ui *ui, int indeks)
{
    struct pk_app *a = &ui->app;
    if (indeks < 0 || indeks >= a->ngrup)
        return -1;
    if (a->grup[indeks].jumlah > 1)
        return -1;
    int i = a->grup[indeks].pertama;
    if (i < 0 || i >= a->nprocs)
        return -1;
    return (int)a->procs[i].pid;
}

/* kabatask_pilihan — dipanggil saat pilihan tabel berubah.
 *
 * Selain menyalakan/mematikan tombol Akhiri tugas, pilihannya DISIMPAN di
 * struct. Dulu pilihan hanya dibaca dari Tcl, sehingga begitu tabel dibangun
 * ulang (tiap detak) tandanya hilang dan tombol mati lagi — persis keluhan
 * "mark-nya langsung hilang". */
static int cmd_pilihan(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    struct pk_ui *ui = cd;
    (void)i;
    (void)argc;
    (void)argv;
    struct pk_app *a = &ui->app;

    /* Abaikan event yang dipicu Tk sendiri selama tabel dibangun ulang
     * (delete/insert memicu <<TreeviewSelect>> dengan selection = kosong).
     * Dulu event itu menimpa pilihan pengguna sehingga tandanya hilang. */
    if (ui->sedang_menggambar)
        return TCL_OK;

    char hasil[64] = "";
    tk_jalan(ui->interp,
             "set ::pilih [.batang.isi.tumpuk.proses.bingkai.t selection];"
             "if {$::pilih ne {}} {lindex $::pilih 0}", hasil, sizeof hasil);

    ui->proses_terpilih = -1;
    ui->pid_terpilih = 0;
    ui->nama_terpilih[0] = '\0';

    if (strncmp(hasil, "g", 1) == 0) {
        int indeks = atoi(hasil + 1);
        if (indeks >= 0 && indeks < a->ngrup) {
            ui->proses_terpilih = indeks;
            /* nama grup: kunci utama pencocokan antar-detak */
            snprintf(ui->nama_terpilih, sizeof ui->nama_terpilih, "%s",
                     a->grup[indeks].nama);
            /* PID hanya kalau grup berisi tepat satu proses */
            if (a->grup[indeks].jumlah == 1) {
                int p = a->grup[indeks].pertama;
                if (p >= 0 && p < a->nprocs)
                    ui->pid_terpilih = a->procs[p].pid;
            }
        }
    }

    /* Tombol juga menyala untuk baris GABUNGAN (grup berisi beberapa proses).
     * Dulu syaratnya hanya pid_terpilih > 1, sehingga memilih baris seperti
     * "firefox-bin (3 proses)" meninggalkan tombol mati tanpa penjelasan. */
    int bisa = ui->pid_terpilih > 1 || ui->nama_terpilih[0] != '\0';
    tk_jalan(ui->interp,
             bisa ? ".batang.isi.tumpuk.proses.cari.akhir configure -state normal"
                  : ".batang.isi.tumpuk.proses.cari.akhir configure -state disabled",
             NULL, 0);
    return TCL_OK;
}

/* kabatask_akhirkan — minta konfirmasi lalu kirim SIGTERM (bukan SIGKILL),
 * supaya proses sempat menyimpan pekerjaan dan menutup berkas. */
static int cmd_akhirkan(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    struct pk_ui *ui = cd;
    (void)i;
    (void)argc;
    (void)argv;
    struct pk_app *a = &ui->app;
    int n = a->bahasa;

    /* Baris yang dipilih. Indeks dari id baris TIDAK dipakai sebagai sumber
     * utama: indeks grup berubah setiap detak. Yang dipakai adalah nama grup
     * yang tersimpan saat pengguna mengklik (lihat cmd_pilihan). */
    int indeks = indeks_grup_nama(ui, ui->nama_terpilih);
    if (indeks < 0) {
        /* cadangan: baris yang sedang ditandai di tabel */
        char pilihan[64] = "";
        tk_jalan(ui->interp,
                 "set ::pilih [.batang.isi.tumpuk.proses.bingkai.t selection];"
                 "if {$::pilih ne {}} {lindex $::pilih 0}", pilihan, sizeof pilihan);
        if (strncmp(pilihan, "g", 1) != 0)
            return TCL_OK;
        indeks = atoi(pilihan + 1);
    }
    if (indeks < 0 || indeks >= a->ngrup)
        return TCL_OK;

    struct pk_grup *gr = &a->grup[indeks];

    if (gr->jumlah > 1) {
        /* baris gabungan: jangan menebak proses mana yang dimaksud */
        char pesan[300], aman[400];
        snprintf(pesan, sizeof pesan, T_grup[n], gr->jumlah);
        tk_aman(pesan, aman, sizeof aman);
        char perintah_grup[600];
        snprintf(perintah_grup, sizeof perintah_grup,
                 "catch {.status.kanan configure -text {%s}}", aman);
        tk_jalan(ui->interp, perintah_grup, NULL, 0);
        return TCL_OK;
    }

    int pid = pid_grup(ui, indeks);
    if (pid <= 1)
        return TCL_OK;

    char nama_aman[PK_NAME_MAX * 2];
    tk_aman(gr->nama, nama_aman, sizeof nama_aman);

    /* Konfirmasi. tk_messageBox di sini pantas: tindakannya merusak dan
     * pengguna harus memutuskan. Hasilnya dibaca dari variabel ::jawab. */
    char pesan[400], pesan_aman[600], perintah[900];
    snprintf(pesan, sizeof pesan, T_tanya_akhiri[n], gr->nama, pid);
    tk_aman(pesan, pesan_aman, sizeof pesan_aman);
    snprintf(perintah, sizeof perintah,
             "set ::jawab 0; "
             "if {[catch {tk_messageBox -icon question -type yesno -parent . "
             "-title {Akhiri tugas} -message {%s}} ::hasil] == 0 "
             "&& $::hasil eq {yes}} {set ::jawab 1}",
             pesan_aman);
    tk_jalan(ui->interp, perintah, NULL, 0);
    const char *jawab = Tcl_GetVar(ui->interp, "::jawab", TCL_GLOBAL_ONLY);
    if (!jawab || atoi(jawab) != 1)
        return TCL_OK;

    int hasil = pk_akhiri_proses(pid, 0);
    if (hasil != 0) {
        const char *sebab = T_butuh_admin[n];
        if (hasil == -2)
            sebab = n ? "The process has already ended." : "Prosesnya sudah berakhir.";
        else if (hasil == -3)
            sebab = n ? "This is a system process." : "Ini proses sistem.";
        char sebab_aman[300], perintah_sebab[500];
        tk_aman(sebab, sebab_aman, sizeof sebab_aman);
        snprintf(perintah_sebab, sizeof perintah_sebab,
                 "catch {.status.kanan configure -text {%s}}", sebab_aman);
        tk_jalan(ui->interp, perintah_sebab, NULL, 0);
        return TCL_OK;
    }

    ui->proses_terpilih = -1;
    ui->pid_terpilih = 0;
    ui->nama_terpilih[0] = '\0';
    ui->pilihan_hilang = 0;

    /* beri jeda singkat supaya proses sempat berhenti, lalu segarkan tabel */
    {
        /* jeda 250 ms: cukup bagi kernel untuk membuang proses dari /proc */
        struct timeval jeda_tv = {0, 250000};
        select(0, NULL, NULL, NULL, &jeda_tv);
    }
    if (!ui->jeda) {
        pk_detak(&ui->app);
        gambar(ui);
    }
    tk_jalan(ui->interp,
             n ? "catch {.status.kanan configure -text {Task ended}}"
               : "catch {.status.kanan configure -text {Tugas diakhiri}}",
             NULL, 0);
    return TCL_OK;
}

/* kabatask_sorot <0..4> <0|1> — nyalakan/matikan latar kartu saat kursor
 * berada di atasnya. Kartu yang sedang dipilih tetap memakai gaya "pilih". */
static int cmd_sorot(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    struct pk_ui *ui = cd;
    (void)i;
    if (argc < 3)
        return TCL_ERROR;
    int jenis = atoi(argv[1]);
    int nyala = atoi(argv[2]);
    static const char *nama[] = {"cpu", "mem", "disk", "net", "gpu"};
    if (jenis < 0 || jenis > 4)
        return TCL_OK;
    char perintah[400];
    if (nyala && jenis != ui->kinerja_jenis)
        snprintf(perintah, sizeof perintah,
                 "catch {.batang.isi.tumpuk.kinerja.badan.kiri.%s configure "
                 "-style Sorot.TFrame}", nama[jenis]);
    else
        snprintf(perintah, sizeof perintah,
                 "catch {.batang.isi.tumpuk.kinerja.badan.kiri.%s configure "
                 "-style %s}", nama[jenis],
                 jenis == ui->kinerja_jenis ? "KartuPilih.TFrame" : "Kartu.TFrame");
    tk_jalan(ui->interp, perintah, NULL, 0);
    return TCL_OK;
}

/* kabatask_kinerja <0..4> — ganti jenis halaman Kinerja. */
static int cmd_kinerja(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    struct pk_ui *ui = cd;
    (void)i;
    if (argc < 2)
        return TCL_ERROR;
    int jenis = atoi(argv[1]);
    if (jenis < 0 || jenis > 4)
        jenis = 0;
    ui->kinerja_jenis = jenis;
    static const char *nama[] = {"cpu", "mem", "disk", "net", "gpu"};
    char perintah[1200];
    size_t pos = 0;
    for (int k = 0; k < 5; k++)
        pos += (size_t)snprintf(perintah + pos, sizeof perintah - pos,
                                "catch {.batang.isi.tumpuk.kinerja.badan.kiri.%s "
                                "configure -style %s};", nama[k],
                                k == jenis ? "KartuPilih.TFrame" : "Kartu.TFrame");
    tk_jalan(ui->interp, perintah, NULL, 0);
    gambar_kinerja(ui);
    return TCL_OK;
}

static int cmd_bahasa(ClientData cd, Tcl_Interp *i, int argc, const char *argv[])
{
    struct pk_ui *ui = cd;
    (void)i;
    if (argc < 2)
        return TCL_ERROR;
    int n = atoi(argv[1]) ? 1 : 0;
    ui->app.bahasa = n;

    struct penyusun p;
    ps_awal(&p);
    ps_tambah(&p, ".atas.jeda configure -text {%s};",
              ui->jeda ? T_lanjut[n] : T_jeda[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.cari.c configure -text {%s};", T_sistem[n]);
    /* Tombol ini dulu tidak pernah diperbarui: setelah menekan EN ia tetap
     * bertuliskan "Akhiri tugas" di sebelah "Show system processes". */
    ps_tambah(&p, ".batang.isi.tumpuk.proses.cari.akhir configure -text {%s};", T_akhiri[n]);
    ps_tambah(&p, "set ::teks_petunjuk {%s}; kabatask_petunjuk;", T_cari[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t heading #0 -text {%s}; .batang.isi.tumpuk.proses.bingkai.t heading pid -text {%s};", T_kol_nama[n], T_kol_pid[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t heading user -text {%s}; .batang.isi.tumpuk.proses.bingkai.t heading status -text {%s};",
              T_kol_user[n], T_kol_status[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t heading cpu -text {%s}; .batang.isi.tumpuk.proses.bingkai.t heading mem -text {%s};",
              T_kol_cpu[n], T_kol_mem[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.bingkai.t heading thread -text {%s};", T_kol_thread[n]);
    ps_tambah(&p, ".batang.sisi.dalam.proses.t configure -text {%s};", T_judul[n]);
    ps_tambah(&p, ".batang.sisi.dalam.kinerja.t configure -text {%s};", T_kinerja[n]);
    ps_tambah(&p, ".batang.sisi.dalam.tentang.t configure -text {%s};", T_tentang[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.j configure -text {%s};", T_kinerja[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.kartu.cpu.j configure -text {%s};", T_kartu_cpu[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.kartu.mem.j configure -text {%s};", T_kartu_mem[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.kartu.disk.j configure -text {%s};", T_kartu_disk[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.proses.kartu.net.j configure -text {%s};", T_kartu_net[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.tentang.versi configure -text {%s %s};",
              n ? "version" : "versi", PK_VERSI_TEKS);
    ps_tambah(&p, ".batang.isi.tumpuk.tentang.kredit configure -text {%s};", T_kredit[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.tentang.ai configure -text {%s};", T_ai[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.tentang.lisensi configure -text {%s};", T_lisensi[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.tentang.donasi configure -text {%s};", T_donasi[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kanan.catatan configure -text {%s};",
              T_60detik[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kanan.kotak.kiri configure -text {%s};",
              T_persen[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kanan.stat.pemakaian.l configure -text {%s};",
              T_pemakaian[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kanan.stat.kecepatan.l configure -text {%s};",
              T_kecepatan[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kanan.stat.proses.l configure -text {%s};",
              T_proses_lbl[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kanan.stat.thread.l configure -text {%s};",
              T_thread_lbl[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kanan.stat.inti.l configure -text {%s};",
              T_inti_lbl[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kanan.stat.logis.l configure -text {%s};",
              T_logis_lbl[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kanan.stat.uptime.l configure -text {%s};",
              T_uptime_lbl[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kanan.stat.cache.l configure -text {%s};",
              T_cache_lbl[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kiri.mem.j configure -text {%s};",
              T_kartu_mem[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kiri.disk.j configure -text {%s};",
              T_kartu_disk[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kiri.net.j configure -text {%s};",
              T_kartu_net[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kiri.cpu.j configure -text {%s};",
              T_kartu_cpu[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kiri.gpu.j configure -text {%s};",
              T_gpu[n]);
    ps_tambah(&p, ".batang.isi.tumpuk.kinerja.badan.kiri.gpu.k configure -text {%s};",
              T_tidak_tersedia[n]);
    ps_jalan(ui->interp, &p);
    /* halaman Kinerja digambar ulang supaya label statistik, judul, dan satuan
     * (MB/dtk vs MB/s) ikut berganti bahasa tanpa perlu pindah halaman. */
    gambar_kinerja(ui);
    gambar(ui);
    return TCL_OK;
}

/* --- hidup & mati ------------------------------------------------------ */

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
    ui->halaman = 0;
    pk_read_cpuinfo(&ui->cpuinfo);

    Tcl_CreateCommand(interp, "kabatask_pause", cmd_pause, ui, NULL);
    Tcl_CreateCommand(interp, "kabatask_sistem", cmd_sistem, ui, NULL);
    Tcl_CreateCommand(interp, "kabatask_setbhs", cmd_bahasa, ui, NULL);
    Tcl_CreateCommand(interp, "kabatask_kinerja", cmd_kinerja, ui, NULL);
    Tcl_CreateCommand(interp, "kabatask_sorot", cmd_sorot, ui, NULL);
    Tcl_CreateCommand(interp, "kabatask_pilihan", cmd_pilihan, ui, NULL);
    Tcl_CreateCommand(interp, "kabatask_akhirkan", cmd_akhirkan, ui, NULL);
    Tcl_CreateCommand(interp, "kabatask_saring", cmd_saring, ui, NULL);
    Tcl_CreateCommand(interp, "kabatask_halaman", cmd_halaman, ui, NULL);
    Tcl_CreateCommand(interp, "kabatask_buka", cmd_buka, ui, NULL);
    Tcl_CreateCommand(interp, "kabatask_info_mem", cmd_info_mem, ui, NULL);

    pasang_gaya(interp);

    /* Galat Tcl jangan berubah menjadi dialog.
     *
     * Secara bawaan Tk memunculkan kotak "Application Error" untuk setiap galat
     * latar (mis. callback trace yang salah jumlah argumen), dan kotak itu
     * MEMBEKUKAN aplikasi sampai diklik. Satu salah ketik di skrip Tcl tidak
     * boleh membuat task manager tidak bisa dipakai. Karena itu galat
     * dilaporkan ke bilah status, bukan ke dialog — sama seperti pesan lain di
     * panel ini. */
    Tcl_CreateCommand(interp, "bgerror", cmd_bgerror, ui, NULL);

    bangun(ui);
    tampilkan_halaman(ui, 0, 0);
    /* Kunci kotak cari ke fungsi penyaring.
     *
     * Dulu hanya <KeyRelease>. Dua akibatnya:
     *   1. mengetik dengan HURUF BESAR (Shift) tidak menyaring, karena event
     *      KeyRelease untuk Shift dilepas lebih dulu;
     *   2. klik kanan → Tempel, hapus lewat menu, dan XTEST (uji otomatis)
     *      tidak memicu KeyRelease sama sekali.
     * Variabel ::cari kini dipantau langsung, jadi apa pun cara isinya berubah,
     * tabel ikut menyaring. KeyRelease dibuang supaya tidak menyaring dua kali. */
    tk_wajib(interp,
             /* HANYA kabatask_saring. kabatask_petunjuk TIDAK dipanggil di sini:
              * saat trace berjalan, widget entry belum disegarkan Tk, sehingga
              * keadaan "ada isi / tidak" belum bisa dipercaya. Petunjuk
              * diselaraskan di gambar(), sesudah penyaringan selesai. */
             "trace add variable ::cari write {kabatask_saring};");
    tk_wajib(interp,
             /* Widget dikosongkan juga: karena Tk mengirim trace lebih dulu,
              * menghapus isi widget SESUDAH set adalah urutan yang benar. */
             "bind .batang.isi.tumpuk.proses.cari.e <Escape> "
             "{.batang.isi.tumpuk.proses.cari.e delete 0 end; set ::cari {}; "
             "kabatask_petunjuk};");

    /* versi di halaman Tentang */
    char skrip[256];
    snprintf(skrip, sizeof skrip, ".batang.isi.tumpuk.tentang.versi configure -text {%s %s};",
             ui->app.bahasa ? "version" : "versi", PK_VERSI_TEKS);
    tk_jalan(interp, skrip, NULL, 0);

    *keluar = ui;
}

void pk_ui_bebas(struct pk_ui *ui)
{
    free(ui);
}
