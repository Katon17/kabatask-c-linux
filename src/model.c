/* model.c — detak aplikasi: sampel, hitung CPU %, kelompokkan.
 *
 * Semua logika di sini bebas GUI sehingga bisa diuji tanpa X server.
 */
#define _POSIX_C_SOURCE 200809L
#include "model.h"

/* didefinisikan di bawah, dipakai juga oleh pk_hitung_ulang_mem */
void pk_simpan_pss(struct pk_app *app);

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static double sekarang(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

/* Proses sistem: kernel thread (PPID 0 atau 2), uid root, atau nama khas. */
static int termasuk_sistem(const struct pk_proc *p)
{
    static const char *nama_sistem[] = {
        "systemd", "kthreadd", "kworker", "ksoftirqd", "migration", "rcu_",
        "watchdog", "kswapd", "kcompactd", "irq/", "dbus-daemon", "dbus-broker",
        "polkitd", "udisksd", "upowerd", "cron", "rsyslogd", "NetworkManager",
        "wpa_supplicant", "ModemManager", "avahi-daemon", "accounts-daemon",
        "colord", "lightdm", "sddm", "gdm", "Xorg", "Xwayland", "cupsd",
        "thermald", "irqbalance", "snapd", "packagekitd", "fwupd", "bluetoothd",
        "switcheroo-control", "rtkit-daemon", "systemd-", NULL,
    };
    if (p->pid <= 2)
        return 1;
    if (p->ppid == 2 || p->ppid == 0)
        return 1;
    for (int i = 0; nama_sistem[i]; i++)
        if (strncmp(p->name, nama_sistem[i], strlen(nama_sistem[i])) == 0)
            return 1;
    return 0;
}

void pk_kategori_default(struct pk_proc *p)
{
    /* dikosongkan: kategori dihitung saat pengelompokan */
    (void)p;
}

/* Cari indeks grup dengan nama+kategori tertentu, buat kalau belum ada. */
static int grup_untuk(struct pk_app *app, const char *nama,
                      enum pk_kategori kat, int indeks_proses)
{
    for (int i = 0; i < app->ngrup; i++) {
        if (app->grup[i].kategori == kat &&
            strncmp(app->grup[i].nama, nama, PK_NAME_MAX) == 0)
            return i;
    }
    if (app->ngrup >= PK_GRUP_MAKS)
        return -1;
    struct pk_grup *g = &app->grup[app->ngrup];
    memset(g, 0, sizeof *g);
    snprintf(g->nama, sizeof g->nama, "%s", nama);
    g->kategori = kat;
    g->pertama = indeks_proses;
    g->jumlah = 0;
    return app->ngrup++;
}

void pk_hitung_ulang_mem(struct pk_app *app)
{
    for (int g = 0; g < app->ngrup; g++) {
        app->grup[g].mem = 0;
        app->grup[g].mem_rss = 0;
    }
    for (int i = 0; i < app->nprocs; i++) {
        struct pk_proc *p = &app->procs[i];
        enum pk_kategori kat;
        const char *nama;
        if (p->pid == getpid()) {
            kat = PK_KAT_SENDIRI;
            nama = "KabaTask-C";
        } else if (termasuk_sistem(p)) {
            kat = PK_KAT_SISTEM;
            nama = p->name;
        } else {
            kat = PK_KAT_APLIKASI;
            nama = p->name;
        }
        for (int g = 0; g < app->ngrup; g++) {
            if (app->grup[g].kategori == kat &&
                strncmp(app->grup[g].nama, nama, PK_NAME_MAX) == 0) {
                app->grup[g].mem += p->pss ? p->pss : p->rss;
                app->grup[g].mem_rss += p->rss;
                break;
            }
        }
    }

    /* rekap untuk bilah status */
    app->n_pss_dibaca = 0;
    app->pss_semua = 0;
    app->rss_semua = 0;
    for (int i = 0; i < app->nprocs; i++) {
        if (app->procs[i].pss) {
            app->n_pss_dibaca++;
            app->pss_semua += app->procs[i].pss;
        }
        app->rss_semua += app->procs[i].rss;
    }

    /* PSS hasil pembacaan penuh HARUS ikut disimpan: pk_detak berikutnya hanya
     * membaca sebagian proses (anggaran per detak), dan tanpa simpanan ini
     * proses yang tidak kebagian kembali ber-pss = 0 — kolom memori lalu
     * melompat dari PSS ke RSS (7,5M -> 14,5M). */
    pk_simpan_pss(app);
}

/* Urutkan grup menurun berdasarkan CPU */
static void urutkan_grup(struct pk_app *app)
{
    for (int i = 1; i < app->ngrup; i++) {
        struct pk_grup kunci = app->grup[i];
        int j = i - 1;
        while (j >= 0 && app->grup[j].cpu < kunci.cpu) {
            app->grup[j + 1] = app->grup[j];
            j--;
        }
        app->grup[j + 1] = kunci;
    }
}

int pk_detak(struct pk_app *app)
{
    double kini = sekarang();
    double dt = app->waktu_sebelumnya > 0.0
                    ? kini - app->waktu_sebelumnya
                    : 0.0;

    /* --- baca sistem dulu supaya ncpu & mem_total tersedia --- */
    struct pk_system sys;
    if (pk_read_system(&sys) != 0)
        return -1;

    /* --- CPU sistem --- */
    static struct pk_iosys io_lalu;
    static int ada_io = 0;
    struct pk_iosys io;
    pk_read_iosys(&io);

    static struct pk_system sys_lalu;
    static int ada_lalu = 0;
    /* Jangan hitung % CPU kalau jarak dua sampel terlalu pendek: satu-dua jiffy
     * saja menghasilkan angka palsu (0 %, 50 %, 100 %) yang lalu mengotori
     * grafik 60 detik. Pada detak normal (1000 ms) syarat ini selalu terpenuhi. */
    if (ada_lalu && dt >= 0.2) {
        app->cpu_sistem = pk_system_cpu_pct(sys_lalu.cpu_total, sys_lalu.cpu_idle,
                                            sys.cpu_total, sys.cpu_idle);
        if (ada_io) {
            /* Nama db/dt_lalu dipakai — dulu variabel lokal ini bernama "dt" dan
             * MENUTUPI selang waktu dt di atas, sehingga pembagi menjadi 0 dan
             * "Waktu aktif" tampil -nan%. */
            unsigned long long db = io.disk_sector_baca >= io_lalu.disk_sector_baca
                                        ? io.disk_sector_baca - io_lalu.disk_sector_baca : 0;
            unsigned long long dt_lalu = io.disk_sector_tulis >= io_lalu.disk_sector_tulis
                                        ? io.disk_sector_tulis - io_lalu.disk_sector_tulis : 0;
            unsigned long long rx = io.net_rx >= io_lalu.net_rx
                                        ? io.net_rx - io_lalu.net_rx : 0;
            unsigned long long tx = io.net_tx >= io_lalu.net_tx
                                        ? io.net_tx - io_lalu.net_tx : 0;
            /* detak 1 detik → sektor*512 bita = B/detik */
            app->disk_mb_s = (double)(db + dt_lalu) * 512.0 / 1048576.0;
            /* Waktu aktif = berapa persen selang ini disk benar-benar sibuk.
             * Dihitung dari selisih io_ticks (milidetik), bukan dari total
             * sejak boot: total sejak boot selalu mendekati 100 % dan tidak
             * menjelaskan apa pun. */
            unsigned long long ms = io.disk_ms_aktif >= io_lalu.disk_ms_aktif
                                        ? io.disk_ms_aktif - io_lalu.disk_ms_aktif
                                        : 0;
            app->disk_aktif_pct = ms / (dt * 1000.0) * 100.0;
            if (app->disk_aktif_pct > 100.0)
                app->disk_aktif_pct = 100.0;
            app->net_kb_s = (double)(rx + tx) / 1024.0;
        }
    }
    app->iosys = io;                    /* simpan yang mentah untuk halaman Disk */
    if (!(ada_lalu && dt >= 0.2))
        app->disk_aktif_pct = 0.0;      /* belum ada pembanding: jangan NaN */
    io_lalu = io;
    ada_io = 1;
    sys_lalu = sys;
    ada_lalu = 1;

    /* --- baca proses --- */
    int n = pk_scan(app->procs, PK_MAX_PROSES, &sys);
    if (n < 0)
        return -1;
    app->nprocs = n;
    app->sys = sys;

    /* --- kembalikan PSS yang sudah dibaca pada detak sebelumnya ---
     *
     * pk_scan hanya membaca ulang sebagian proses (anggaran PSS per detak).
     * Proses yang tidak kebagian akan ber-pss = 0, dan tanpa langkah ini kolom
     * memorinya berkedip: PSS pada satu detak, RSS pada detak berikutnya.
     * Kunci (pid, start) mencegah PID daur ulang mewarisi angka proses lain. */
    for (int i = 0; i < n; i++) {
        if (app->procs[i].pss)
            continue;
        for (int j = 0; j < app->npss_lalu; j++) {
            if (app->pss_lalu[j].pid == app->procs[i].pid &&
                app->pss_lalu[j].start == app->procs[i].start) {
                app->procs[i].pss = app->pss_lalu[j].pss;
                break;
            }
        }
    }

    /* --- hitung CPU % per proses dari selisih tick --- */
    if (dt > 0.0 && app->nsebelumnya > 0) {
        for (int i = 0; i < n; i++) {
            struct pk_proc *p = &app->procs[i];
            for (int j = 0; j < app->nsebelumnya; j++) {
                struct pk_cuplik *s = &app->sebelumnya[j];
                if (s->pid == p->pid && s->start == p->start) {
                    unsigned long long d = (p->utime + p->stime) - s->ticks;
                    p->cpu = pk_cpu_pct(d, dt, sys.ncpu);
                    break;
                }
            }
            p->mem_pct = sys.mem_total_kb > 0
                             ? (double)p->rss / ((double)sys.mem_total_kb * 1024.0) * 100.0
                             : 0.0;
        }
    }

    /* --- simpan sampel untuk tick berikutnya --- */
    for (int i = 0; i < n; i++) {
        app->sebelumnya[i].pid = app->procs[i].pid;
        app->sebelumnya[i].start = app->procs[i].start;
        app->sebelumnya[i].ticks = app->procs[i].utime + app->procs[i].stime;
    }
    app->nsebelumnya = n;
    app->waktu_sebelumnya = kini;

    /* --- ukur diri sendiri + rekap RSS/PSS --- */
    app->n_pss_dibaca = 0;
    app->rss_semua = 0;
    app->pss_semua = 0;
    for (int i = 0; i < n; i++) {
        if (app->procs[i].pss) {
            app->n_pss_dibaca++;
            app->pss_semua += app->procs[i].pss;
        }
        app->rss_semua += app->procs[i].rss;
        if (app->procs[i].pid == getpid()) {
            app->cpu_diri = app->procs[i].cpu;
            app->rss_diri = app->procs[i].rss;
            app->pss_diri = app->procs[i].pss;
        }
    }

    /* --- kelompokkan --- */
    app->ngrup = 0;
    for (int i = 0; i < n; i++) {
        struct pk_proc *p = &app->procs[i];
        enum pk_kategori kat;
        const char *nama;

        if (p->pid == getpid()) {
            kat = PK_KAT_SENDIRI;
            nama = "KabaTask-C";
        } else if (termasuk_sistem(p)) {
            kat = PK_KAT_SISTEM;
            nama = p->name;
        } else {
            kat = PK_KAT_APLIKASI;
            nama = p->name;
        }

        /* proses milik root yang bukan sistem inti dianggap latar belakang */
        if (kat == PK_KAT_SISTEM)
            kat = PK_KAT_SISTEM;

        int gi = grup_untuk(app, nama, kat, i);
        if (gi < 0)
            continue;
        struct pk_grup *g = &app->grup[gi];
        if (g->jumlah == 0)
            g->pertama = i;         /* proses pertama dalam grup ini */
        else if (g->jumlah == 1)
            g->pertama = -1;        /* lebih dari satu proses */
        g->jumlah++;
        g->cpu += p->cpu;
        g->mem += p->pss ? p->pss : p->rss;
        g->mem_rss += p->rss;
    }

    urutkan_grup(app);

    /* --- simpan PSS untuk detak berikutnya --- */
    pk_simpan_pss(app);
    return n;
}

/* pk_simpan_pss — catat PSS yang sudah diketahui, untuk dipakai detak berikut.
 *
 * Pemanggilnya dua: pk_detak (sesudah pk_scan membaca sebagian proses) dan
 * pk_hitung_ulang_mem (sesudah pembacaan penuh, mis. saat kepala kolom Memori
 * diklik). Dulu penyimpanan ini hanya ada di pk_detak, sehingga PSS hasil
 * pembacaan penuh hilang pada detak berikutnya: proses yang tidak kebagian
 * anggaran kembali ber-pss = 0 dan kolom memori melompat dari PSS ke RSS.
 * Uji antarmuka menangkapnya (7,5M -> 14,5M -> 7,5M).
 *
 * Kunci (pid, start) mencegah PID daur ulang mewarisi angka proses lain. */
void pk_simpan_pss(struct pk_app *app)
{
    app->npss_lalu = 0;
    for (int i = 0; i < app->nprocs && app->npss_lalu < PK_MAX_PROSES; i++) {
        if (!app->procs[i].pss)
            continue;
        struct pk_pss_simpan *s2 = &app->pss_lalu[app->npss_lalu++];
        s2->pid = app->procs[i].pid;
        s2->start = app->procs[i].start;
        s2->pss = app->procs[i].pss;
    }
}
