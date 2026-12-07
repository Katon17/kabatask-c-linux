/* ikon.c — memilih ikon aplikasi untuk tiap baris tabel proses.
 *
 * Masalahnya: dari /proc kita hanya tahu nama proses ("firefox-bin",
 * "code", "xfce4-panel"), bukan aplikasinya. Menebak ikon dari nama akan
 * menghasilkan banyak tebakan salah, dan prinsip panel ini adalah tidak
 * menampilkan angka/gambar yang tidak bisa dipertanggungjawabkan.
 *
 * Jadi ikon dicari dari sumber yang memang menyatakannya: berkas .desktop
 * milik aplikasi (yang dipasang paketnya di /usr/share/applications). Setiap
 * .desktop menyebut Exec= dan Icon=; Exec dipakai untuk mencocokkan nama
 * proses, Icon dipakai mengambil gambarnya.
 *
 * Hasil pencarian disimpan (cache) karena tabel digambar ulang tiap detak:
 * membaca ratusan .desktop pada setiap detak akan memboroskan CPU — hal yang
 * paling tidak diinginkan dari sebuah pemantau proses.
 */
#define _POSIX_C_SOURCE 200809L
#include "ikon.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#define IKON_CACHE_MAKS 512
#define IKON_JALUR_MAKS 512

struct ikon_entri {
    char proses[IKON_NAMA_MAKS];      /* nama proses yang dicocokkan */
    char jalur[IKON_JALUR_MAKS];      /* jalur berkas gambar; kosong = tak ada */
};

/* Beberapa nama untuk SATU ikon. Aplikasi GTK/GNOME sering muncul di /proc
 * dengan nama yang bukan dari Exec= melainkan dari WM_CLASS ("nautilus"),
 * sementara .desktop-nya bernama "org.gnome.Nautilus.desktop" dan Exec-nya
 * lain lagi. Karena itu satu .desktop boleh mendaftarkan beberapa nama. */
#define IKON_ALIAS_MAKS 3

static struct ikon_entri cache[IKON_CACHE_MAKS];
static int cache_isi = 0;
static int sudah_pindai = 0;

/* Daftar pasangan "nama proses" -> "jalur ikon", dibangun sekali dari
 * /usr/share/applications. */
static struct ikon_entri peta[IKON_CACHE_MAKS];
static int peta_isi = 0;

/* Ikon untuk proses yang tidak punya .desktop (daemon, skrip, kernel thread).
 * Bukan tebakan "aplikasi apa ini", melainkan penanda netral: proses ini bukan
 * aplikasi desktop yang terdaftar. */
static char ikon_umum_jalur[IKON_JALUR_MAKS];

/* Folder tempat ikon biasanya dipasang, urut dari yang paling sering. */
/* Tinggi baris tabel 24 px, jadi ukuran 24 didahulukan: ikon 48 px akan
 * terpotong, ikon 16 px terlihat kecil dan kabur. */
static const char *folder_ikon[] = {
    "/usr/share/icons/hicolor/24x24/apps",
    "/usr/share/icons/hicolor/22x22/apps",
    "/usr/share/icons/hicolor/32x32/apps",
    "/usr/share/icons/hicolor/16x16/apps",
    "/usr/share/icons/hicolor/48x48/apps",
    "/usr/share/icons/Mint-Y/apps/24",
    "/usr/share/icons/Mint-Y/apps/32",
    "/usr/share/icons/Adwaita/24x24/apps",
    "/usr/share/icons/Adwaita/32x32/apps",
    "/usr/share/icons/gnome/24x24/apps",
    "/usr/share/pixmaps",
    "/usr/share/icons/hicolor/64x64/apps",
    "/usr/share/icons/hicolor/128x128/apps",
    NULL
};

/* nama dasar nama proses: buang jalur, buang akhiran yang lazim ditambahkan
 * pembungkus ("-bin", " -bin", ".bin"). Tidak membuang apa pun yang bisa
 * membuat dua aplikasi berbeda bertabrakan. */
static void dasar_nama(const char *masuk, char *keluar, size_t panjang)
{
    const char *miring = strrchr(masuk, '/');
    const char *nama = miring ? miring + 1 : masuk;
    size_t n = strlen(nama);
    if (n >= panjang)
        n = panjang - 1;
    memcpy(keluar, nama, n);
    keluar[n] = '\0';
    /* "firefox-bin" -> "firefox" */
    size_t p = strlen(keluar);
    if (p > 4 && strcmp(keluar + p - 4, "-bin") == 0)
        keluar[p - 4] = '\0';
}

/* Ambil satu nilai kunci dari berkas .desktop, hanya dari bagian [Desktop Entry].
 * Hasil 1 kalau ketemu. */
