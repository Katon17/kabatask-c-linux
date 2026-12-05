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

#endif /* KABATASK_TKWRAP_H */
