# KabaTask-C

**Bahasa Indonesia** · [English](README.en.md)

![KabaTask-C — halaman Proses](docs/proses.png)

Task manager untuk Linux yang **sangat ringan**, ditulis dengan **C11 + Tk
(dilink statis)**. Tanpa Python, tanpa GTK, tanpa Electron. Satu berkas biner,
langsung jalan — dibuat untuk laptop tua yang masih dipakai sehari-hari.

Tampilan dan susunannya mengikuti Windows 11 Task Manager: sidebar
Proses / Kinerja / Tentang, kartu ringkasan, tabel proses, dan grafik 60 detik.

| | |
|---|---|
| **Versi** | `1.0.0-m34` |
| **Lisensi** | MIT |
| **Bahasa** | C11 (tanpa pustaka pihak ketiga) |
| **Dependensi runtime** | `libc6`, `libtcl8.6`, `libtk8.6`, `libfreetype6`, `libfontconfig1`, `libx11-6` — semuanya sudah terpasang bawaan di Ubuntu 22.04 / Mint 21 ke atas |
| **RSS saat UI tampil** | 12,2–12,9 MiB (tergantung mesin) |
| **Waktu sampai UI tampil** | 35–58 ms (tergantung mesin) |
| **Diuji pada** | Linux Mint 22.3 XFCE (ThinkPad X270), Debian 13, Ubuntu 22.04+ |

---

## Daftar isi

