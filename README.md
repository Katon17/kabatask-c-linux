# KabaTask-C

Versi C dari [KabaTask](https://github.com/Katon17/kabatask) — task manager super
ringan untuk laptop tua, **tanpa Python**.

Dibangun dengan **C11 + Tk (dilink statis)**. Tidak perlu `python3`, tidak perlu
`python3-tk`, tidak perlu GTK. Satu berkas biner, langsung jalan.

> **Status: M3 selesai** — tampilan disusun seperti Windows 11 Task Manager:
> sidebar kiri (Proses / Kinerja / Tentang), kartu ringkasan CPU·Memori·Disk·
> Jaringan, tabel proses dengan nomor PID, halaman Kinerja bergrafik, dan
> halaman Tentang dengan kredit + tautan donasi.
>
> **M2** — tabel proses menampilkan **proses sungguhan**
> dari `/proc` (bukan data tiruan), dikelompokkan per aplikasi, dengan kotak
> cari, tombol jeda, dan pergantian bahasa ID/EN tanpa restart. Versi Python
> tetap menjadi versi stabil sampai M3 (halaman performa) selesai.

---

## Kenapa ada dua versi

Banyak pengguna Linux menghindari aplikasi Python karena harus memasang
`python3` dan `python3-tk`. KabaTask-C menghilangkan kebutuhan itu sama sekali.

| | KabaTask (Python) | **KabaTask-C** |
|---|---|---|
| Dependensi paket | `python3 (>= 3.8)`, `python3-tk` | `libc6`, `libfreetype6`, `libfontconfig1`, `libx11-6` |
| `python3` diperlukan? | ya | **tidak** |
| RSS saat UI tampil | 20,9 MiB | **12,2 MiB** |
| Waktu sampai UI tampil | 70,9 ms | **34,6 ms** |
| Baca `/proc` per proses | 0,012 ms | **0,004 ms** |
| Ukuran `.deb` | 100 KB | 1,72 MB |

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
make test       # 68 asersi, tanpa GUI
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
src/proc.c        pembaca /proc: stat, statm, meminfo, smaps_rollup, pemilik proses
src/proc.h        API + rumus cpu_pct (sama persis dengan versi Python)
src/model.c       satu detak: baca sistem + proses, hitung CPU %, kelompokkan
src/model.h       struktur pk_app / pk_grup, kategori sndiri/aplikasi/latar/sistem
src/ui.c          antarmuka Tk: tema gelap, tabel, cari, jeda, ID/EN, bilah status
src/ui.h          pk_ui_init / pk_ui_detak / pk_ui_jeda / pk_ui_bebas
src/tkwrap.c      pembungkus Tcl_Eval supaya galat Tcl tidak mematikan program
src/main.c        titik masuk: --versi, --ukur, --ukur-saja, detak 1000 ms
src/shim.c        fmod sendiri → glibc minimum 2.35
tests/test_proc.c 68 asersi: rumus CPU, parsing nama, PSS <= RSS, scan, perangkat Disk/Jaringan, waktu aktif disk
tests/banding.c   pembanding keluaran dengan versi Python
paket/deb.sh      pembungkus .deb dengan dependensi minimal
HASIL-UKUR.md     semua angka perbandingan Python vs C
```

### Mode

```bash
kabatask-c              # buka jendela
kabatask-c --ukur       # cetak statistik lalu buka jendela
kabatask-c --ukur-saja  # cetak statistik lalu keluar (untuk CI)
kabatask-c --versi      # cetak versi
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

## Catatan teknis M2

**Satu `Tcl_Eval` untuk semua baris.** Mengisi tabel baris demi baris dengan
`Tcl_Eval` terpisah membuat isi tabel hilang di antara pemanggilan: setiap
`Tcl_Eval` yang selesai mengembalikan interp ke keadaan "tidak ada perintah
berjalan", dan Tk membuang hasil sisipan sebelumnya. Karena itu `gambar()`
menyusun seluruh perintah dalam satu buffer, lalu menjalankannya sekali.

**Halaman memakai grid, bukan place.** Dulu tiap halaman memakai `place`, dan
`place forget` pada halaman juga menghapus penempatan induknya sehingga seluruh
area isi ikut menyusut. Sekarang semua halaman berbagi satu sel grid; yang tidak
aktif di-`grid remove`.

**Satu galat Tcl membatalkan sisa skrip.** Karena seluruh perintah dijalankan
dalam satu `Tcl_Eval`, satu perintah yang gagal (mis. `grid remove` pada halaman
yang sudah tidak terkelola) membuat perintah sesudahnya tidak jalan. Semua
perintah yang boleh gagal dibungkus `catch`.

**Detak 1000 ms.** Sesuai keputusan sebelumnya: tidak ada alasan mempercepat
detak. Satu detak = satu pembacaan `/proc` (± 0,4 ms untuk 90 proses).

**Angka CPU** memakai skala **100 % = seluruh mesin**, sama dengan versi Python
dan Manager Tugas XFCE.

---

## Catatan kompatibilitas (penting)

Biner membawa **Tcl/Tk statis** versi tertentu. Karena `init.tcl` menuntut versi
yang sama persis, paket **ikut membawa pustaka skrip** Tcl/Tk ke:

```
/usr/lib/kabatask-c/tcl8.6/
/usr/lib/kabatask-c/tk8.6/
```

Sejak m7 pustaka itu dikemas sebagai **satu berkas**
`/usr/lib/kabatask-c/skrip.tar.gz` dan dibongkar sendiri oleh biner ke
`$XDG_RUNTIME_DIR/kabatask-c-skrip-<uid>/` saat pertama dijalankan. Alasannya:
pemasang GUI (GDebi, PackageKit) mendaftarkan berkas satu per satu, dan 346
berkas membuat jendela pemasang tampak macet di mesin tua. Dengan satu berkas,
pemasangan selesai dalam hitungan detik. Biaya bongkar: **±34 ms** pada
penggunaan pertama, nol pada berikutnya (ada penanda `.siap`).

Biner mencari pustaka skrip di urutan: `KABATASK_TCL_LIB` → folder bongkaran →
`/usr/share/tcltk/` milik sistem. Tanpa ini, di Linux Mint 22.3 (Tcl 8.6.14) muncul:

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

Biner menuntut **glibc >= 2.35** (Ubuntu 22.04 / Mint 21 ke atas). Ada dua
sumber tuntutan glibc 2.38 yang ditambal sendiri oleh `src/shim.c`:

1. **`fmod`** — dipanggil dari dalam `libtk8.6.a` yang ditautkan statis.
2. **`__isoc23_sscanf` / `__isoc23_fscanf` / `__isoc23_strtoull` / …** — sejak
   glibc 2.38, header `<stdio.h>`/`<stdlib.h>` mengarahkan fungsi biasa ke
   simbol C23 ini. Kode kita memakai `sscanf` dan `strtoull`, jadi tanpa tambalan
   biner menuntut `GLIBC_2.38` dan **gagal jalan di Ubuntu 22.04 / Mint 21**
   dengan pesan:

   ```
   version `GLIBC_2.38' not found
   ```

Tambalan ini wajib diulang kalau nanti memakai fungsi C23 lain (mis. `printf`
varian `%b`, `strfromd`). Cara memeriksanya ada di bawah.

Verifikasi:

```bash
objdump -T /usr/bin/kabatask-c | grep -oP 'GLIBC_[0-9.]+' | sort -uV | tail -1
# harus GLIBC_2.35, bukan 2.38
```

---

## Peta jalan

- [x] **M1** — kerangka + sampler `/proc` (CPU %, memori, PSS), 32 asersi
- [x] **M2** — tabel proses dari `/proc` + kotak cari + jeda + i18n id/en
- [x] **M3** — tata letak ala Windows 11: sidebar, kartu ringkasan, halaman
  Kinerja bergrafik, halaman Tentang
- [ ] **M4** — rilis otomatis + ikon sempurna

---

## Lisensi

MIT — sama dengan KabaTask.

Dibuat di Semarang oleh **Katon Bagaskoro**, dengan bantuan 19 model AI.

## Riwayat versi / Version history

| Versi | Isi |
| ----- | --- |
| `1.0.0-m21` | **Pintasan papan tuts ikut diperbaiki.** `Ctrl+Shift+Esc` di XFCE disimpan di kanal xfconf `xfce4-keyboard-shortcuts` (`/commands/custom/<Primary><Shift>Escape`), bukan di berkas `.desktop` — jadi mengganti menu saja tidak menyembuhkannya, dan menekan tombol itu memunculkan *"Failed to execute child process 'kabatask'"*. `kabatask-shortcut` kini membaca kanal itu, menampilkan entri yang masih menunjuk versi Python pada `status`, dan menimpanya pada `pasang` (perintah baru `tuts` untuk hanya itu). Nama tombolnya tidak diubah, hanya perintahnya. |
| `1.0.0-m20` | **Pintasan resmi menggantikan versi Python.** Tiga bug yang membuat pintasan lama tetap menang: (a) jendela mendaftar sebagai `tk`/`Tk`, bukan `KabaTask-C` — sekarang `argv0` diatur sebelum `Tk_Init`, jadi WM_CLASS = `kabatask-c`/`Kabatask-c`; (b) `.desktop` tidak punya `StartupWMClass`, jadi panel XFCE tidak pernah mencocokkan jendela dengan ikonnya; (c) versi Python dan C memakai biner yang sama-sama `/usr/bin/kabatask-c` tanpa `Replaces/Conflicts`, sehingga dpkg menolak saat keduanya terpasang. Ditambah alat baru **`kabatask-shortcut`** (`status`/`pasang`/`bersihkan`) yang membuat entri menu dan pintasan Desktop tanpa sudo, serta menimpa launcher panel XFCE yang masih menunjuk Python (cadangan `.bak`). |
| `1.0.0-m19` | **Ikon baru** (garis detak nadi + pinguin Linux) untuk menu aplikasi, taskbar, dan jendela. Dua bug lama ikut diperbaiki: (a) paket `.deb` dulu hanya membawa **satu** ukuran ikon — 16×16, karena perulangan penyalinnya `break` setelah berkas pertama — sehingga ikon besar tampak pecah; sekarang **sembilan** ukuran (16–512) ikut, plus `/usr/share/pixmaps`. (b) `Icon=` di `.desktop` dan nama berkas ikon kini sama (`kabatask-c`), dan jendela memasang ikonnya sendiri lewat `wm iconphoto . -default` — sebelumnya tidak ada sama sekali sehingga XFCE menampilkan ikon bawaan Tk. |
| `1.0.0-m18` | **Pembacaan GPU tidak lagi menebak lokasi berkas.** Di laptop pengguna (kernel 6.8, nama kartu dari `card1`, berkas i915 di `card0/gt/`), m17 masih menampilkan frekuensi `-1 MHz` dan RC6 `-1 ms` karena hanya menebak beberapa folder tetap. Sekarang berkas `rps_*`/`rc6_*` **dicari sungguhan**: semua `cardN` di telusuri (termasuk `gt/`, `gt/gt0/`, `power/`, `device/gt/`) dan dikenali dari **pola nama**, bukan nama tetap. Sekalian diperbaiki: `--periksa` dulu mencetak `izin perf (errno): 0 (PMU terbuka)` padahal percobaannya bahkan tidak sampai ke `perf_event_open` (gagal saat mencari nama event) — sekarang 0 hanya berarti benar-benar terbuka, `-1` berarti berkas event tidak ada. `perf_event_open` kini mencoba dua bentuk (seluruh sistem `pid=0,cpu=-1` lalu per-CPU `pid=-1,cpu=0`), dan `kabatask-perf sysctl-0` memakai nilai 0 karena event engine i915 adalah event seluruh sistem (paranoid 2 hanya cukup untuk per-proses). |
| `1.0.0-m17` | **Izin GPU dibuat sesempit mungkin, dan angka tetap ada tanpa izin.** (a) Frekuensi & RC6 kini dicari juga di `<perangkat>/power/` — di kernel 6.8 (Mint 22.3) di situlah `rps_cur_freq_mhz` dan `rc6_residency_ms` berada, sehingga panel GPU tidak lagi kosong. (b) Kartu yang **punya driver** diutamakan, bukan selalu `card0`. (c) PMU i915 dibuka dengan `pid=0, cpu=-1` (seluruh sistem) dan `errno` kegagalannya disimpan, sehingga aplikasi bisa menyarankan tindakan yang tepat. (d) Paket membawa **`kabatask-perf`** yang **memeriksa** keadaan izin tanpa mengubah apa pun secara diam-diam (`status`), dan hanya membuka perf kalau pengguna mengetik `sysctl-2` lalu mengonfirmasi. Catatan penting: `setcap cap_perfmon+ep` **tidak menolong** di kernel Ubuntu/Mint — patch Ubuntu hanya menerima `CAP_SYS_ADMIN` pada `perf_event_paranoid>=3` (bug Ubuntu #2131046). Karena itu jalur utama tetap RC6 + frekuensi yang **tidak butuh izin sama sekali**. |
| `1.0.0-m16` | **GPU: beda jalur baca, bukan GPU rusak.** Pesan lama "tidak dibuka driver i915" menyesatkan: pada kernel baru angka pemakaian tidak ada di `gt_busy`, tetapi ada di **i915 PMU (perf)** — jalur yang dipakai `intel-gpu-top` — dan di **RC6 residency**. KabaTask-C sekarang mencoba empat jalur berurutan: `gt_busy`/`gt_busy_percent` di sysfs → `perf_event_open` pada PMU i915 (syscall langsung, tanpa libdrm/perf) → RC6 → frekuensi. Sumber angkanya ditulis di judul kotak ("% Pemakaian · RC6 residency") dan di baris Catatan. Diperbaiki juga: folder `gt/` dibaca dari `card0/device/gt` (sebelumnya `card0/gt`, sehingga RC6/frekuensi tidak pernah terbaca), dan `--periksa` kini menampilkan keberadaan PMU, `perf_event_paranoid`, serta RC6. |
| `1.0.0-m15` | **Halaman Disk, Jaringan, dan GPU tidak lagi kosong.** Dulu ketiganya hanya menaruh dua-tiga baris teks di tengah kanvas sehingga tampak rusak. Sekarang Disk dan Jaringan punya **grafik area 60 detik** dengan skala sendiri (dulu nilai kB/dtk dinormalkan ke 100 sehingga grafik menempel di garis dasar), daftar perangkat nyata (nama + model + total I/O dari `/sys/block` dan `/proc/net/dev`), baris **Waktu aktif** dari `io_ticks` `/proc/diskstats`, dan keterangan jelas kalau memang belum ada lalu lintas. GPU: kalau driver tidak membuka `gt_busy`, pemakaian **diperkirakan dari frekuensi** (ditulis terang-terangan sebagai perkiraan) sehingga grafiknya terisi, dan baris "Pemakaian" tidak lagi berisi "—". Sekalian diperbaiki: `-nan%` pada Waktu aktif (variabel lokal menutupi selang waktu), dan `--periksa` untuk mencetak angka mentah `/proc`/`/sys` saat ada yang mencurigakan. |
| `1.0.0-m14` | **Penandaan baris bertahan.** Dulu setiap detak (1 detik) tabel dihapus lalu dibangun ulang, dan event `<<TreeviewSelect>>` yang dipicu proses `delete` menimpa pilihan pengguna — akibatnya tanda biru hilang seketika dan tombol **Akhiri tugas** mati lagi. Sekarang pilihan diingat sebagai **PID** (bukan indeks baris, yang berubah tiap detak), event selama penggambaran diabaikan, dan tanda dipasang ulang berdasarkan nomor baris hasil pencocokan PID. Sekalian diperbaiki: baris tabel yang tertimpa perintah `item` untuk baris yang sudah dihapus (sebagian baris tidak pernah muncul). **Angka kartu diperkecil**: persen di kartu mini 10 pt dan angka panel 12 pt (dulu 13 pt sehingga persen terlihat lebih besar daripada judulnya). |
| `1.0.0-m13` | Keterangan kanan atas mengikuti halaman: CPU → nama prosesor, Memori → memori fisik, Disk → perangkat disk, Jaringan → adapter, GPU → nama kartu (dulu selalu nama CPU sehingga terkesan halamannya tidak berganti). Tombol **Akhiri tugas** dengan konfirmasi, SIGTERM (bukan SIGKILL), menolak PID 1 dan dirinya sendiri; tidak aktif sampai ada baris dipilih. Panel Disk/Jaringan berisi keterangan perangkat, bukan grafik kosong. Label GPU tidak lagi dobel, keterangan kecil di kartu diperkecil dan diredupkan. `tk_aman()` mempertahankan baris baru (dulu diganti `_` sehingga teks berbaris jadi satu baris aneh). |
| `1.0.0-m12` | Butir sidebar aktif kini biru Windows 11 (dulu perintahnya menunjuk frame, bukan label; gaya `SisiAktif.TLabel` juga salah argumen). Kartu Kinerja berbingkai, menyala saat kursor di atas, dan yang terpilih bertanda biru. Judul halaman mengikuti kartu yang diklik (CPU/Memori/Disk/Jaringan/GPU), bukan selalu "Kinerja". Panel GPU benar-benar dikosongkan untuk jenis lain dan kini membaca `/sys/class/drm` + `hwmon` (driver, kartu, suhu, frekuensi; tanpa dependensi, tanpa memanggil program luar). Baris statistik Memori dipasangkan ulang. Tabel Proses: baris grup kini punya pengguna, status, dan jumlah thread; urutan "paling berat dulu" (CPU lalu memori). |
| `1.0.0-m11` | Grafik Kinerja tidak lagi menumpuk (perintah `delete semua` salah — Tk membacanya sebagai tag, jadi kanvas tidak pernah dikosongkan; sekarang `delete all`). Lima kartu kiri (CPU · Memori · Disk · Jaringan · GPU) bisa diklik dan mengganti panel kanan, masing-masing dengan warna sendiri. Tombol ID/EN kini mengubah **seluruh** teks: dulu satu perintah Tcl yang gagal membatalkan sisa skrip, sekarang tiap perintah dijalankan sendiri. Halaman GPU menjelaskan keadaannya di dalam panel, tanpa dialog modal. |
| `1.0.0-m10` | Halaman Kinerja disusun ulang mengikuti Windows 11: empat kartu mini dengan percikan (CPU · Memori · Disk · Jaringan) di kiri, nama prosesor + grafik area 60 detik di kanan, di bawahnya delapan baris statistik (Pemakaian · Kecepatan · Proses · Thread · Inti · Prosesor logis · Uptime · Cache L1/L2/L3). Data CPU kini jujur: sampel dengan jeda < 0,2 s tidak lagi dipakai sehingga grafik tidak melompat 0 → 50 % → 0 %. |
| `1.0.0-m9` | Nomor versi dinaikkan; pemasangan lewat GDebi tidak lagi tampak macet (6 berkas dalam paket). |
| `1.0.0-m8` | Skrip Tcl dibongkar ke `$XDG_RUNTIME_DIR` sekali saja; `dpkg -i` selesai dalam 0,1 detik. |
| `1.0.0-m7` | `tcl8.6` + `tk8.6` dikemas jadi satu `skrip.tar.gz`. |
| `1.0.0-m6` | `--ukur-saja` dijalankan sebelum `Tk_Init`; postinst dihapus; kompresi `-Zgzip`. |
