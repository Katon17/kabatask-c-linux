/* tk.c — pembungkus Tcl_Eval. */
#include "tkwrap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int tk_jalan(Tcl_Interp *interp, const char *skrip, char *buf, int buf_len)
{
    if (buf && buf_len > 0)
        buf[0] = '\0';
    int rc = Tcl_Eval(interp, skrip);
    if (rc != TCL_OK || (buf && buf_len > 0)) {
        const char *pesan = Tcl_GetStringResult(interp);
        if (buf && buf_len > 0)
            snprintf(buf, (size_t)buf_len, "%s", pesan ? pesan : "");
    }
    return rc == TCL_OK ? 0 : -1;
}

void tk_wajib(Tcl_Interp *interp, const char *skrip)
{
    char buf[512];
    if (tk_jalan(interp, skrip, buf, sizeof buf) != 0) {
        fprintf(stderr, "galat Tcl: %s\n  pada: %.120s\n", buf, skrip);
        exit(1);
    }
}

char *tk_susun(const char *potongan[], int jumlah)
{
    size_t total = 1;
    for (int i = 0; i < jumlah; i++)
        total += strlen(potongan[i]);
    char *hasil = malloc(total);
    if (!hasil)
        return NULL;
    hasil[0] = '\0';
    for (int i = 0; i < jumlah; i++)
        strcat(hasil, potongan[i]);
    return hasil;
}

const char *tk_aman(const char *teks, char *buf, int len)
{
    int j = 0;
    for (int i = 0; teks && teks[i] && j < len - 1; i++) {
        char c = teks[i];
        /* Baris baru DIPERTAHANKAN: di dalam kurung kurawal Tcl, "\n" sah dan
         * dibutuhkan (mis. keterangan berbaris dan isi kotak pesan). Dulu semua
         * karakter kendali diganti "_" sehingga teks berbaris menjadi satu baris
         * dengan garis bawah — itulah tulisan aneh di halaman GPU. */
        if (c == '\n') {
            buf[j++] = c;
            continue;
        }
        /* buang karakter kendali lain & kurung kurawal yang mengganggu Tcl */
        if ((unsigned char)c < 0x20 || c == '{' || c == '}' || c == '\\')
            c = '_';
        buf[j++] = c;
    }
    buf[j] = '\0';
    return buf;
}

/* tk_kutip — bungkus teks dengan kurung kurawal Tcl yang AMAN.
 *
 * tk_aman hanya membuang karakter berbahaya; fungsi ini yang membungkus, dan
 * membungkusnya dengan benar: kurung kurawal penutup di akhir teks akan
 * bergabung dengan penutup dari pembungkus sehingga Tcl mengeluh
 * "extra characters after close-brace". Karena tk_aman sudah mengganti kurung
 * kurawal dengan "_", kasus itu tidak terjadi — tetapi tetap diperiksa di sini
 * supaya tidak bergantung pada perilaku fungsi lain. */
const char *tk_kutip(const char *teks, char *buf, int len)
{
    if (!buf || len < 3)
        return buf;
    int j = 0;
    buf[j++] = '{';
    for (int i = 0; teks && teks[i] && j < len - 3; i++) {
        char c = teks[i];
        if (c == '\n')
            buf[j++] = c;
        else if ((unsigned char)c < 0x20 || c == '{' || c == '}' || c == '\\')
            buf[j++] = '_';
        else
            buf[j++] = c;
    }
    buf[j++] = '}';
    buf[j] = '\0';
    return buf;
}

/* -------------------------------------------------------------------------
 * Memilih folder pustaka skrip Tcl/Tk yang versinya cocok
 * ---------------------------------------------------------------------- */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* Ambil versi yang diminta sebuah berkas skrip, dari baris
 *   package require -exact Tcl  8.6.12
 *   package require -exact Tk   8.6.12
 * (spasi di antara nama dan versi bisa lebih dari satu).
 * Mengembalikan 1 kalau ketemu. */
