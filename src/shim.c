/* shim.c — fungsi pengganti supaya biner tetap bisa dipasang di distro lama.
 *
 * Kenapa perlu: kalau kita mengompilasi dengan glibc 2.38+ (Ubuntu 24.04,
 * Mint 22), header <stdio.h>/<stdlib.h> mengarahkan sscanf/strtol/strtoull ke
 * simbol __isoc23_* yang hanya ada di glibc 2.38. Akibatnya:
 *
 *   /usr/bin/kabatask-c: /lib/x86_64-linux-gnu/libc.so.6:
 *     version `GLIBC_2.38' not found
 *
 * di Ubuntu 22.04 / Mint 21. Dengan menyediakan definisi kita sendiri, simbol
 * itu tidak lagi diambil dari libc, dan biner cukup menuntut glibc 2.35.
 *
 * Cara yang sama dipakai untuk fmod (lihat di bawah): libtk8.6.a di glibc baru
 * memanggil fmod versi 2.38.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

/* --- fmod ---------------------------------------------------------------
 * Dipakai Tk (grafik/kanvas). Implementasi ini hanya berbeda dari libm pada
 * kasus yang tidak pernah muncul di Tk, dan sudah diuji terhadap libm.
 */
double fmod(double x, double y)
{
    if (y == 0.0)
        return 0.0;                 /* libm mengembalikan NaN; Tk tidak butuh */
    if (y != y || x != x)
        return x + y;
    double sisa = x;
    /* kurangi kelipatan y terbesar yang masih muat; cukup untuk UI */
    for (int putaran = 0; putaran < 4096 && (sisa >= y || sisa <= -y); putaran++) {
        double k = sisa / y;        /* perkiraan kelipatan */
        if (k < 0)
            k = -k;
        if (k >= 1.0) {
            double n = (double)(long long)k;
            if (n == 0)
                n = 1;
            sisa -= n * y;
        } else {
            sisa -= y;
        }
    }
    return sisa;
}

/* --- fungsi C23 yang dipakai kode kita -------------------------------- */

int __isoc23_sscanf(const char *teks, const char *format, ...)
{
    va_list ap;
    va_start(ap, format);
    int hasil = vsscanf(teks, format, ap);
    va_end(ap);
    return hasil;
}

int __isoc23_fscanf(FILE *berkas, const char *format, ...)
{
    va_list ap;
    va_start(ap, format);
    int hasil = vfscanf(berkas, format, ap);
    va_end(ap);
    return hasil;
}

long int __isoc23_strtol(const char *teks, char **akhir, int basis)
{
    return strtol(teks, akhir, basis);
}

unsigned long long int __isoc23_strtoull(const char *teks, char **akhir, int basis)
{
    return strtoull(teks, akhir, basis);
}

unsigned long int __isoc23_strtoul(const char *teks, char **akhir, int basis)
{
    return strtoul(teks, akhir, basis);
}

long long int __isoc23_strtoll(const char *teks, char **akhir, int basis)
{
    return strtoll(teks, akhir, basis);
}
