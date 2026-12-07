/* model.h — pengelompokan proses dan status aplikasi.
 *
 * Menyimpan keadaan yang perlu diingat antar-tick: sampel sebelumnya (untuk
 * menghitung CPU %), daftar proses terkini, dan pengaturan tampilan.
 */
#ifndef KABATASK_MODEL_H
#define KABATASK_MODEL_H

#include "proc.h"

#define PK_GRUP_MAKS 512
#define PK_KATEGORI_MAKS 4

/* kategori untuk pengelompokan, sama dengan versi Python */
enum pk_kategori {
    PK_KAT_SENDIRI = 0,     /* KabaTask sendiri */
    PK_KAT_APLIKASI,        /* proses dengan jendela / aplikasi pengguna */
    PK_KAT_LATAR,           /* latar belakang */
    PK_KAT_SISTEM,          /* sistem / kernel thread */
};

/* satu sampel proses yang disimpan untuk menghitung delta CPU */
struct pk_cuplik {
    pid_t pid;
    unsigned long long start;
    unsigned long long ticks;
};

/* Simpanan PSS antar-detak.
 *
 * pk_read_proc selalu mengosongkan pss (0 = belum dibaca), dan pk_scan hanya
 * membaca ulang sebagian proses tiap detak. Tanpa simpanan ini, kolom memori
 * akan berkedip antara PSS dan RSS dari detak ke detak — angka yang bergerak
 * sendiri tanpa prosesnya berubah. Dengan simpanan, nilai yang sudah dibaca
 * tetap dipakai sampai dibaca ulang. Kunci: (pid, waktu mulai) supaya PID yang
 * didaur ulang tidak mewarisi PSS proses lain. */
struct pk_pss_simpan {
    pid_t pid;
    unsigned long long start;
    unsigned long long pss;
};

struct pk_grup {
    char nama[PK_NAME_MAX];
    enum pk_kategori kategori;
    int jumlah;                       /* jumlah proses dalam grup */
    double cpu;                       /* jumlah CPU % */
    /* Memori grup. Dua angka, bukan satu, karena keduanya menjawab pertanyaan
     * berbeda: `mem` (PSS) = RAM yang benar-benar dipakai grup ini setelah
     * halaman bersama dibagi, `mem_rss` = jumlah RSS mentah yang dilaporkan
     * kernel. Selisihnya besar untuk grup berisi banyak proses yang memakai
     * pustaka sama (chrome, XFCE, systemd-*). */
    unsigned long long mem;           /* jumlah PSS (atau RSS bila PSS 0) */
    unsigned long long mem_rss;       /* jumlah RSS mentah */
    int pertama;                      /* indeks proses di app->procs, -1 kalau banyak */
};

struct pk_app {
    /* --- data proses kali ini --- */
    struct pk_proc procs[PK_MAX_PROSES];
    int nprocs;
    struct pk_system sys;

    /* --- pengelompokan --- */
    struct pk_grup grup[PK_GRUP_MAKS];
    int ngrup;

    /* --- simpanan PSS antar-detak --- */
    struct pk_pss_simpan pss_lalu[PK_MAX_PROSES];
    int npss_lalu;

    /* --- sampel sebelumnya, untuk delta CPU --- */
    struct pk_cuplik sebelumnya[PK_MAX_PROSES];
    int nsebelumnya;
    double waktu_sebelumnya;          /* clock_gettime CLOCK_MONOTONIC, detik */

    /* --- pengaturan tampilan --- */
    int bahasa;                        /* 0 = id, 1 = en */
    int tampil_sistem;                 /* ikutkan proses milik root */
    char cari[64];                     /* filter nama */

    /* --- statistik diri sendiri --- */
    double cpu_sistem;                 /* % CPU seluruh mesin */
    double disk_mb_s;                  /* MB/detik (baca+tulis) */
    double net_kb_s;                   /* kB/detik (terima+kirim) */
    struct pk_iosys iosys;             /* angka mentah pembacaan terakhir */
    double disk_aktif_pct;             /* % waktu disk sibuk pada detak ini
                                        * (delta io_ticks / selang waktu) —
                                        * inilah "Waktu aktif" di halaman Disk */
    double cpu_diri;
    unsigned long long rss_diri;
    unsigned long long pss_diri;

    /* Berapa proses yang PSS-nya sudah pernah dibaca pada detak terakhir.
     * Dipakai UI untuk mengatakan dengan jujur bahwa sebagian angka masih
     * memakai RSS (mis. proses yang baru muncul atau milik pengguna lain). */
    int n_pss_dibaca;
    unsigned long long rss_semua;     /* jumlah RSS seluruh proses (bita) */
    unsigned long long pss_semua;     /* jumlah PSS yang terbaca (bita) */
};

/* Satu detak: baca sistem + proses, hitung CPU %, kelompokkan.
 * Mengembalikan jumlah proses, atau -1 kalau /proc tidak terbaca. */
int pk_detak(struct pk_app *app);

/* Hitung ulang jumlah memori tiap grup dari app->procs.
 *
 * Dipakai sesudah PSS dibaca ulang di luar detak (mis. kepala kolom Memori
 * diklik): pk_detak tidak dijalankan lagi, jadi tanpa ini tabel masih
 * menampilkan angka lama walaupun PSS-nya sudah baru. */
void pk_hitung_ulang_mem(struct pk_app *app);

/* Simpan PSS yang sudah diketahui ke simpanan antar-detak. Wajib dipanggil
 * sesudah pembacaan penuh (pk_pss_penuh), kalau tidak hasilnya hilang pada
 * detak berikut dan kolom memori berkedip PSS -> RSS. */
void pk_simpan_pss(struct pk_app *app);

/* Nama yang dipakai untuk pengelompokan (diisi pk_detak). */
void pk_kategori_default(struct pk_proc *p);

#endif /* KABATASK_MODEL_H */
