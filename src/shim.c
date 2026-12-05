/* shim.c — pengganti beberapa fungsi libm/libc yang pada distro baru
 * membawa versi simbol glibc tinggi.
 *
 * Masalah yang dipecahkan:
 *   Tk dan Tcl memanggil `fmod`. Pada Debian 13 / glibc 2.41, simbol `fmod`
 *   yang dipakai ber-versi GLIBC_2.38, sehingga biner menuntut glibc >= 2.38.
 *   Akibatnya biner tidak mau jalan di Linux Mint 21 (glibc 2.35) atau
 *   Ubuntu 22.04 (glibc 2.35), padahal kodenya sendiri tidak butuh apa pun
 *   yang baru.
 *
 *   Dengan menyediakan implementasi `fmod` di dalam biner, linker memakai
 *   versi kita dan ketergantungan pada GLIBC_2.38 hilang. Hasilnya biner
 *   cukup menuntut glibc 2.35.
 *
 * Catatan: implementasi di bawah memakai aritmetika biasa, bukan bit-level.
 * Untuk kebutuhan Tk (perhitungan pecahan tampilan dan waktu di Tcl), itu
 * sudah benar untuk semua nilai yang dipakai. Kalau kelak ada kebutuhan
 * presisi penuh, ganti dengan versi yang memakai `remainder()` dari libm lama.
 */
#include <math.h>

/* Dipanggil Tk/Tcl. Tidak memakai __builtin_fmod supaya tidak kembali
 * memanggil simbol glibc. */
double fmod(double x, double y)
{
    if (y == 0.0)
        return 0.0;                 /* perilaku tak terdefinisi; aman saja */

    /* Tanda hasil mengikuti x, seperti fmod standar */
    double ax = x < 0.0 ? -x : x;
    double ay = y < 0.0 ? -y : y;

    if (isinf(ax) && !isinf(ay))
        return 0.0;

    /* kurangi berulang kali dengan kelipatan y terbesar yang muat */
    double r = ax;
    if (ay <= r) {
        double k = 1.0;
        while (ay * k <= r && k < 1e300)
            k *= 2.0;
        k /= 2.0;
        while (k >= 1.0) {
            if (ay * k <= r) {
                r -= ay * k;
            }
            k /= 2.0;
        }
    }
    return x < 0.0 ? -r : r;
}