static int baca_kunci(FILE *f, const char *kunci, char *keluar, size_t panjang)
{
    char baris[1024];
    int di_entry = 0;
    rewind(f);
    while (fgets(baris, sizeof baris, f)) {
        /* buang akhir baris */
        size_t n = strlen(baris);
        while (n && (baris[n - 1] == '\n' || baris[n - 1] == '\r'))
            baris[--n] = '\0';
        if (baris[0] == '[') {
            di_entry = strncmp(baris, "[Desktop Entry]", 15) == 0;
            continue;
        }
        if (!di_entry || baris[0] == '#')
            continue;
        size_t lk = strlen(kunci);
        if (strncmp(baris, kunci, lk) != 0 || baris[lk] != '=')
            continue;
        const char *v = baris + lk + 1;
        while (*v == ' ' || *v == '\t')
            v++;
        snprintf(keluar, panjang, "%s", v);
        return 1;
    }
    return 0;
}

/* Baca beberapa kunci sekaligus dari satu berkas .desktop (satu kali buka). */
static int baca_kunci_wmclass(const char *jalur, char *keluar, size_t panjang)
{
    FILE *f = fopen(jalur, "r");
    if (!f)
        return 0;
    int ada = baca_kunci(f, "StartupWMClass", keluar, panjang);
    fclose(f);
    return ada;
}

/* Cari berkas gambar untuk nama ikon tertentu. Berkas boleh berekstensi
 * .png/.svg/.xpm. Hasil 1 kalau ketemu. */
static int cari_berkas_ikon(const char *nama, char *keluar, size_t panjang)
{
    if (!nama || !*nama)
        return 0;
    /* Jalur absolut langsung dipakai kalau ada — TAPI tetap hanya .png.
     * Sebagian .desktop di Debian/Ubuntu menulis Icon=/usr/share/pixmaps/
     * python3.13.xpm (jalur absolut ke XPM); kalau diloloskan, Tk gagal
     * memuatnya dan baris kehilangan gambar. */
    if (nama[0] == '/') {
        size_t ln = strlen(nama);
        int png = ln > 4 && strcmp(nama + ln - 4, ".png") == 0;
        if (png && access(nama, R_OK) == 0) {
            snprintf(keluar, panjang, "%s", nama);
            return 1;
        }
        return 0;
    }
    /* Nama ikon boleh menyebut ekstensi atau tidak.
     *
     * HANYA .png. Tk 8.6 bisa membaca PNG lewat "photo image"; SVG tidak
     * (butuh paket img::tkimg). XPM dulu dicoba sebagai cadangan — ternyata
     * Tk di Mint 22.3 menolak banyak .xpm lama ("couldn't recognize data in
     * image file"), sehingga baris proses kehilangan gambarnya padahal
     * ikon_cari() melaporkan "ketemu". Lebih baik melaporkan tidak ada
     * (lalu memakai ikon netral) daripada mengembalikan berkas yang pasti
     * gagal dimuat. */
    const char *ekstensi[] = { ".png", NULL };
    for (int f = 0; folder_ikon[f]; f++) {
        for (int e = 0; ekstensi[e]; e++) {
            /* jangan menambahkan ekstensi dua kali */
            size_t ln = strlen(nama), le = strlen(ekstensi[e]);
            if (ln > le && strcmp(nama + ln - le, ekstensi[e]) == 0) {
                snprintf(keluar, panjang, "%s/%s", folder_ikon[f], nama);
            } else {
                snprintf(keluar, panjang, "%s/%s%s", folder_ikon[f], nama,
                         ekstensi[e]);
            }
            if (access(keluar, R_OK) == 0)
                return 1;
        }
    }
    return 0;
}

/* Buang argumen tambahan dari Exec: "code --unity-launch %F" -> "code". */
static void exec_jadi_nama(const char *exec, char *keluar, size_t panjang)
{
    while (*exec == ' ' || *exec == '\t')
        exec++;
    /* lewati pembungkus env: "env FOO=1 gimp" */
    if (strncmp(exec, "env ", 4) == 0)
        exec += 4;
    size_t n = 0;
    while (exec[n] && exec[n] != ' ' && exec[n] != '\t' && n < panjang - 1) {
        keluar[n] = exec[n];
        n++;
    }
    keluar[n] = '\0';
    /* hanya nama dasar: "/usr/bin/code" -> "code" */
    char dasar[IKON_NAMA_MAKS];
    dasar_nama(keluar, dasar, sizeof dasar);
    snprintf(keluar, panjang, "%s", dasar);
}

