/* ui.h — antarmuka KabaTask-C. */
#ifndef KABATASK_UI_H
#define KABATASK_UI_H

#include <tcl.h>

struct pk_ui;

/* Bangun seluruh antarmuka pada interp yang sudah di-Tk_Init. */
void pk_ui_init(struct pk_ui **keluar, Tcl_Interp *interp);

/* Satu detak: ambil sampel baru lalu gambar ulang tabel. */
void pk_ui_detak(struct pk_ui *ui);

/* Apakah sedang dijeda? */
int pk_ui_jeda(const struct pk_ui *ui);

void pk_ui_bebas(struct pk_ui *ui);

#endif /* KABATASK_UI_H */
