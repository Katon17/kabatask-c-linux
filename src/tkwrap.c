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
