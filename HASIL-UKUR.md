# KabaTask-C — bukti konsep bahasa C

> **English summary** · This file documents the real measurements comparing the
> Python version of KabaTask with the C version: RSS, start-up time, per-process
> `/proc` read time, and how the numbers were obtained. Both versions were
> measured on the same machine with an identical UI (`ttk::treeview`, 200 rows).
> Written in Indonesian; read [`README.en.md`](README.en.md) for the English
> overview.

> **Tambahan M3 (tata letak ala Windows 11, sidebar + 3 halaman):** RSS **12,1–12,2 MiB**,
> bangun UI + sampel awal **53–63 ms**. Tambahan ±0,5 MiB dibanding M2 berasal dari
> sidebar, kartu ringkasan, kanvas grafik, dan halaman Tentang. glibc tetap **2.35**.
>
> **Tambahan M2 (versi sungguhan, bukan lagi prototipe):** RSS **11,6–11,8 MiB**,
> bangun UI + sampel awal **30–50 ms** (median 45 ms), 90 proses / 80 grup.
> Tabel terisi proses nyata dari `/proc`; `make uji-ui` memeriksa 12 hal tanpa
> manusia. glibc maksimum tetap **2.35**.

> **Ukur ulang M21 (versi rilis sekarang, 1.0.0-m21):** pada mesin uji Debian 13
> (2 vCPU, Xvfb 1400×900, jendela 1366×768), diukur 3×:
> RSS **12.828–12.936 KiB (12,5–12,6 MiB)**, `Tcl+Tk` siap **57,6 ms**, 92 proses
> / 81 grup. Angka RSS hampir sama dengan M3 (12,1–12,2 MiB) — tambahan fitur
> sejak M3 (GPU, disk, jaringan, ikon, pencarian sysfs) tidak menambah memori
> berarti. Waktu start lebih besar daripada M3 karena CPU mesin uji lebih lambat;
> angkanya **bergantung mesin**, jadi di README ditulis sebagai rentang.
> Biner yang sama diukur dengan `--ukur-saja` (tanpa `Tk_MainLoop`) melaporkan
> 3,6 MiB — itu angka sebelum jendela benar-benar dipetakan, **bukan** RSS saat
> UI tampil, dan sengaja tidak dipakai di README.

Dokumen ini berisi **hasil ukur nyata**, bukan perkiraan, untuk menjawab satu
pertanyaan: *apakah menulis ulang KabaTask dalam C menghilangkan kebutuhan
dependensi tambahan?*

Jawabannya: **ya, dan cukup jauh.**

---

## Hasil ukur

Semua angka dari satu mesin yang sama, UI identik
(`ttk::treeview` dengan 200 baris), diukur 3× dan diambil nilai tengah.

| | Python + tkinter | C + Tk | Selisih |
|---|---|---|---|
| **RSS saat UI tampil** | 20,9 MiB | **11,0 MiB** | **−9,9 MiB (−47 %)** |
| **Waktu sampai UI tampil** | 73,4 ms | **35,0 ms** | **−38,4 ms (−52 %)** |
| Start Tcl+Tk | 57,6 ms | 20,4 ms | −37,2 ms |
| Bangun 200 baris | 15,9 ms | 16,0 ms | sama |
| Baca `/proc` per proses | 0,011 ms | **0,004 ms** | **2,7× lebih cepat** |
| Ukuran biner | — | 17 KB (dinamis) / 3,5 MB (statis) | — |

### Dependensi saat dipasang

| | Python | C + Tk (statis) |
|---|---|---|
| `python3` | **perlu** (≥ 3,8) | tidak |
| `python3-tk` | **perlu** | tidak |
| `libtk8.6`, `libtcl8.6` | perlu (ikut python3-tk) | **tidak** (dilink statis) |
| lib X11/fontconfig/freetype | sudah ada di setiap desktop Linux | sudah ada juga |