static void bangun_peta(void)
{
    if (sudah_pindai)
        return;
    sudah_pindai = 1;

    DIR *d = opendir("/usr/share/applications");
    if (!d)
        return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && peta_isi < IKON_CACHE_MAKS) {
        size_t n = strlen(de->d_name);
        if (n < 9 || strcmp(de->d_name + n - 8, ".desktop") != 0)
            continue;
        char jalur[IKON_JALUR_MAKS];
        snprintf(jalur, sizeof jalur, "/usr/share/applications/%s", de->d_name);

        FILE *f = fopen(jalur, "r");
        if (!f)
            continue;
        char exec[512] = "", ikon[256] = "";
        int ada_exec = baca_kunci(f, "Exec", exec, sizeof exec);
        int ada_ikon = baca_kunci(f, "Icon", ikon, sizeof ikon);
        fclose(f);
        if (!ada_exec || !ada_ikon)
            continue;

        char gambar[IKON_JALUR_MAKS];
        if (!cari_berkas_ikon(ikon, gambar, sizeof gambar))
            continue;

        /* Kumpulkan nama-nama yang mungkin muncul di /proc. */
        char alias[IKON_ALIAS_MAKS][IKON_NAMA_MAKS];
        int nalias = 0;

        char nama_exec[IKON_NAMA_MAKS];
        exec_jadi_nama(exec, nama_exec, sizeof nama_exec);
        if (nama_exec[0])
            snprintf(alias[nalias++], IKON_NAMA_MAKS, "%s", nama_exec);

        char wmclass[128] = "";
        if (nalias < IKON_ALIAS_MAKS && baca_kunci_wmclass(jalur, wmclass, sizeof wmclass)) {
            char dasar_wm[IKON_NAMA_MAKS];
            dasar_nama(wmclass, dasar_wm, sizeof dasar_wm);
            int ada = 0;
            for (int i = 0; i < nalias; i++)
                if (strcasecmp(alias[i], dasar_wm) == 0)
                    ada = 1;
            if (!ada && dasar_wm[0])
                snprintf(alias[nalias++], IKON_NAMA_MAKS, "%s", dasar_wm);
        }

        /* nama berkas tanpa ".desktop", dan bagian terakhir setelah titik:
         * "org.gnome.Nautilus" -> "nautilus" */
        if (nalias < IKON_ALIAS_MAKS) {
            char batang[IKON_NAMA_MAKS];
            snprintf(batang, sizeof batang, "%s", de->d_name);
            char *titik = strrchr(batang, '.');
            if (titik)
                *titik = '\0';
            const char *akhir = strrchr(batang, '.');
            if (akhir && akhir[1])
                snprintf(alias[nalias++], IKON_NAMA_MAKS, "%s", akhir + 1);
        }

        for (int a = 0; a < nalias && peta_isi < IKON_CACHE_MAKS; a++) {
            if (!alias[a][0])
                continue;
            int ada = 0;
            for (int i = 0; i < peta_isi; i++)
                if (strcasecmp(peta[i].proses, alias[a]) == 0) {
                    ada = 1;
                    break;
                }
            if (ada)
                continue;                 /* yang pertama menang */
            snprintf(peta[peta_isi].proses, sizeof peta[peta_isi].proses, "%.63s",
                     alias[a]);
            snprintf(peta[peta_isi].jalur, sizeof peta[peta_isi].jalur, "%s",
                     gambar);
            peta_isi++;
        }
    }
    closedir(d);
}

/* Cari di cache dulu; hasil negatif juga disimpan supaya tidak memindai
 * berulang kali untuk proses yang memang tidak punya ikon. */
static struct ikon_entri *entri_untuk(const char *nama_proses)
{
    for (int i = 0; i < cache_isi; i++)
        if (strcmp(cache[i].proses, nama_proses) == 0)
            return &cache[i];
    if (cache_isi >= IKON_CACHE_MAKS)
        return NULL;

    struct ikon_entri *e = &cache[cache_isi++];
    memset(e, 0, sizeof *e);
    snprintf(e->proses, sizeof e->proses, "%s", nama_proses);

    bangun_peta();
    char dasar[IKON_NAMA_MAKS];
    dasar_nama(nama_proses, dasar, sizeof dasar);
    for (int i = 0; i < peta_isi; i++) {
        if (strcasecmp(peta[i].proses, dasar) == 0) {
            snprintf(e->jalur, sizeof e->jalur, "%s", peta[i].jalur);
            break;
        }
    }
    return e;
}

void ikon_set_umum(const char *jalur)
{
    snprintf(ikon_umum_jalur, sizeof ikon_umum_jalur, "%s", jalur ? jalur : "");
}

const char *ikon_umum(void)
{
    return ikon_umum_jalur[0] ? ikon_umum_jalur : NULL;
}

const char *ikon_cari(const char *nama_proses)
{
    if (!nama_proses || !*nama_proses)
        return NULL;
    struct ikon_entri *e = entri_untuk(nama_proses);
    if (!e || !e->jalur[0])
        return NULL;
    /* Jaring pengaman: berkas bisa saja hilang setelah peta dibangun
     * (paket dicopot, tema ikon diganti). Jangan mengembalikan jalur yang
     * tidak bisa dibaca — baris akan kehilangan gambar tanpa sebab jelas. */
    if (access(e->jalur, R_OK) != 0)
        return NULL;
    return e->jalur;
}

/* Dipakai uji: berapa pasangan proses->ikon yang ditemukan di mesin ini. */
int ikon_jumlah_peta(void)
{
    bangun_peta();
    return peta_isi;
}

void ikon_lupakan(void)
{
    cache_isi = 0;
    peta_isi = 0;
    sudah_pindai = 0;
}
