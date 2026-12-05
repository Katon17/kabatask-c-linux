# KabaTask-C

Versi C dari [KabaTask](https://github.com/Katon17/kabatask) — task manager super
ringan untuk laptop tua, **tanpa Python**.

Dibangun dengan **C11 + Tk (dilink statis)**. Tidak perlu `python3`, tidak perlu
`python3-tk`, tidak perlu GTK. Satu berkas biner, langsung jalan.

> **Status: M1 selesai** — sampler `/proc` (CPU, memori, PSS) sudah lengkap dan
> teruji. GUI masih prototipe. Versi Python tetap menjadi versi stabil.

---

## Kenapa ada dua versi

Banyak pengguna Linux menghindari aplikasi Python karena harus memasang
`python3` dan `python3-tk`. KabaTask-C menghilangkan kebutuhan itu sama sekali.

| | KabaTask (Python) | **KabaTask-C** |
|---|---|---|
| Dependensi paket | `python3 (>= 3.8)`, `python3-tk` | `libc6`, `libfreetype6`, `libfontconfig1`, `libx11-6` |
| `python3` diperlukan? | ya | **tidak** |
| RSS saat UI tampil | 20,9 MiB | **11,1 MiB** |
| Waktu sampai UI tampil | 70,9 ms | **34,6 ms** |
| Baca `/proc` per proses | 0,012 ms | **0,004 ms** |
| Ukuran `.deb` | 100 KB | 1,28 MB |

Angka di atas hasil ukur nyata pada satu mesin yang sama dengan UI identik
(`ttk::treeview`, 200 baris). Rinciannya ada di [HASIL-UKUR.md](HASIL-UKUR.md).

Kedua versi **hidup berdampingan**: paketnya berbeda (`kabatask` vs
`kabatask-c`), perintahnya berbeda, dan bisa dipasang bersamaan.

---

## Bangun

```bash
sudo apt install build-essential libtcl8.6 libtk8.6 libx11-dev \
                 libxft-dev libfontconfig1-dev xvfb

make            # bangun tes + pembanding
make test       # 32 asersi, tanpa GUI
make banding    # bandingkan sampler C dengan versi Python
make asan       # tes dengan AddressSanitizer + UBSan
make deb        # bungkus .deb (Tk statis, dependensi minimal)
```

Biner rilis:

```bash
mkdir -p bin
gcc -O2 -std=c11 -o bin/kabatask-c prototipe.c \
    -I/usr/include/tcl8.6 \
    -Wl,-Bstatic -ltk8.6 -ltcl8.6 -Wl,-Bdynamic \
    -lXft -lfontconfig -lX11 -lXss -lXext -lz -lm -ldl -lpthread
ldd bin/kabatask-c | grep -E 'libtk|libtcl'   # harus kosong
```

---

## Isi repo

```
src/proc.c        pembaca /proc: stat, statm, meminfo, smaps_rollup
src/proc.h        API + rumus cpu_pct (sama persis dengan versi Python)
tests/test_proc.c 32 asersi: rumus CPU, parsing nama, PSS <= RSS, scan
tests/banding.c   pembanding keluaran dengan versi Python
paket/deb.sh      pembungkus .deb dengan dependensi minimal
prototipe.c       prototipe GUI Tk (200 baris treeview) + pengukur RSS
HASIL-UKUR.md     semua angka perbandingan Python vs C
```

---

## Rumus CPU

Sama dengan versi Python, supaya angka di kedua aplikasi bisa dibandingkan:

```c
double pk_cpu_pct(unsigned long long ticks_delta, double dt_sec, int ncpu)
{
    if (dt_sec <= 0.0 || ncpu <= 0) return 0.0;
    return (double)ticks_delta / pk_hz() / dt_sec * 100.0 / ncpu;
}
```

Skala: **100 % = seluruh mesin** (seperti `top` dan Manager Tugas XFCE).
Proses yang memakai satu core penuh pada mesin 4 thread tampil **25 %**.


---

## Catatan kompatibilitas (penting)

Biner membawa **Tcl/Tk statis** versi tertentu. Karena `init.tcl` menuntut versi
yang sama persis, paket **ikut membawa pustaka skrip** Tcl/Tk ke:

```
/usr/lib/kabatask-c/tcl8.6/
/usr/lib/kabatask-c/tk8.6/
```

Biner mencari di urutan itu lebih dulu, baru jatuh ke `/usr/share/tcltk/` milik
sistem. Tanpa ini, di Linux Mint 22.3 (Tcl 8.6.14) muncul:

```
version conflict for package "Tcl": have 8.6.16, need exactly 8.6.14
```

Pustaka sengaja **tidak** ditaruh di `/usr/share/tcltk/`, karena folder itu milik
paket `libtcl8.6` sistem dan dpkg akan menolak:

```
trying to overwrite '/usr/share/tcltk/tcl8.6/auto.tcl',
which is also in package libtcl8.6
```

### glibc

Biner menuntut **glibc >= 2.35** (Ubuntu 22.04 / Mint 21 ke atas). Ini karena
Tk memanggil `fmod`, yang pada glibc baru ber-versi `GLIBC_2.38`.
`src/shim.c` menyediakan `fmod` sendiri sehingga ketergantungan itu hilang.

Verifikasi:

```bash
objdump -T /usr/bin/kabatask-c | grep -oP 'GLIBC_[0-9.]+' | sort -uV | tail -1
# harus GLIBC_2.35, bukan 2.38
```

---

## Peta jalan

- [x] **M1** — kerangka + sampler `/proc` (CPU %, memori, PSS), 32 asersi
- [ ] **M2** — tabel proses + sidebar + i18n id/en
- [ ] **M3** — halaman performa + grafik
- [ ] **M4** — About, ikon, `.deb`, rilis otomatis

---

## Lisensi

MIT — sama dengan KabaTask.

Dibuat di Semarang oleh **Katon Bagaskoro**, dengan bantuan 19 model AI.