int versi_diminta_berkas(const char *berkas, const char *paket,
                         char *keluar, int panjang)
{
    FILE *f = fopen(berkas, "r");
    if (!f)
        return 0;
    char baris[512];
    int ketemu = 0;
    while (!ketemu && fgets(baris, sizeof baris, f)) {
        if (!strstr(baris, "require") || !strstr(baris, "-exact"))
            continue;
        if (!strstr(baris, paket))
            continue;
        const char *p = strstr(baris, paket);
        if (!p)
            continue;
        p += strlen(paket);
        while (*p == ' ' || *p == '\t')
            p++;
        int n = 0;
        while ((*p >= '0' && *p <= '9') || *p == '.') {
            if (n < panjang - 1)
                keluar[n++] = *p;
            p++;
        }
        keluar[n] = '\0';
        ketemu = n > 0;
    }
    fclose(f);
    return ketemu;
}

const char *tk_cari_skrip(char yang_mana, char *versi_jalan, int panjang)
{
    /* Kandidat, dari yang paling mungkin sampai cadangan. */
    /* Urutannya penting, dan ini pelajaran dari kegagalan CI.
     *
     * Folder MILIK SISTEM didahulukan, bukan salinan bawaan paket. Alasannya:
     * skrip yang dibaca harus cocok dengan pustaka Tcl yang dilink. Di runner,
     * Tcl yang dilink 8.6.16 sementara /usr/share/tcltk dari 22.04 berisi skrip
     * 8.6.12 — jadi yang dicari adalah folder yang VERSINYA SAMA dengan yang
     * dilink. Kalau di urutan pertama ada salinan bawaan paket (8.6.12),
     * fungsi ini menyerah sebelum sempat melihat /usr/share/tcl8.6 yang berisi
     * 8.6.16 (paket libtcl8.6 24.04 memasang skripnya di sana).
     *
     * Salinan bawaan paket (/usr/lib/kabatask-c) tetap ada di daftar sebagai
     * cadangan terakhir: kalau tidak ada satu pun folder sistem yang cocok,
     * itulah yang dipakai — dan pesan galatnya menyebut kedua versi. */
    static const char *kandidat_tcl[] = {
        "/usr/share/tcltk/tcl8.6",
        "/usr/share/tcl8.6",
        "/usr/lib/tcl8.6",
        "/usr/local/share/tcltk/tcl8.6",
        "/usr/local/lib/tcl8.6",
        "/usr/lib/kabatask-c/tcl8.6",
        NULL
    };
    static const char *kandidat_tk[] = {
        "/usr/share/tcltk/tk8.6",
        "/usr/share/tk8.6",
        "/usr/lib/tk8.6",
        "/usr/local/share/tcltk/tk8.6",
        "/usr/local/lib/tk8.6",
        "/usr/lib/kabatask-c/tk8.6",
        NULL
    };
    const char *berkas = yang_mana == 'k' ? "tk.tcl" : "init.tcl";
    const char *paket = yang_mana == 'k' ? "Tk" : "Tcl";
    const char **kandidat = yang_mana == 'k' ? kandidat_tk : kandidat_tcl;

    /* Versi yang kita bawa. */
    int a = 0, b = 0, c = 0;
    Tcl_GetVersion(&a, &b, &c, NULL);
    char punya[32];
    snprintf(punya, sizeof punya, "%d.%d.%d", a, b, c);

    const char *pertama_ada = NULL;
    char versi_pertama[32] = "";
    for (int i = 0; kandidat[i]; i++) {
        char jalur[640];
        snprintf(jalur, sizeof jalur, "%s/%s", kandidat[i], berkas);
        if (access(jalur, R_OK) != 0)
            continue;
        char diminta[32] = "";
        if (!versi_diminta_berkas(jalur, paket, diminta, sizeof diminta)) {
            /* Berkas ada tetapi versinya tidak terbaca: anggap cocok, karena
             * mungkin formatnya lain di masa depan. */
            if (versi_jalan && panjang > 0)
                snprintf(versi_jalan, (size_t)panjang, "%s", punya);
            return kandidat[i];
        }
        if (strcmp(diminta, punya) == 0) {
            if (versi_jalan && panjang > 0)
                snprintf(versi_jalan, (size_t)panjang, "%s", diminta);
            return kandidat[i];
        }
        if (!pertama_ada) {
            pertama_ada = kandidat[i];
            snprintf(versi_pertama, sizeof versi_pertama, "%s", diminta);
        }
    }

    if (versi_jalan && panjang > 0) {
        if (pertama_ada)
            snprintf(versi_jalan, (size_t)panjang, "%s", versi_pertama);
        else
            versi_jalan[0] = '\0';
    }
    return NULL;                        /* tidak ada yang cocok */
}
