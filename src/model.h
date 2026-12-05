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

struct pk_grup {
    char nama[PK_NAME_MAX];
    enum pk_kategori kategori;
    int jumlah;                       /* jumlah proses dalam grup */
    double cpu;                       /* jumlah CPU % */
    unsigned long long mem;           /* jumlah PSS (atau RSS bila PSS 0) */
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
};

/* Satu detak: baca sistem + proses, hitung CPU %, kelompokkan.
 * Mengembalikan jumlah proses, atau -1 kalau /proc tidak terbaca. */
int pk_detak(struct pk_app *app);

/* Nama yang dipakai untuk pengelompokan (diisi pk_detak). */
void pk_kategori_default(struct pk_proc *p);

#endif /* KABATASK_MODEL_H */
