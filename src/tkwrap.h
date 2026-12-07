/* tk.h — pembungkus tipis Tcl_Eval untuk membangun UI Tk dari C.
 *
 * Kenapa lewat Tcl_Eval dan bukan API C Tk langsung: API C Tk (Tk_CreateWidget,
 * Tk_ConfigureWidget, dst.) sudah usang sejak Tk 8.5 dan sangat bertele-tele.
 * Menyusun skrip Tcl dari C jauh lebih pendek, dan tetap C sepenuhnya — tidak
 * ada Python di mana pun.
 */
#ifndef KABATASK_TKWRAP_H
#define KABATASK_TKWRAP_H

#include <tcl.h>

/* Evaluasi skrip Tcl. Mengembalikan 0 kalau berhasil.
 * Kalau gagal, pesan disimpan di buf (kalau tidak NULL). */
int tk_jalan(Tcl_Interp *interp, const char *skrip, char *buf, int buf_len);

/* Sama seperti tk_jalan tetapi mencetak galat ke stderr lalu keluar. */
void tk_wajib(Tcl_Interp *interp, const char *skrip);

/* Susun skrip dari potongan. Hasilnya dialokasikan dengan malloc. */
char *tk_susun(const char *potongan[], int jumlah);

/* Lolos-kan teks supaya aman dipakai di dalam {} Tcl. */
const char *tk_aman(const char *teks, char *buf, int len);

/* Seperti tk_aman, tetapi hasilnya sudah DIBUNGKUS kurung kurawal Tcl,
 * sehingga pemanggil tidak perlu menambahkan {} di format string. */
const char *tk_kutip(const char *teks, char *buf, int len);

/* Cari folder pustaka skrip Tcl/Tk yang COCOK dengan versi yang dilink statis.
 *
 * Kenapa perlu: biner ini membawa Tcl/Tk sendiri (dilink statis), tetapi skrip
 * pustakanya (init.tcl, tk.tcl) tetap dibaca dari sistem. Kalau keduanya
 * berbeda versi, Tcl menolak mentah-mentah:
 *
 *   version conflict for package "Tcl": have 8.6.16, need exactly 8.6.12
 *   (file "/usr/share/tcltk/tcl8.6/init.tcl" line 19)
 *
 * Itu pernah terjadi di runner GitHub (pustaka Tcl dari Ubuntu 24.04, skrip Tcl
 * dari 22.04) sehingga uji antarmuka gagal dengan pesan yang membingungkan.
 *
 * Sesudah ini tidak lagi menebak folder pertama yang ditemukan: setiap kandidat
 * diperiksa isi "require -exact Tcl <versi>"-nya, dan hanya yang versinya sama
 * dengan Tcl_GetVersion() yang dipakai.
 *
 * yang mana: 't' untuk Tcl (init.tcl), 'k' untuk Tk (tk.tcl).
 * Mengembalikan folder (statis, jangan dibebaskan), atau NULL kalau tidak ada
 * yang cocok. versi_jalan (boleh NULL) menerima versi yang diminta berkas itu,
 * supaya pemanggil bisa melaporkan "punya X, butuh Y" dengan jelas. */
const char *tk_cari_skrip(char yang_mana, char *versi_jalan, int panjang);

/* Baca baris "package require -exact <paket> <versi>" dari sebuah berkas skrip
 * dan tulis versinya ke `keluar`. Hasil 1 kalau versi terbaca, 0 kalau tidak.
 * Dipakai main.c untuk memastikan skrip bawaan .deb cocok dengan pustaka Tcl
 * yang dilink SEBELUM dipakai — bukan sesudah Tcl menolaknya. */
int versi_diminta_berkas(const char *berkas, const char *paket,
                         char *keluar, int panjang);

#endif /* KABATASK_TKWRAP_H */