- [Pasang](#pasang)
- [Pemakaian](#pemakaian)
- [Tangkapan layar](#tangkapan-layar)
- [Mengapa versi C](#mengapa-versi-c)
- [Halaman Kinerja dan kejujuran angka](#halaman-kinerja-dan-kejujuran-angka)
- [Pintasan dan menu](#pintasan-dan-menu)
- [Bangun dari sumber](#bangun-dari-sumber)
- [Isi repo](#isi-repo)
- [Rumus CPU](#rumus-cpu)
- [Catatan kompatibilitas](#catatan-kompatibilitas)
- [Pemecahan masalah](#pemecahan-masalah)
- [Peta jalan](#peta-jalan)
- [Lisensi dan kredit](#lisensi-dan-kredit)

---

## Pasang

Unduh `kabatask-c_1.0.0-m32_amd64.deb` dari halaman
[Releases](https://github.com/Katon17/kabatask-c/releases), lalu **klik dua kali**
(GDebi) atau:

```bash
sudo apt install ./kabatask-c_1.0.0-m32_amd64.deb
```

Periksa:

```bash
kabatask-c --versi       # KabaTask-C 1.0.0-m21
kabatask-c --periksa     # keadaan pembacaan /proc dan /sys, tanpa membuka jendela
```

### Sesudah pasang, sekali saja

```bash
kabatask-shortcut status     # lihat apa yang terpasang (tidak mengubah)
kabatask-shortcut pasang     # entri menu + pintasan Desktop + panel + Ctrl+Shift+Esc
xfce4-panel -r               # muat ulang panel supaya ikon terbarui
```

Kalau sebelumnya kamu memakai KabaTask versi Python, lihat
[Pintasan dan menu](#pintasan-dan-menu).

### Bongkar pasang

```bash
sudo apt remove kabatask-c
```

Tidak ada skrip `postinst`/`preinst` sama sekali — paket ini hanya menaruh berkas.
Alasannya: sebagian mesin tua menggantung lama saat menjalankan trigger ikon, dan
skrip pasca-pasang membuat GDebi tampak macet.

---

## Pemakaian

```bash
kabatask-c                    # buka jendela
kabatask-c --periksa          # cetak keadaan pembacaan lalu keluar
kabatask-c --ukur             # cetak statistik lalu buka jendela
kabatask-c --ukur-saja        # cetak statistik lalu keluar (untuk CI)
kabatask-c --versi            # cetak versi
```

Di dalam aplikasi:

| Tombol | Arti |
|---|---|
| Kotak cari | saring berdasarkan nama atau PID |
| **Jeda** | hentikan pembaruan tabel (supaya angka tidak bergerak saat dibaca) |
| **ID / EN** | ganti bahasa tanpa restart |
| **Akhiri tugas** | SIGTERM ke proses terpilih, dengan konfirmasi; menolak PID 1 dan dirinya sendiri |
| Klik kartu di Kinerja | ganti panel kanan: CPU · Memori · Disk · Jaringan · GPU |

Skala CPU: **100 % = seluruh mesin**, sama seperti `top` dan Manager Tugas XFCE.
Satu core penuh pada mesin 4 thread tampil **25 %**.

---

## Tangkapan layar

**Halaman Proses** — kolom Memori memakai **PSS**: memori bersama dibagi ke tiap
proses, bukan RSS yang menghitung pustaka bersama penuh di setiap proses.

![Halaman Proses KabaTask-C](docs/proses.png)

**Halaman Kinerja** — CPU, memori, disk, jaringan, dan GPU dalam satu grafik
60 detik terakhir.

![Halaman Kinerja KabaTask-C](docs/kinerja.png)

**Ikon aplikasi di setiap baris** — ikon diambil dari berkas `.desktop`
aplikasi (`Icon=`, `Exec=`, `StartupWMClass=`), bukan ditebak dari nama proses.
Proses tanpa `.desktop` (daemon, `bash`, layanan sistem) memakai ikon netral
berupa kotak jendela abu-abu, jadi tidak ada baris yang kehilangan penanda.

![Halaman Proses dengan ikon aplikasi](docs/proses-ikon.png)

---

## Mengapa versi C

Banyak pengguna Linux menghindari aplikasi Python karena harus memasang `python3`
dan `python3-tk`. KabaTask-C menghilangkan kebutuhan itu sepenuhnya.

| | KabaTask (Python) | **KabaTask-C** |
|---|---|---|
| Dependensi paket | `python3 (>= 3.8)`, `python3-tk` | `libc6`, `libfreetype6`, `libfontconfig1`, `libx11-6` |
| `python3` diperlukan? | ya | **tidak** |
| RSS saat UI tampil | 20,9 MiB | **12,2–12,9 MiB** |
| Waktu sampai UI tampil | 70,9 ms | **34,6–57,6 ms** |
| Baca `/proc` per proses | 0,012 ms | **0,004 ms** |

Angka di atas hasil ukur pada satu mesin yang sama dengan UI identik
(`ttk::treeview`, 200 baris). Rinciannya di [HASIL-UKUR.md](HASIL-UKUR.md).

Kedua versi **bisa hidup berdampingan**: paketnya berbeda (`kabatask` vs
`kabatask-c`). Sejak m20 paket C menyatakan `Replaces:`/`Conflicts: kabatask`
karena biner tujuannya sama (`/usr/bin/kabatask-c`) — memasang versi C akan
menggantikan versi Python dengan bersih, bukan berhenti dengan pesan "mencoba
menimpa berkas milik paket lain".

---

## Halaman Kinerja dan kejujuran angka

Bagian ini menjelaskan aturan yang dipegang proyek ini: **setiap angka harus
punya sumber, dan perkiraan harus disebut perkiraan.**

### CPU, memori, disk, jaringan

Dibaca langsung dari `/proc/stat`, `/proc/meminfo`, `/proc/diskstats`, dan
`/proc/net/dev`. Sampel dengan jeda < 0,2 detik diabaikan supaya grafik tidak
melompat 0 → 50 % → 0 % hanya karena pembulatan.

### GPU — empat jalur baca, berurutan

Pemakaian GPU bukan angka tunggal di Linux; tergantung driver dan kernel. Karena
itu KabaTask-C mencoba empat jalur, dan **menuliskan jalur mana yang dipakai** di
judul kotak dan baris Catatan:

| Urutan | Sumber | Butuh izin? | Ditulis sebagai |
|---|---|---|---|
| 1 | `gt_busy` / `gt_busy_percent` di sysfs | tidak | `· gt_busy (sysfs)` |
| 2 | i915 PMU lewat `perf_event_open` | **ya** (`perf_event_paranoid <= 0`) | `· PMU i915 (perf)` |
| 3 | RC6 residency (persentase waktu GPU bangun) | tidak | `· RC6 residency (sysfs)` |
| 4 | frekuensi GPU saat ini vs maksimum | tidak | `· perkiraan frekuensi` |

Jalur 1–3 membaca data nyata. Jalur 4 adalah **perkiraan**, dan itu dikatakan
terang-terangan di panel — bukan disamarkan sebagai angka pasti.

Pembacaan sysfs **tidak menebak lokasi berkas**: semua `cardN` di
`/sys/class/drm` ditelusuri (`gt/`, `gt/gt0/`, `power/`, `device/gt/`,
`device/gt/gt0/`), dan berkas dikenali dari **pola nama** (`*freq*cur*`,
`*freq*max*`, `*rc6*residency*`). Ini muncul karena satu laptop nyata punya nama
kartu di `card1` tetapi berkas `gt/` di `card0`.

> **Catatan penting soal izin.** Event engine i915 adalah event **seluruh sistem**,
> jadi kernel hanya membukanya pada `perf_event_paranoid <= 0`. `setcap
> cap_perfmon+ep` **tidak menolong** di Ubuntu/Mint kernel 6.8 — patch Ubuntu di
> sana hanya menerima `CAP_SYS_ADMIN` (Launchpad #2131046). Karena itu jalur
> utama proyek ini adalah RC6 + frekuensi yang **tidak butuh izin apa pun**, dan
> angka perf hanya bonus kalau kamu memilih membukanya:

```bash
kabatask-perf status          # periksa, tidak mengubah apa pun
sudo kabatask-perf sysctl-0   # paranoid = 0 (SELURUH SISTEM), minta konfirmasi
sudo kabatask-perf sysctl-batal   # kembalikan nilai asal
```

### Batasan lain yang diakui

- **Memori per proses** memakai PSS (`/proc/PID/smaps_rollup`) bila tersedia,
  karena RSS menjumlahkan halaman bersama berkali-kali. PSS selalu ≤ RSS.
- **Proses milik pengguna lain**: `/proc/PID/io` dan sebagian `smaps_rollup` tidak
  terbaca tanpa hak istimewa; aplikasi menampilkan apa yang terbaca, bukan nol.
- **Grafik tidak pernah digambar dari data kosong.** Kalau belum ada lalu lintas,
  panel menulis keterangan alasannya.

---

## Pintasan dan menu

Versi Python dan versi C memakai nama perintah berbeda (`kabatask` vs
`kabatask-c`), jadi pintasan lama akan menunjuk berkas yang sudah tidak ada.
`kabatask-shortcut` membereskan empat tempat sekaligus, **tanpa sudo**
(semuanya di folder pengguna):

```bash
kabatask-shortcut status      # periksa semua, tidak mengubah
kabatask-shortcut pasang      # perbaiki semuanya
kabatask-shortcut tuts        # hanya pintasan papan tuts (Ctrl+Shift+Esc)
kabatask-shortcut bersihkan   # buang sisa entri versi Python
```

| Tempat | Ditangani bagaimana |
|---|---|
| `~/.local/share/applications/kabatask-c.desktop` | dibuat (menang atas entri sistem bernama sama) |
| `~/Desktop/kabatask-c.desktop` | dibuat bila folder Desktop ada |
| `~/.config/xfce4/panel/launcher-*/…desktop` | ditimpa di tempat, susunan panel tidak berubah |
| xfconf `xfce4-keyboard-shortcuts` | `/commands/custom/<Primary><Shift>Escape` diarahkan ke `kabatask-c` |
| entri versi Python yang Exec-nya sudah hilang | dihapus |

Setiap berkas yang ditimpa disalin dulu ke `namaberkas.bak`.

**Kenapa perlu alat terpisah untuk papan tuts?** Karena `Ctrl+Shift+Esc` di XFCE
tidak disimpan di berkas `.desktop`, melainkan di kanal xfconf
`xfce4-keyboard-shortcuts` sebagai perintah shell. Mengganti menu saja tidak
menyembuhkannya, dan menekan tombol itu memunculkan:

```
Failed to execute child process "kabatask" (No such file or directory)
```

---

## Bangun dari sumber

```bash
sudo apt install build-essential tcl8.6-dev tk8.6-dev \
                 libx11-dev libxext-dev libxss-dev libxft-dev \
                 libfontconfig1-dev zlib1g-dev xvfb

make            # biner rilis + tes + pembanding
make test       # 68 asersi, tanpa GUI
make asan       # AddressSanitizer + UBSan, harus bersih
make deb        # bungkus .deb (Tk dilink statis)

# uji antarmuka butuh layar
Xvfb :99 -screen 0 1280x800x24 &
DISPLAY=:99 make uji-ui
```

Biner rilis (`make` menyusun perintah ini):

```bash
gcc -O2 -std=c11 -Wall -Wextra -Werror -Isrc -I/usr/include/tcl8.6 \
    -DKABATASK_VERSI='"1.0.0-m21"' \
    -o bin/kabatask-c src/main.c src/ui.c src/tkwrap.c src/model.c \
                      src/proc.c src/shim.c \
    -Wl,-Bstatic -ltk8.6 -ltcl8.6 -Wl,-Bdynamic \
    -lXft -lfontconfig -lX11 -lXss -lXext -lz -lm -ldl -lpthread

ldd bin/kabatask-c | grep -E 'libtk|libtcl'   # harus kosong
```

Peringatan diperlakukan sebagai galat (`-Werror`). Kalau kamu menambah kode,
lihat [CONTRIBUTING.md](CONTRIBUTING.md).

---

## Isi repo

```
src/proc.c          pembaca /proc dan /sys: stat, statm, meminfo, smaps_rollup,
                    diskstats, net/dev, proses, pemilik, serta sysfs GPU i915
src/proc.h          API + rumus cpu_pct (sama persis dengan versi Python)
src/model.c         satu detak: baca sistem + proses, hitung CPU %, kelompokkan
src/model.h         struktur pk_app / pk_grup, kategori sendiri/aplikasi/latar/sistem
src/ui.c            antarmuka Tk: tema gelap, tabel, cari, jeda, ID/EN, grafik
src/ui.h            pk_ui_init / pk_ui_detak / pk_ui_jeda / pk_ui_bebas
src/tkwrap.c        pembungkus Tcl_Eval supaya galat Tcl tidak mematikan program
src/main.c          titik masuk: --versi, --periksa, --ukur, --ukur-saja
src/shim.c          fmod & simbol C23 sendiri → glibc minimum 2.35
tests/test_proc.c   68 asersi: rumus CPU, parsing nama, PSS ≤ RSS, scan,
                    perangkat Disk/Jaringan, waktu aktif disk, sysfs GPU
tests/banding.c     pembanding keluaran dengan versi Python
paket/deb.sh        pembungkus .deb dengan dependensi minimal
paket/kabatask-perf     pengelola izin perf (status|sysctl-0|sysctl-batal|hapus)
paket/kabatask-shortcut pengelola entri menu & pintasan (status|pasang|tuts|bersihkan)
ikon/               ikon sumber sembilan ukuran (16–512 px)
docs/               dua tangkapan layar (proses.png, kinerja.png)
HASIL-UKUR.md       semua angka perbandingan Python vs C
CHANGELOG.md        riwayat perubahan
CONTRIBUTING.md     aturan kontribusi
prototipe.c         biner satu-berkas versi awal (arsip, tidak dipakai)
prototipe.py        versi Python awal untuk pembanding (arsip)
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

---

## Catatan kompatibilitas

### Tcl/Tk yang dibawa sendiri

Biner membawa **Tcl/Tk statis** versi tertentu. Karena `init.tcl` menuntut versi
yang sama persis, paket ikut membawa pustaka skrip Tcl/Tk ke
`/usr/lib/kabatask-c/`. Sejak m7 pustaka itu dikemas sebagai **satu berkas**
`skrip.tar.gz` dan dibongkar sendiri oleh biner ke
`$XDG_RUNTIME_DIR/kabatask-c-skrip-<uid>/` saat pertama dijalankan. Alasannya:
pemasang GUI (GDebi, PackageKit) mendaftarkan berkas satu per satu, dan 346
berkas membuat jendela pemasang tampak macet di mesin tua. Biaya bongkar ±34 ms
pada penggunaan pertama, nol pada berikutnya (ada penanda `.siap`).

Tanpa ini, di Linux Mint 22.3 (Tcl 8.6.14) muncul:

```
version conflict for package "Tcl": have 8.6.16, need exactly 8.6.14
```

Pustaka sengaja **tidak** ditaruh di `/usr/share/tcltk/`, karena folder itu milik
paket `libtcl8.6` sistem dan dpkg akan menolak menimpa.

### glibc

Biner menuntut **glibc >= 2.35** (Ubuntu 22.04 / Mint 21 ke atas). `src/shim.c`
menambal dua sumber tuntutan glibc 2.38:

1. **`fmod`** — dipanggil dari dalam `libtk8.6.a` yang ditautkan statis.
2. **`__isoc23_sscanf` / `__isoc23_strtoull` / …** — sejak glibc 2.38, header
   mengarahkan fungsi biasa ke simbol C23 ini. Tanpa tambalan, biner menuntut
   `GLIBC_2.38` dan gagal jalan di Ubuntu 22.04 dengan `version 'GLIBC_2.38'
   not found`.

Verifikasi:

```bash
objdump -T /usr/bin/kabatask-c | grep -oP 'GLIBC_[0-9.]+' | sort -uV | tail -1
# harus GLIBC_2.35, bukan 2.38
```

---

## Pemecahan masalah

<details>
<summary><b>Panel GPU menampilkan "tidak terbaca"</b></summary>

Jalankan:

```bash
kabatask-c --periksa
find /sys/class/drm -maxdepth 4 \( -name "*freq*" -o -name "*rc6*" \) 2>/dev/null
```

Yang perlu dilihat pada `--periksa`:

- `frekuensi kini/maks` — kalau `-1`, berkas sysfs tidak ditemukan (bukan soal izin)
- `izin perf (errno)` — `0` = benar-benar terbuka; `13` = ditolak kernel; `-1` = berkas event tidak ada

Kalau `errno 13` dan kamu ingin angka perf, baca
[batasan izin](#gpu--empat-jalur-baca-berurutan) di atas.
</details>

<details>
<summary><b>Ikon di taskbar masih ikon bawaan Tk</b></summary>

Periksa kelas jendela:

```bash
xprop WM_CLASS            # lalu klik jendela KabaTask-C
```

- `WM_CLASS = "tk", "Tk"` → kamu memakai versi lama (m19 ke bawah)
- `WM_CLASS = "kabatask-c", "Kabatask-c"` → benar, cocok dengan `StartupWMClass`

Kalau sudah benar tetapi ikon masih lama:

```bash
sudo gtk-update-icon-cache -f /usr/share/icons/hicolor
xfce4-panel -r
```
</details>

<details>
<summary><b>Ctrl+Shift+Esc memunculkan "Failed to execute child process kabatask"</b></summary>

```bash
kabatask-shortcut tuts
```
</details>

<details>
<summary><b>Pemasangan lewat GDebi tampak macet</b></summary>

Tunggu — jangan menghapus `/var/lib/dpkg/lock*`. Berkas kunci itu melindungi
basis data dpkg; menghapusnya bisa merusak sistem. Kalau benar-benar macet,
periksa siapa yang memegangnya:

```bash
sudo fuser -v /var/lib/dpkg/lock-frontend
```
</details>

<details>
<summary><b>"version conflict for package Tcl"</b></summary>

Paket tidak lengkap — `/usr/lib/kabatask-c/skrip.tar.gz` hilang. Pasang ulang:

```bash
sudo apt install --reinstall ./kabatask-c_1.0.0-m32_amd64.deb
```
</details>

---

## Peta jalan

- [x] **M1** — kerangka + sampler `/proc` (CPU %, memori, PSS)
- [x] **M2** — tabel proses dari `/proc` + kotak cari + jeda + i18n ID/EN
- [x] **M3** — tata letak ala Windows 11: sidebar, kartu ringkasan, Kinerja, Tentang
- [x] **M4** — halaman Disk/Jaringan bergrafik dengan skala sendiri
- [x] **M5** — GPU: `gt_busy` → PMU i915 → RC6 → perkiraan frekuensi
- [x] **M6** — pembacaan sysfs tidak menebak lokasi berkas; errno perf jujur
- [x] **M7** — ikon sembilan ukuran, `wm iconphoto`, WM_CLASS benar
- [x] **M8** — pintasan resmi menggantikan versi Python (`kabatask-shortcut`)
- [ ] **Berikutnya** — rilis otomatis (tag → `.deb` + AppImage), dukungan Wayland
      bila Tk sudah siap, dan terjemahan bahasa Jawa

---

## Lisensi dan kredit

MIT — lihat [LICENSE](LICENSE). Sama dengan [KabaTask versi Python](https://github.com/Katon17/kabatask).

Dibuat di Semarang oleh **Katon Bagaskoro**, dengan bantuan 19 model AI.

Dukung pengembangan: [Saweria](https://saweria.co/kabako) · [Ko-fi](https://ko-fi.com/katonbagaskoro)

---

## Riwayat versi

Tabel m6 → m21 ada di [CHANGELOG.md](CHANGELOG.md). Tiga yang terakhir:

| Versi | Isi |
| ----- | --- |
| `1.0.0-m34` | **Tangkapan layar baru** dari mesin pengguna (Mint 22.3): halaman Proses dengan kolom Memori (PSS) dan halaman Kinerja. Enam gambar lama dihapus; `tests/uji_ui` (biner hasil build) keluar dari repo. |
| `1.0.0-m33` | **Aplikasi bisa dibuka lagi di Mint 22.3.** m32 mengirim salinan skrip Tcl dari 22.04 (8.6.12) lalu memakainya tanpa cek versi; di mesin dengan Tcl 8.6.16 Tcl menolak dan jendela tidak pernah muncul. Sekarang skrip bawaan hanya dipakai kalau versinya terbukti cocok, dan paket berhenti membawa skrip Tcl sama sekali. |
| `1.0.0-m32` | **Langkah CI yang sudah usang dibalik.** Langkah warisan era Tk statis menolak libtk/libtcl dinamis — kebalikan dari maksud m31. Sekarang langkah itu memastikan pustaka dinamis benar-benar dipakai **dan** `kabatask-c --tcl` melaporkan "cocok". Terbukti di kontainer ubuntu:22.04 bahwa uji antarmuka lolos. |
| `1.0.0-m31` | **Tk/Tcl dilink dinamis + angka memori tidak lagi berkedip.** Pustaka dan skrip datang dari paket yang sama, jadi versinya dijamin cocok (akar `version conflict` selama empat rilis). Biner 133 KB, `.deb` 1,25 MB, glibc 2.34. PSS hasil pembacaan penuh kini disimpan, jadi kolom memori tidak melompat PSS→RSS. |
| `1.0.0-m30` | **Versi skrip Tcl/Tk disamakan, bukan ditebak.** `make skrip` memasang paket skrip yang sepadan lalu membuktikannya lewat `kabatask-c --tcl`; CI menjalankannya sebelum uji antarmuka. |
| `1.0.0-m29` | **Folder skrip Tcl dicari dengan urutan yang benar.** Folder sistem didahulukan, `/usr/share/tcl8.6` masuk daftar kandidat, salinan bawaan paket jadi cadangan terakhir. |
| `1.0.0-m28` | **Versi Tcl/Tk diperiksa, bukan ditebak.** `tk_cari_skrip()` memilih folder skrip yang `require -exact`-nya cocok dengan `Tcl_GetVersion()`; kalau tak ada, pesannya jelas ("dilink 8.6.16, sistem 8.6.12"). |
| `1.0.0-m27` | **RSS dan PSS dari satu snapshot kernel.** Satu pembacaan `smaps_rollup` mengembalikan keduanya, jadi kolom Memori tidak bisa "PSS > RSS" karena selisih waktu (terukur 20 dari 20 sampel pada proses yang tumbuh). |
| `1.0.0-m26` | **RSS dan PSS dijamin dari proses yang sama.** Folder `/proc/<pid>` dibuka `O_PATH` lalu dibaca lewat `openat()`, dan inode-nya (`stat_ino`) dicocokkan; hasil PSS dibuang kalau PID sudah didaur ulang. Dua asersi uji yang rapuh diperbaiki. |
| `1.0.0-m25` | **Dialog "Application Error" saat mengetik di kotak cari sudah hilang.** `proc kabatask_petunjuk {}` tidak menerima argumen, padahal Tcl memanggil callback `trace variable` dengan tiga argumen — setiap perubahan `::cari` gagal dengan `wrong # args` dan Tk memunculkan kotak galat yang membekukan aplikasi. Prosedurnya sekarang `{args}` dan tidak lagi dipanggil dari trace (cukup dari penggambar). Selain itu galat latar tidak lagi menjadi dialog sama sekali: diganti `bgerror` yang menulis pesannya di bilah status, jadi salah ketik di skrip tidak bisa mengunci aplikasi. |
| `1.0.0-m24` | **Kolom Memori sekarang memakai PSS, bukan RSS.** RSS menghitung setiap halaman pustaka bersama (libc, libX11, GTK) penuh di semua proses yang memakainya — empat proses yang sama-sama memuat libc 2 MB melaporkan 8 MB padahal RAM-nya hanya 2 MB. PSS membagi halaman bersama ke tiap pemakainya, sehingga jumlah kolom memori seluruh proses = RAM yang benar-benar terpakai. Diukur di mesin ini: 4 proses Python → RSS 55,9 MB vs PSS 37,3 MB, jadi **18,6 MB (33%) dulu dihitung dobel**. PSS dibaca bergiliran (48 proses per detak, simpanan antar-detak supaya angka tidak berkedip), jadi aplikasi tetap ringan; kepala kolom bisa diklik untuk menghitung ulang seluruh tabel sekaligus. Sekalian diperbaiki: label petunjuk "Cari nama atau PID" tidak lagi menutupi teks yang diketik. |
| `1.0.0-m23` | **Kotak cari akhirnya menyaring.** Entry-nya tidak punya `-textvariable`, jadi `$::cari` yang dibaca penyaring tidak pernah terisi — bisa diketik, tidak berefek. Kini terhubung ke `::cari` lewat `trace`, sehingga mengetik, menempel, menghapus, dan huruf besar semuanya menyaring (dulu hanya `<KeyRelease>`). Bilah status menyebut jumlah hasil (`· cari sys: 4 cocok`) supaya pencarian tanpa hasil terlihat jelas, dan **Esc** mengosongkan kotak. Uji lama ikut diperbaiki: dulu ia menyetel `::cari` langsung sehingga lolos walau kotaknya rusak. |
| `1.0.0-m22` | **Tanda pilihan tidak lagi hilang pada baris berat.** Keluhan "mark biru hilang, biasanya saat pemakaian di atas 1 GB" ternyata bukan soal angka besar: baris seperti `firefox-bin (83112)` berubah menjadi `firefox-bin (3 proses)` ketika jumlah anggotanya berubah, dan pencocokan lama berpatokan pada PID di dalam teks. Pilihan kini disimpan sebagai **nama grup + PID**, dibuang hanya setelah 4 detak berturut-turut tidak ditemukan, dan **Akhiri tugas** mencari grup lewat nama — sebelumnya memakai indeks baris yang berubah tiap detak sehingga bisa berakhir menunjuk proses lain. Dua uji baru: tanda bertahan 6/6 detak, dan baris gabungan bisa ditandai. |
| `1.0.0-m21` | **Pintasan papan tuts ikut diperbaiki.** `Ctrl+Shift+Esc` di XFCE disimpan di kanal xfconf `xfce4-keyboard-shortcuts` (`/commands/custom/<Primary><Shift>Escape`), bukan di berkas `.desktop` — jadi mengganti menu saja tidak menyembuhkannya, dan menekan tombol itu memunculkan *"Failed to execute child process 'kabatask'"*. `kabatask-shortcut` kini membaca kanal itu, menampilkan entri yang masih menunjuk versi Python pada `status`, dan menimpanya pada `pasang` (perintah baru `tuts` untuk hanya itu). Nama tombolnya tidak diubah, hanya perintahnya. |
| `1.0.0-m20` | **Pintasan resmi menggantikan versi Python.** (a) Jendela mendaftar sebagai `tk`/`Tk`, bukan `KabaTask-C` — sekarang `argv0` diatur sebelum `Tk_Init` sehingga WM_CLASS = `kabatask-c`/`Kabatask-c`; (b) `.desktop` tidak punya `StartupWMClass`; (c) paket tidak menyatakan `Replaces/Conflicts kabatask` padahal biner tujuannya sama. Ditambah alat baru **`kabatask-shortcut`**. |
| `1.0.0-m19` | **Ikon baru** (detak nadi + pinguin Linux), sembilan ukuran. Dua bug: paket dulu hanya membawa ikon 16×16 (`break` setelah berkas pertama), dan jendela tidak memasang ikon sama sekali. |
