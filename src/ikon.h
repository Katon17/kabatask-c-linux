/* ikon.h — ikon aplikasi untuk baris tabel proses.
 *
 * Sumbernya berkas .desktop yang dipasang aplikasi (Exec= dicocokkan dengan
 * nama proses, Icon= dipakai mengambil gambarnya). Tidak ada tebakan dari nama
 * proses, dan kalau tidak ketemu hasilnya memang "tidak ada" — baris tetap
 * tampil tanpa ikon, bukan dengan ikon yang salah.
 */
#ifndef KABATASK_IKON_H
#define KABATASK_IKON_H

#define IKON_NAMA_MAKS 64

/* Jalur berkas gambar untuk nama proses, atau NULL kalau tidak ada.
 * Pointer yang dikembalikan milik cache internal (jangan dibebaskan).
 * Pencarian pertama memindai /usr/share/applications; sesudah itu cache. */
const char *ikon_cari(const char *nama_proses);

/* Ikon netral untuk proses yang tidak punya .desktop (daemon, kernel thread).
 * NULL kalau belum diset. */
const char *ikon_umum(void);
void ikon_set_umum(const char *jalur);

/* Jumlah pasangan proses->ikon yang berhasil dipetakan (untuk uji/diagnostik). */
int ikon_jumlah_peta(void);

/* Kosongkan cache (dipakai uji). */
void ikon_lupakan(void);

#endif /* KABATASK_IKON_H */