Artinya: **satu berkas biner, tanpa paket tambahan apa pun.** Cukup
`sudo apt install ./kabatask_2.0.0_amd64.deb` — dan dependensinya kosong.

---

## Kenapa RSS hanya turun ~10 MiB, bukan jadi 5 MiB

Karena yang dihilangkan **hanya lapisan Python**, bukan Tk:

```
Python 3 interpreter         ~8 MiB
modul tkinter + _tkinter     ~5 MiB
──────────────────────────────────────
yang hilang dengan C        ~13 MiB

Tk + font + buffer grafik   ~11 MiB   ← tetap ada di kedua versi
```

Jadi angka realistis untuk KabaTask penuh (yang sekarang 36,4 MiB di X270)
adalah **sekitar 22–24 MiB**. Tetap perbaikan besar, tapi bukan 5 MiB.

Satu-satunya cara menyentuh 5 MiB adalah menulis toolkit sendiri memakai Xlib
mentah — itu berarti kehilangan font hinting, clipboard, drag & drop, dan
aksesibilitas. Tidak sepadan.

---

## Yang harus dibayar

1. **Lebih banyak kode.** Versi Python ~2.100 baris. Versi C dengan fitur yang
   sama diperkirakan **4.000–5.000 baris**, karena semua yang di Python gratis
   (dict, list, string, format) harus ditulis sendiri.
2. **Tidak ada `git am` untuk C.** Tidak ada interpreter yang menangkap
   kesalahan — segfault menjadi risiko nyata. Perlu sanitizer
   (`-fsanitize=address,undefined`) di CI.
3. **Build per arsitektur.** `.deb` amd64 terpisah dari arm64.
4. **`VERSION` harus satu sumber.** Bisa dipakai file `VERSION` biasa yang
   dibaca saat build dan saat jalan.

---

## Struktur rencana

```
kabatask-c/
├── meson.build atau Makefile
├── VERSION                     ← satu sumber kebenaran
├── src/
│   ├── main.c                  inisialisasi Tcl/Tk, event loop, tick
│   ├── proc.c                  pembaca /proc (stat, statm, smaps_rollup)
│   ├── sample.c                CPU % (cpu_pct), memori, PSS
│   ├── ui.c                    sidebar, tabel proses, halaman performa
│   ├── chart.c                 grafik canvas
│   ├── strings.c               STRINGS id/en + fungsi t()
│   └── i18n.c                  ganti bahasa tanpa restart
├── docs/screenshots/
└── .github/workflows/          build + tes (ASan/UBSan) + .deb
```

---

## Cara menguji sendiri

```bash
sudo apt install build-essential libtcl8.6 libtk8.6 xvfb

cd ~/Downloads/kabatask-c
gcc -O2 -o prototipe prototipe.c \
    -I/usr/include/tcl8.6 -Wl,-Bstatic -ltk8.6 -ltcl8.6 \
    -Wl,-Bdynamic -lXft -lfontconfig -lX11 -lXss -lXext -lz -lm -ldl -lpthread

./ukur.sh            # versi C
./ukur-python.sh     # pembanding Python, UI sama persis
```

Kedua skrip memakai Xvfb supaya bisa dijalankan tanpa mengganggu desktop.

---

## Rekomendasi

Kerjakan sebagai **repo terpisah `kabatask-c`**, bukan menimpa `kabatask`:

* versi Python tetap jadi rilis stabil (v1.5.3 sudah jalan),
* versi C dibangun bertahap dan bisa dibandingkan berdampingan,
* kalau versi C sudah setara fitur dan lebih ringan, baru dijadikan utama.

Urutan pengerjaan yang kusarankan:

1. **M1 — kerangka + sampler** (inti: baca `/proc`, CPU %, memori, PSS). Bisa diuji tanpa GUI.
2. **M2 — tabel proses** + sidebar + i18n id/en.
3. **M3 — halaman performa** + grafik.
4. **M4 — About, ikon, paket `.deb`, CI.**
