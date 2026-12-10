# Riwayat perubahan

Format mengikuti [Keep a Changelog](https://keepachangelog.com/id/1.1.0/);
versi memakai penomoran `1.0.0-mN` selama masih tahap penyesuaian.

> **English note** · This changelog is written in Indonesian. Every entry
> describes a real defect with its symptom and the fix; the three most recent
> releases are summarised in English at the end of
> [`README.en.md`](README.en.md#version-history).

## [1.0.0-m41] — 2026-11-27

### Beberapa label tidak ikut berganti bahasa

Dilaporkan dengan tangkapan layar: setelah menekan **EN**, tombol di sebelah
"Show system processes" tetap bertuliskan **"Akhiri tugas"**, dan kartu Disk
serta Network tetap memakai satuan **"MB/dtk"** dan **"kB/dtk"**.

Sebabnya dua, keduanya jenis yang sama: teks ditulis **harfiah** di skrip Tcl
sehingga tidak ada yang memperbaruinya.

| Tempat | Dulu | Sekarang |
| --- | --- | --- |
| Tombol akhiri | tidak pernah didaftarkan di `cmd_bahasa` | `T_akhiri[n]` diperbarui saat bahasa berganti |
| Satuan laju (6 tempat) | `"MB/dtk"`, `"kB/dtk"` harfiah | `T_satuan[2] = {"dtk", "s"}` |

Enam tempat itu: kartu atas Disk/Network, kartu halaman Kinerja Disk/Network,
teks puncak saat belum ada lalu lintas, dan tiga baris statistik kanan
(kecepatan, puncak).

### Uji yang menangkapnya

`tests/uji_ui.c` sekarang memeriksa **label satu per satu**, bukan hanya judul
kolom: tombol akhiri, kartu Disk/Network, dan kartu Kinerja Disk/Network harus
memuat `"End task"`, `"MB/s"`, `"kB/s"` saat bahasa Inggris dipilih. Uji ini
gagal 5 kali sebelum perbaikan — jadi bukan asersi yang dilonggarkan.

Selain itu seluruh teks widget (3 halaman × 2 bahasa, 390 nilai) dibandingkan
otomatis: tidak ada kata Indonesia yang tersisa di mode Inggris, dan tidak ada
kata Inggris di mode Indonesia.

### Dua bug lain yang ikut ketemu saat menguji ulang seperti GitHub

Karena harness lama hilang, aku menulis `alat/ci-lokal.py`: alat yang
**membaca `ci.yml`** dan menjalankan tiap langkah sebagai proses `bash`
tersendiri di dalam kontainer yang sama — bukan salinan tangan yang bisa
menyimpang. Menjalankannya langsung menemukan dua bug asli:

1. **Langkah 8 (`ldd | grep -q`) — SIGPIPE, pola yang sama seperti m40.**
   `grep -q` berhenti pada kecocokan pertama `libtk8.6`, `ldd` mati karena
   SIGPIPE, dan dengan `pipefail` langkahnya berhenti dengan
   "Biner tidak memakai libtcl8.6 dinamis" padahal `ldd` mencetaknya.
   Sekarang keluaran `ldd` disimpan sekali ke `/tmp/ldd.txt` lalu diperiksa
   dengan `grep -qF`.
2. **Uji PID membandingkan hal yang salah.** Model sengaja menamai proses
   KabaTask-C sendiri "KabaTask-C" (kategori `PK_KAT_SENDIRI`), tidak
   mengambil `/proc/<pid>/comm`. Uji lalu membandingkan `comm` dengan teks
   baris — di mesin tempat biner uji bernama `uji_ui` hasilnya selalu
   `uji_ui vs [KabaTask-C]`. Uji lokal dulu lolos hanya karena baris pertama
   bukan proses sendiri. Sekarang untuk baris itu yang diperiksa: PID-nya
   memang `getpid()` dan namanya memang "KabaTask-C".

### Bukti

| Uji | Hasil |
| --- | --- |
| `alat/ci-lokal.py` (16 langkah, kontainer ubuntu:22.04, `bash -eo pipefail` per langkah) | **semua lolos** |
| `make test` | 102 asersi lolos |
| `tests/uji_ui` | semua lolos (termasuk 5 asersi bahasa baru) |
| `make asan` | bersih |
| `-Wall -Wextra -Werror` | bersih |

Tangkapan layar sebelum/sesudah: `docs/bahasa-m41.png`.

## [1.0.0-m42] — 2026-11-27

### Suhu dan kipas CPU

Sampai m41 KabaTask-C hanya membaca suhu **GPU**. Suhu CPU tidak pernah
dibaca, padahal sumbernya jelas dan tanpa dependensi baru.

Sumber: `/sys/class/hwmon/*/name` + `temp*_input` + `fan1_input`.

| Sensor | Dipakai untuk |
| --- | --- |
| `coretemp` | Intel Core (per inti + package id) |
| `k10temp` | AMD Family 10h+ |
| `zenpower` | AMD Ryzen (di luar kernel resmi) |
| `k8temp`, `cpu_thermal`, `soc_thermal` | AMD K8 lama, SoC ARM |
| `acpitz` | **cadangan saja** — di banyak laptop ini sensor motherboard |

Tiga keputusan yang dipegang:

1. **Nama sensor selalu ditampilkan** bersama angkanya: `52 °C (coretemp)`.
   Tanpa itu, `acpitz` akan dikira suhu inti CPU padahal bukan.
2. **`acpitz` kalah dari sensor CPU sungguhan**, walaupun angkanya lebih
   tinggi dan nomor hwmon-nya lebih kecil.
3. **Nilai mustahil ditolak** (di luar −40…150 °C), dan kalau tidak ada sensor
   sama sekali yang ditulis **"tidak ada sensor"** — bukan angka karangan.

Dibaca tiap detak, jadi angkanya ikut berubah di layar.

### Uji

`tests/test_proc.c` membangun pohon hwmon **tiruan** (CI dan mesin pengembang
tidak punya sensor suhu) dan memeriksa enam kasus: saluran tertinggi dipakai,
`acpitz` tidak menang, `acpitz` sendirian tetap disebut namanya, nilai mustahil
ditolak, kipas terbaca, dan sensor bukan-CPU (`nvme`) diabaikan.

Catatan jujur: versi pertama uji ini gagal 3 kali karena **ujinya** memakai satu
pohon untuk semua kasus, sehingga sensor kasus sebelumnya masih ada. Yang salah
adalah ujinya, bukan kodenya; sekarang tiap kasus memakai pohon baru.

### Bukti

| Uji | Hasil |
| --- | --- |
| `make test` | 109 asersi lolos (saat m42) |
| `tests/uji_ui` | semua lolos |
| `make asan` | bersih |
| `-Wall -Wextra -Werror` | bersih |
| Tampilan nyata | `CPU temperature 52 °C (coretemp)`, `CPU fan 2400 RPM` |

## [1.0.0-m43] — 2026-11-27

### Suhu GPU terintegrasi Intel: dipinjam dari paket CPU, dengan label

Dilaporkan dengan tangkapan layar halaman GPU: **Suhu** dan **Kipas** kosong
(`—`) di laptop dengan Intel HD Graphics 620.

Sebabnya bukan bug, melainkan batas kernel: **hwmon i915 hanya dibuka untuk
kartu diskret** (DG1/DG2/Arc, kernel 6.12+). GPU terintegrasi tidak punya
`/sys/class/drm/cardN/device/hwmon` sama sekali.

Yang **tidak** dilakukan: menaruh suhu CPU di kolom suhu GPU seolah-olah itu
suhu GPU. Yang dilakukan: meminjam suhu **paket** CPU (saluran berlabel
`Package id 0` / `Tctl`), lalu menandainya:

```
Suhu: 47 °C (paket CPU)
```

Aturannya:

| Keadaan | Yang ditampilkan |
| --- | --- |
| Kartu punya hwmon sendiri (diskret/AMD) | `52 °C (amdgpu)` — sensor kartu |
| iGPU Intel tanpa hwmon | `47 °C (paket CPU)` — ditandai pinjaman |
| AMD tanpa sensor terbaca | `—` — **tidak** meminjam (amdgpu mestinya punya) |
| Tidak ada coretemp | `—` |

Suhu paket dipilih dari label, bukan dari nilai tertinggi: uji memakai
`Package id 0 = 49 °C` dan `Core 0 = 55 °C`, dan yang benar diambil **49**.

### Kenapa suhu & kipas GPU terintegrasi tetap "—"

Ini bukan kekurangan yang bisa ditambal:

- **Suhu GPU**: hwmon `i915` hanya dibuka untuk kartu **diskret** (DG1/DG2/Arc,
  kernel 6.12+). GPU terintegrasi tidak punya hwmon sama sekali, sehingga
  kolom Suhu memakai suhu **paket CPU** dan menandainya `(paket CPU)`.
- **Kipas GPU**: tidak ada `fan*_input` untuk iGPU di `/sys/class/hwmon`.
  Kipas laptop pendingin CPU dan GPU sekaligus dan dibaca driver EC sebagai
  satu angka — jadi angka kipas itu **kipas perangkat**, bukan kipas GPU.

## [1.0.0-m45] — 2026-11-27

### Kipas di halaman GPU

Diminta setelah halaman GPU menampilkan Suhu tetapi kolom **Kipas** masih `—`.

Sebabnya: `pk_read_gpuinfo()` hanya membaca `fan1_input` dari hwmon **kartu**,
dan GPU terintegrasi tidak punya hwmon sama sekali. Sementara itu laptop
seperti ThinkPad X270 hanya membuka **satu** `fan1_input` untuk seluruh
perangkat.

Yang dilakukan: kalau kartu tidak punya kipas sendiri, angka kipas
**perangkat** dipinjam dari driver EC — dan ditandai:

```
Kipas: 2800 RPM (kipas perangkat)
```

Yang **tidak** dilakukan: menamainya "kipas GPU". Di X270 satu kipas
mendinginkan CPU dan GPU sekaligus, jadi angka itu milik perangkat, bukan
milik kartu grafis. Menulis "kipas GPU" akan mengarang perangkat keras yang
tidak ada.

Kartu diskret tetap memakai kipasnya sendiri dari hwmon `amdgpu` (tanpa
tanda), karena di sana memang ada kipas per-kartu.

### Bukti

| Uji | Hasil |
| --- | --- |
| `make test` | 123 asersi lolos (4 baru) |
| `tests/uji_ui` | semua lolos |
| `make asan` | bersih |
| `-Wall -Wextra -Werror -D_FORTIFY_SOURCE=2` | bersih |
| Tampilan (sysfs X270) | `Suhu 45 °C (paket CPU)`, `Kipas 2800 RPM (kipas perangkat)` |

## [1.0.0-m44] — 2026-11-27

### Kipas selalu "—" karena dicari di sensor yang salah

Laporan lanjutan: **kipas CPU** tetap `—` setelah m42.

Sebabnya nyata: kipas hanya dibaca dari `fan1_input` di **sensor yang sama
dengan suhu CPU**. Padahal `coretemp` dan `k10temp` tidak pernah membuka
`fan*_input` — kipas di laptop dibaca oleh driver **embedded controller**
yang terpisah:

| Driver | Perangkat |
| --- | --- |
| `thinkpad` | ThinkPad (`fan1_input`, `fan2_input`) |
| `dell_smm` | Dell |
| `asus`, `acerhdf`, `hp` | Asus, Acer, HP |
| `applesmc` | MacBook |
| `nct6775`, `it87`, `f71882fg` | kipas desktop |

Sekarang seluruh `/sys/class/hwmon` disisir untuk `fan*_input` pertama yang
wajar, dengan urutan: driver EC lebih dulu, lalu sensor motherboard, lalu
apa pun. Nama driver asalnya ikut ditampilkan: `2900 RPM (thinkpad)`.

Kipas **0 RPM tidak ditampilkan sebagai angka** — itu bisa berarti kipas mati,
tetapi bisa juga sensor melaporkan nol karena mode pasif. Menampilkannya akan
membuat orang mengira ada kerusakan.

### Diverifikasi terhadap sysfs ThinkPad X270 yang sebenarnya

Pengguna mengirim isi `/sys/class/hwmon` mesinnya (ThinkPad X270). Isinya:

```
acpitz, pch_skylake, thinkpad (fan1_input, pwm1, pwm1_enable), coretemp, iwlwifi_1
```

Dengan pohon sysfs tiruan yang **persis** struktur itu, hasilnya:

| Halaman | Kolom | Nilai |
| --- | --- | --- |
| Kinerja › CPU | Suhu CPU | `47 °C (coretemp)` |
| Kinerja › CPU | Kipas CPU | `2800 RPM (thinkpad) · PWM 25%` |
| Kinerja › GPU | Suhu | `45 °C (paket CPU)` |

`thinkpad` TIDAK membuka `pwm1_input` — hanya `pwm1`. Sekarang keduanya
dicoba. Nilainya **hanya dibaca**: menulis `pwm1` di ThinkPad bisa melepas
kendali EC dan membuat kipas berputar tetap.

Persentase itu disebut **PWM**, bukan kecepatan: arti PWM bergantung kurva
kipas EC, jadi 25% PWM bukan berarti 25% putaran maksimum.

Kipas GPU tetap `—` dan itu sudah benar — X270 hanya membuka satu `fan1_input`
untuk seluruh perangkat.

### Bukti (akhir m44)

| Uji | Hasil |
| --- | --- |
| `make test` | 118 asersi lolos (15 baru sejak m42) |
| `tests/uji_ui` | semua lolos |
| `make asan` | bersih |
| `-Wall -Wextra -Werror -D_FORTIFY_SOURCE=2` | bersih |
| `alat/ci-lokal.py` (16 langkah) | **semua lolos** |

### Belum

- **Suhu per proses tidak ada di Linux** — sensor hwmon bersifat per-perangkat.
- **GPU per proses** (`/proc/<pid>/fdinfo` → `drm-engine-*`) belum dikerjakan;
  perlu kolom tabel baru, direncanakan untuk m45.

## [1.0.0-m40] — 2026-11-27

### Pemeriksaan isi `.deb` di CI tidak pernah benar-benar bekerja

CI m39 berhenti di langkah **Periksa isi .deb** dengan pesan yang membingungkan:

```
== isi:
./usr/bin/kabatask-c          <- berkas ini ADA di daftar
...
dpkg-deb: error: tar subprocess was killed by signal (Broken pipe)
Error: ./usr/bin/kabatask-c tidak ada di dalam paket
```

Berkasnya ada, tetapi diperiksa dengan pola:

```bash
dpkg-deb -c "$deb" | grep -q " $wajib$"
```

`grep -q` **berhenti pada kecocokan pertama**. `dpkg-deb` lalu kehabisan
pembaca di ujung pipe dan mati karena `SIGPIPE` ("Broken pipe"). Di bawah
`bash -e`, kegagalan itu dianggap kegagalan seluruh pemeriksaan — jadi berkas
pertama yang ditemukan dilaporkan "tidak ada".

Pola itu salah dua arah, dan bisa dibuktikan dalam satu detik:

| Pola | Hasil |
| --- | --- |
| `set -e` + `dpkg-deb \| grep -q` | selalu "lolos"/"gagal" menipu |
| `set -e` + `set -o pipefail` + pola sama | jujur: keluar 1 saat SIGPIPE |

**Perbaikan.**

1. `defaults.run.shell` kini `bash --noprofile --norc -eo pipefail {0}` —
   tanpa `pipefail`, setiap `perintah | grep -q` di seluruh workflow bisa
   menipu.
2. Daftar isi `.deb` dibaca **sekali** ke `/tmp/isi-deb.txt`, lalu diperiksa
   dengan `grep -qxF` (cocok persis, tanpa regex). Tidak ada lagi pipeline
   berulang yang memutus pembaca.
3. Berkas yang diperiksa bertambah: `24x24/apps/kabatask-proses.png` dan
   `/usr/share/kabatask-c/proses-umum.png` (ikon netral, m35).
4. Setiap berkas dilaporkan `OK`/`HILANG` satu per satu, jadi kalau gagal,
   namanya langsung terbaca.

### Kenapa lolos di pengujian lokal

Pengujian lokal kujalankan dengan `bash skrip.sh` — **tanpa** `-e` dan
**tanpa** `pipefail`, sehingga `set -e` + SIGPIPE tidak pernah terjadi. Uji
sekarang meniru CI: tiap langkah adalah proses `bash --noprofile --norc
-eo pipefail` tersendiri, di dalam kontainer `ubuntu:22.04` dengan 1 CPU dan
PID 1 bukan bash.

## [1.0.0-m39] — 2026-11-27

### Uji penandaan baris tidak lagi bergantung pada proses bernama `sleep`

CI m38 masih merah dengan **3 asersi**, semuanya di blok yang sama:

```
[GAGAL] baris proses bisa ditandai: pid=4091 baris=
[GAGAL] penandaan bertahan setelah 3 detak (tidak hilang): sebelum= sesudah=[g3]
[GAGAL] tanda dilepas otomatis setelah prosesnya berakhir: selection=[g2]
```

Uji itu mencari baris dengan teks yang memuat `(4091)`, padahal halaman
**Proses** hanya menampilkan `<nama> (N proses)` untuk baris gabungan. Di
mesin pengembang proses `sleep` muncul sebagai baris tunggal bernama `sleep`,
sehingga `(4091)` ada di teksnya. Di kontainer, `sleep` bisa tidak muncul
sebagai baris tersendiri — dan uji langsung gagal.

**Perbaikan: proses uji diberi nama sendiri yang unik.** Uji menyalin
`/bin/sleep` ke `/tmp/uji-tdr-<pid>` lalu menjalankannya. Dengan begitu:

- nama prosesnya (`uji-tdr-…`) tidak ada di daftar nama sistem, jadi tidak
  mungkin tersaring sakelar "Tampilkan proses sistem";
- barisnya dicari lewat **nama unik** itu, bukan lewat `(pid)`;
- uji memberi tahu sendiri kalau barisnya tidak muncul, beserta jumlah baris
  tabel saat itu — bukan gagal tanpa keterangan.

Dua cacat uji lain yang ikut ketahuan saat memperbaikinya:

1. **Proses uji adalah anak proses uji.** Setelah dibunuh, ia menjadi zombie
   dan barisnya tetap ada di tabel. `waitpid()` sekarang dipanggil supaya
   barisnya hilang seperti proses biasa.
2. Penghitung baris tidak dilaporkan saat baris **ditemukan**, sehingga pesan
   "0 baris tabel" menyesatkan. Sekarang jumlahnya selalu diisi.

### Cara menguji yang berubah

Sebelumnya uji-uji ini kulaporkan "hijau" padahal CI merah, karena pengujian
kulakukan di dalam **satu skrip bash** — semua langkah berbagi satu proses
induk. GitHub menjalankan tiap langkah sebagai proses terpisah dengan
PID 1 = `tail -f /dev/null`. Sekarang uji dijalankan seperti itu: kontainer
`ubuntu:22.04`, `--cpus=1`, PID 1 bukan bash, tiap langkah proses baru, dan
`tests/uji_ui` dijalankan 4 kali berturut-turut.

## [1.0.0-m38] — 2026-11-27

### CI merah di m37: empat asersi uji — dan satu bug nyata di `pk_masih_hidup`

CI m37 (yang akhirnya berjalan setelah m37 memperbaiki `container:`) gagal
dengan **4 asersi**. Keempatnya lolos di mesin pengembang, jadi ini soal
lingkungan — tetapi satu di antaranya membuka bug sungguhan.

```
[GAGAL] Akhiri tugas menghentikan proses (SIGTERM): rc=0 hidup=1
[GAGAL] baris proses bisa ditandai: pid=4087 baris=
[GAGAL] penandaan bertahan setelah 3 detak (tidak hilang): sebelum= sesudah=[g3]
[GAGAL] tanda dilepas otomatis setelah prosesnya berakhir: selection=[g2]
```

**Bug nyata: zombie dianggap hidup.** `pk_masih_hidup()` hanya memeriksa
apakah `/proc/<pid>` ada. Folder itu **masih ada untuk proses zombie**. Di
kontainer, PID 1 sering bukan init yang memungut anak yatim, sehingga `sleep`
yang sudah di-SIGTERM menggantung sebagai zombie selamanya:

| | sebelum m38 | m38 |
| --- | --- | --- |
| `/proc/<pid>` ada | dianggap hidup | diperiksa `/proc/<pid>/stat` |
| proses zombie (`Z`) | dianggap hidup → SIGTERM tampak gagal | dianggap **sudah mati** |

Sekarang `pk_masih_hidup()` membaca kolom `state` dari `/proc/<pid>/stat`
(mengambil `)` **terakhir**, karena nama proses boleh memuat kurung) dan
mengembalikan 0 untuk `Z`, `X`, atau `x`. Asersi baru di `tests/test_proc.c`
membuat zombie sungguhan (fork, anak `_exit`, induk sengaja tidak `wait`) dan
membuktikan hasilnya 0 — sekaligus membuktikan anak yang benar-benar berjalan
tetap 1.

**Tiga asersi lain: waktu tunggu terlalu pendek.** Di mesin lambat,
`sh -c 'exec sleep 60'` belum tentu sudah berganti nama menjadi `sleep`
dalam 400 ms:

- uji "Akhiri tugas" kini menunggu sampai `/proc/<pid>/comm` berisi `sleep`
  (sampai 4 detik), bukan menebak 1,2 detik;
- SIGTERM diberi waktu sampai 3 detik sebelum dinyatakan gagal, lalu
  `SIGKILL` supaya proses uji tidak tertinggal;
- uji penandaan baris menunggu hal yang sama sebelum mencocokkan `(pid)` di
  teks baris, dan batas putarannya dinaikkan 8 → 20.

**Bukti.** Isi 13 langkah CI dijalankan di kontainer `ubuntu:22.04` dengan
**PID 1 = bash** (kondisi yang memicu kegagalan): semua lolos, dan
`tests/uji_ui` dijalankan **3 kali berturut-turut** tanpa satu pun zombie
tertinggal. Di mesin pengembang: `make test` 102 asersi, `asan` bersih,
`-Werror` bersih, uji UI lolos.

## [1.0.0-m37] — 2026-11-27

### CI dan Rilis benar-benar berjalan di kontainer Ubuntu 22.04

Nama job berbunyi "Ubuntu 22.04 di kontainer", tetapi tidak ada satu pun
`container:` di kedua workflow — hanya `runs-on: ubuntu-22.04`. Runner
berlabel itu **tidak menjamin** isinya 22.04: runner bisa membawa pustaka Tcl
8.6.16 (dari 24.04) sementara `/usr/share/tcltk` di image-nya dari 22.04
(`init.tcl` meminta `exactly 8.6.12`). Gejalanya **persis bug m32** yang
membuat aplikasi tidak bisa dibuka:

```
version conflict for package "Tcl": have 8.6.16, need exactly 8.6.12
```

Sekarang `ci.yml` dan `rilis.yml` memakai `container: ubuntu:22.04`, sehingga
pustaka, header, skrip Tcl, dan glibc (2.35) selalu dari rilis yang sama.
Langkah `apt-get` di dalam kontainer memakai `apt-get`, bukan `sudo apt-get`
(kontainer berjalan sebagai root).

### Catatan rilis otomatis dari CHANGELOG

Sebelumnya `body:` di `rilis.yml` berbunyi "Lihat CHANGELOG.md untuk rincian
perubahan" — halaman rilis jadi tanpa isi. Sekarang catatan diambil dari
bagian versi terkini di `CHANGELOG.md` (atau `CATATAN-RILIS.md` bila ada),
lalu ditambah blok **Pasang**. Rilis m36 sebelumnya terbit dengan catatan
pendek; m37 sudah lengkap.

### Langkah warisan era Tk statis dihapus dari workflow rilis

`make skrip` dan `make tcl-versi` memaksa paket skrip Tcl versi tertentu.
Sejak m31 Tk/Tcl dilink **dinamis**, jadi skrip pustaka selalu satu paket
dengan pustakanya — memaksanya justru sumber bug m32. Yang tersisa hanya
pemeriksaan `--tcl` yang membuktikan statusnya `cocok`.

### Tiga langkah pemeriksaan baru di CI

- `Tabel proses terisi dan memakai PSS` — memastikan `tests/uji_ui` benar-benar
  dijalankan (bukan dilewati karena `DISPLAY`) dan melaporkan lolos.
- `Periksa isi .deb` kini juga menuntut `24x24/apps/kabatask-proses.png`
  (ikon netral baris proses, m35) ada di dalam paket.
- `Pasang perkakas` mencetak versi `libtcl8.6`/`libtk8.6` di kontainer, supaya
  kalau suatu saat bukan 8.6.12, sebabnya terbaca di log.

### Uji antarmuka dibuat tahan lingkungan (CI merah ditemukan & diperbaiki)

Menjalankan langkah CI di kontainer `ubuntu:22.04` sungguhan mengungkap **5
asersi merah** yang tidak pernah terlihat karena CI m35/m36 tidak berjalan:

| Asersi lama | Kenapa merah |
| --- | --- |
| `tabel terisi setelah detak pertama` (`> 5`) | kontainer hanya menjalankan 4 proses, jadi tabel 4 baris — benar, tapi ambangnya tetap |
| `mengetik 'ssh' menyaring tabel` | tidak ada proses bernama `ssh` di kontainer |
| `gambar ulang tidak menumpuk` (`> 5`) | ambang sama |
| `kembali ke Proses, tabel terisi lagi` (`> 5`) | ambang sama |
| `pemetaan ikon aplikasi terbaca` (`> 0`) | image `ubuntu:22.04` polos tidak punya satu pun `.desktop` |

Perbaikannya bukan melonggarkan angka, tetapi menguji hal yang benar:

- jumlah baris dibandingkan dengan jumlah proses nyata di `/proc`
  (`semua > 0 && semua >= proses_nyata / 4`);
- kata yang diketik di kotak cari diambil dari **nama baris pertama tabel**
  (`-text`), jadi penyaring diuji untuk lingkungan apa pun;
- pemetaan ikon menuntut `> 0` **hanya kalau** ada berkas `.desktop`;
  kalau tidak ada, yang diuji adalah peta kosong tapi tidak rusak;
- ikon KabaTask-C sendiri dicek dengan syarat yang sama (paket terpasang
  atau tidak) — di CI, uji berjalan sebelum paket dipasang.

Satu jebakan Tk ikut tercatat: kolom `#0` tidak bisa ditulis lewat
`set ... #0` (`Display column #0 cannot be set`); harus `item ... -text`.

### README: tangkapan layar ketiga

`docs/proses-ikon.png` — halaman Proses dengan ikon aplikasi di setiap baris,
RAM 72 %, 216 proses. Ditambahkan ke `README.md` dan `README.en.md`.

## [1.0.0-m36] — 2026-11-27

### Memori bocor ±400 KB tiap detak (RSS naik terus sampai RAM habis)

Dilaporkan pengguna: "naik terus penggunaan RAM-nya, ini kenapa ada yang
bocor?". Bukan salah baca — diukur langsung dari `/proc/<pid>/status` pada
biner m35:

| detik | PSS | RssAnon | RssFile |
| --- | --- | --- | --- |
| 0 | 374 KB | 7,8 MB | 8,2 MB |
| 60 | 35,6 MB | 19,3 MB | 8,2 MB |
| 180 | 83,8 MB | 48,9 MB | 8,2 MB |

`RssAnon` naik lurus sementara `RssFile` **tetap** → alokasi heap yang tidak
pernah dilepas, bukan memori berkas.

**Penyebab.** Cache ikon di `src/ui.c` menulis:

```tcl
set peta $::kabatask_ikon_peta      ;# Tcl MENYALIN dict
...
dict set peta $jalur $tag           ;# hanya mengubah salinan lokal
```

`set` pada dict di Tcl menyalin nilainya. Perubahan pada `peta` tidak pernah
kembali ke variabel global, jadi cache **tidak pernah terisi**. Akibatnya
setiap detak (1 detik) membuat satu `photo image` baru untuk **setiap baris
tabel** — 82 gambar/detik. Objek Tk itu tetap terdaftar di interp, jadi bukan
"leak" menurut LeakSanitizer, tetapi tidak pernah dipakai ulang.

**Perbaikan.** `kabatask_ikon` merujuk variabel globalnya langsung
(`dict exists $::kabatask_ikon_peta`, `dict set ::kabatask_ikon_peta`).

**Hasil sesudah perbaikan** — 4 menit berjalan, PSS **datar**:

| detik | 0 | 30 | 60 | 120 | 180 | 240 |
| --- | --- | --- | --- | --- | --- | --- |
| PSS | 516 KB | 10,5 MB | 10,5 MB | 10,5 MB | 10,5 MB | 10,5 MB |

**Uji regresi** ditambahkan ke `tests/uji_ui.c`: tiga detak tambahan tidak
boleh menambah jumlah `image names`, dan isi cache ikon harus > 0.

## [1.0.0-m35] — 2026-11-27

### Ikon aplikasi di setiap baris tabel proses

Halaman **Proses** kini menampilkan ikon aplikasi di kiri nama, seperti
pengelola tugas lain. Ikon diambil dari berkas `.desktop` aplikasi, bukan
ditebak dari nama proses.

| Bagian | Perubahan |
| --- | --- |
| `src/ikon.c` (baru) | memindai `/usr/share/applications/*.desktop`, membaca `Icon=`, `Exec=`, dan `StartupWMClass=`, lalu mencocokkannya dengan nama proses |
| `src/ui.c` | satu `photo image` per jalur berkas (`kabatask_ikon` dengan cache dict), dipasang lewat `item ... -image` pada kolom Nama |
| `ikon/proses-umum-24.png` | ikon netral untuk proses yang tidak punya `.desktop` (mis. daemon, `bash`, `node`) — kotak jendela abu-abu, bukan tebakan |
| `tests/uji_ui.c` | uji regresi: peta ikon, pencarian nama, dan **setiap baris terlihat punya gambar** |

### Cacat yang ditemukan dan diperbaiki dalam proses ini

1. **Aplikasi tidak pernah membuka jendela.** Perintah Tcl untuk
   `proc kabatask_ikon {jalur} {…}` tidak diakhiri `;`, sehingga perintah
   berikutnya menempel pada penutup blok dan Tcl berhenti dengan
   `extra characters after close-brace`. Tidak ada jendela, tanpa pesan.
   Diperbaiki; kini skrip diperiksa tiap perintah saat uji.
2. **Baris tanpa ikon padahal ikon "ketemu".** `ikon_cari()` mengembalikan
   jalur `.xpm` (mis. `/usr/share/pixmaps/python3.13.xpm`), sedangkan Tk 8.6
   di Mint 22.3 menolak berkas itu (`couldn't recognize data in image file`).
   Sekarang **hanya `.png`** yang diterima, termasuk untuk `Icon=` berupa
   jalur absolut, dan kegagalan pemuatan ikon dicetak bila `KABATASK_DEBUG`
   diset — tidak lagi hilang diam-diam di dalam `catch`.
3. **Uji memori rapuh.** Angka kolom Memori dibandingkan dengan PSS yang
   dibaca beberapa saat kemudian; proses uji masih bertumbuh saat memuat
   `.desktop`, jadi selisih 0,2 MB bisa muncul dari pertumbuhan itu, bukan
   dari tabel. Kini PSS dibaca sebelum **dan** sesudah detak, lalu yang
   terdekat yang dipakai — dengan catatan angkanya di pesan uji.

### Hasil uji

`make test` → **116 asersi lolos** (sebelumnya 90), `asan: bersih`.

## [1.0.0-m34] — 2026-11-27

### Tangkapan layar di README diperbarui

Dua tangkapan layar asli dari mesin pengguna (Mint 22.3, i7-7600U)
menggantikan seluruh gambar lama:

| Berkas | Isi |
| --- | --- |
| `docs/proses.png` | halaman Proses: kolom **Memori (PSS)**, 220 proses, 200 grup |
| `docs/kinerja.png` | halaman Kinerja: CPU 25 % / 3553 MHz, memori 56 %, disk, jaringan, GPU |

Perubahan:

- Keempat gambar di bagian "Tangkapan layar" (proses, kinerja, tentang, GPU)
  diganti dua gambar berukuran penuh, bukan lagi tabel dua kolom.
- Enam berkas gambar lama dihapus (`tentang.png`, `gpu.png`, `cari-bekerja.png`,
  `pilihan-bertahan.png`, `pss-dibagi.png`, `tanpa-dialog.png`) karena tidak
  dirujuk lagi. Ukuran folder `docs/` turun dari 384 KB menjadi 156 KB.
- Setiap gambar diberi keterangan singkat (PSS vs RSS pada halaman Proses).
- `README.md` dan `README.en.md` sama isinya.

### Kebersihan repo

`tests/uji_ui` adalah **biner hasil build** yang ikut ter-commit sejak lama
(seperti `tests/test_proc` dan `tests/banding` yang sudah masuk `.gitignore`).
Sekarang dimasukkan ke `.gitignore` dan dikeluarkan dari repo; kode sumbernya
(`tests/uji_ui.c`) tetap ada dan dibangun oleh `make`.

## [1.0.0-m33] — 2026-11-27

### Aplikasi tidak bisa dibuka di Mint 22.3 (bug m32)

Laporan pengguna: **m32 dipasang, jendela tidak pernah muncul.** Direproduksi
persis seperti ini:

```
$ kubatask-c
Tcl_Init gagal: Can't find a usable init.tcl
/tmp/kabatask-c-skrip-1000/tcl8.6/init.tcl: version conflict for package "Tcl":
have 8.6.16, need exactly 8.6.12
```

Sebabnya: paket m32 membawa salinan skrip Tcl dari **distro tempat .deb
dibangun** (Ubuntu 22.04 → Tcl 8.6.12), lalu menyetel `KABATASK_TCL_LIB` ke
folder itu **tanpa memeriksa versi**. Di Mint 22.3 (basis 24.04) pustakanya
8.6.16 → Tcl menolak → aplikasi mati sebelum jendela dibuat.

Kenapa uji saya lolos: biner diuji di sandbox dengan Tcl 8.6.16 **tanpa paket
terpasang**, lalu di chroot 22.04 **dengan** paket 22.04 — keduanya kebetulan
konsisten. Kombinasi "paket 22.04 + mesin 24.04" tidak pernah diuji.

### Perbaikan

1. **Skrip bawaan hanya dipakai kalau versinya TERBUKTI cocok.** `main.c`
   membaca `package require -exact Tcl/Tk <versi>` dari folder bawaan dan
   membandingkannya dengan `Tcl_GetVersion()`; kalau beda, folder itu
   **dibiarkan** dan Tcl memakai bawaannya sendiri (satu paket dengan pustaka
   dinamis → pasti cocok). `versi_diminta_berkas()` diekspor dari `tkwrap.c`.
2. **Paket berhenti membawa skrip Tcl/Tk sama sekali.** Karena biner memakai
   libtcl8.6/libtk8.6 dinamis, skrip yang benar sudah ada di mesin pengguna dan
   satu paket dengan pustakanya. Menyalin skrip sendiri hanya menambah
   kemungkinan salah. Ukuran paket ikut turun.

3. **CI mendapat uji regresi** ("Paket tidak boleh memaksakan skrip Tcl versi
   lain"): paket ditolak kalau masih membawa `skrip.tar.gz`, lalu dipasang dan
   dibuktikan (a) `--tcl` melaporkan cocok, (b) skrip yang dipakai bukan dari
   folder sementara (artinya milik sistem), (c) jendela benar-benar terbuka.

### Bukti — kombinasi yang dulu terlewat

| Kondisi | Hasil |
| --- | --- |
| paket LAMA m32 (skrip 8.6.12) + Tcl sistem 8.6.16 | **mati**: `version conflict` — bug yang dilaporkan |
| paket m33 + Tcl sistem 8.6.16 (gaya Mint 22.3) | `--tcl` cocok, **jendela hidup (124)**, uji antarmuka lolos |
| paket m33 + Tcl 8.6.12 (chroot 22.04) | `--tcl` cocok, **jendela hidup (124)** |
| paket m33 dengan skrip bawaan versi lain | skrip bawaan **tidak dipakai**, Tcl memakai bawaannya |
| uji regresi CI dijalankan lokal (paket terpasang) | semua 4 pemeriksaan **OK**; dengan paket m32 lama, pemeriksaan pertama **gagal** (sesuai maksud) |

Uji lengkap: `make test` **100 asersi** (sandbox) / **220 asersi** (chroot
jammy), `uji-fortify: bersih`, `asan: bersih`, uji antarmuka lolos di keduanya,
`GLIBC_2.34`. Ukuran `.deb` turun dari 1,25 MB ke **±0,42 MB** karena skrip
Tcl tidak lagi dikemas.

Catatan: percobaan pertama uji regresi saya salah rancang — ia memaksa **skrip
sistem** ke versi lain, dan pada kondisi itu Tcl mustahil init. Uji diperbaiki
agar mengunci hal yang benar: paket memakai skrip milik sistem.

## [1.0.0-m32] — 2026-11-27

### CI m31 merah di langkah yang sudah usang — bukan kode yang salah

```
Run if ldd bin/kabatask-c | grep -E 'libtk|libtcl'; then
  libtk8.6.so => /lib/x86_64-linux-gnu/libtk8.6.so
  libtcl8.6.so => /lib/x86_64-linux-gnu/libtcl8.6.so
Error: Biner masih bergantung pada libtk/libtcl dinamis
```

Langkah itu warisan era Tk **statis** (m1–m30): dulu ia benar, sekarang justru
kebalikan dari yang diinginkan. Ia menghukum persis hal yang m31 perbaiki.

Kabar baiknya ada di tangkapan layar yang sama: runner memakai
**kontainer ubuntu:22.04**, dan seluruh langkah sesudahnya **lolos** —
tes sampler, AddressSanitizer, "Samakan versi skrip Tcl/Tk", dan
**Uji antarmuka di X virtual**. Jadi mekanisme bawaan (kontainer 22.04 +
pemilihan skrip yang versinya cocok) memang bekerja di infrastruktur GitHub;
m31 cuma tertahan satu langkah lama.

### Perbaikan
- Langkah CI diganti menjadi **"Pastikan libtk/libtcl DINAMIS dan versinya
  cocok"**: memastikan `libtk8.6`/`libtcl8.6` benar-benar dipakai **dan**
  `kabatask-c --tcl` melaporkan `status : cocok`. Jadi bukan hanya
  "tidak ada pustaka dinamis", tetapi "ada dan pasangannya benar".
- Komentar `Makefile` yang masih menyebut "Tk dilink statis" diperbarui.
- Ukuran `.deb` m31 saya tulis "±1,25 MB (skrip 0,83 MB)" — itu **keliru**:
  paket m31 yang saya kirim 1.248.772 bita dan skripnya **tersimpan utuh**
  (833.427 bita), bukan terkompres. Angka di sini yang benar.

### Bukti kedua cabang langkah CI
| Kondisi | Hasil langkah |
| --- | --- |
| sistem nyata (pustaka & skrip 8.6.16) | `OK: libtk8.6/libtcl8.6 dinamis` + `OK: pustaka dan skrip Tcl/Tk satu versi`, kode 0 |
| `init.tcl` dipaksa 8.6.12 | `::error::Pustaka skrip Tcl/Tk tidak cocok…`, kode 1 |

Sesudah uji itu, `libtcl8.6` dipasang ulang supaya sandbox kembali ke 8.6.16.

### Hasil uji
| Lingkungan | Hasil |
| --- | --- |
| mesin uji (Tcl 8.6.16) | `make test` **114 asersi**; fortify bersih; asan bersih; uji antarmuka lolos |

Kode C tidak berubah sejak m31 (yang berubah hanya langkah CI, satu komentar
Makefile, dan dokumen), sehingga bukti chroot jammy m31 — `make test`
**242 asersi**, asan bersih, `.deb` dipasang lalu dijalankan — tetap berlaku
untuk biner yang sama.

## [1.0.0-m31] — 2026-11-27

Dua bug nyata, keduanya ditemukan karena log CI m30 memperlihatkan angka yang
saling bertentangan: **yang dilink 8.6.16, skrip sistem 8.6.12**.

### Bug 1 — memilih folder skrip itu menambal, bukan menyelesaikan

Selama empat rilis (m27–m30) saya berusaha membuat biner *menyesuaikan diri*
dengan skrip yang ada di mesin. Itu tidak akan pernah selesai: mesin bisa punya
header Tcl dari satu versi dan pustaka Tcl dari versi lain (runner: header
8.6.16, `/usr/share/tcltk` 8.6.12). Dan skrip versi lain **tidak bisa dipaksa**
— dibuktikan: Tcl menolak dengan `version conflict`.

Akar masalahnya: Tk/Tcl **dilink statis**. Akibatnya `.deb` pun membawa
pustaka skrip yang diambil dari "folder pertama yang ada" — bisa beda versi
dengan biner di dalamnya.

**Perbaikan:** Tk/Tcl **dilink dinamis** (`libtcl8.6`, `libtk8.6`).
Pustaka dan skrip pustaka datang dari paket yang sama, dipasang dpkg
bersamaan, jadi versinya **dijamin** cocok — di mesin pengguna mana pun.

- biner: 2.768.706 → **132.688 bita** (statis → dinamis)
- `.deb`: 2.763.014 → **±1,25 MB** (skrip disimpan terkompres, 0,83 MB)
- glibc tertinggi yang dituntut: 2.35 → **2.34**
- `Depends` menyebut `libtcl8.6`, `libtk8.6`
- `tcl_library`/`tk_library` **hanya** diisi kalau folder itu terbukti cocok;
  selain itu dibiarkan kosong supaya Tcl memilih bawaannya sendiri. Berhenti
  menebak sama sekali.
- `paket/deb.sh` memilih folder skrip **berdasarkan versi biner** (dibaca dari
  `kabatask-c --tcl`) dan **menolak** membangun kalau tidak ada yang cocok —
  lebih baik berhenti daripada mengirim `.deb` yang pasti rusak.
- `make periksa-versi`: berhenti dengan pesan jelas kalau header Tcl dan
  pustaka `libtcl8.6` di mesin build berbeda versi.

### Bug 2 — angka memori berkedip PSS → RSS

Ditemukan saat menguji ulang setelah perubahan di atas:

```
[GAGAL] angka memori tidak berkedip PSS/RSS antar detak:
        4 detak: terkecil 7.5M terbesar 14.6M (PSS acuan 7.5M)
```

Penyebabnya: PSS hasil **pembacaan penuh** (`pk_pss_penuh`, mis. sesudah kepala
kolom Memori diklik) tidak ikut disimpan ke simpanan antar-detak. Detak
berikutnya hanya membaca sebagian proses (anggaran per detak), sehingga proses
yang tidak kebagian kembali ber-`pss = 0` — dan kolomnya melompat ke RSS
(7,5 MB → 14,6 MB). Ini persis kelas bug yang diminta diperbaiki sejak m24.

**Perbaikan:** `pk_simpan_pss()` dipanggil di **dua** tempat — sesudah
`pk_detak` dan sesudah `pk_pss_penuh` (lewat `pk_hitung_ulang_mem`).

### Hasil uji (m31)

| Lingkungan | Hasil |
| --- | --- |
| mesin uji (Tcl 8.6.16, header=pustaka) | `make test` 106 asersi; uji antarmuka **lolos 3× berturut** (7,0–7,5M) |
| chroot jammy (Tcl 8.6.12) | `make test` **234 asersi**; asan bersih; uji antarmuka lolos; `GLIBC_2.34`; `.deb` 1.248.708 bita |
| chroot jammy, **`.deb` dipasang lalu dijalankan** | `dpkg -i` bersih; `kabatask-c --versi`; `--tcl` → cocok; jendela hidup (kode 124); **uji antarmuka lolos** |

## [1.0.0-m30] — 2026-11-27

### Kenapa m29 tetap gagal

Log CI m29 memperlihatkan pesan yang sama persis, artinya `/usr/share/tcl8.6`
**tidak ada** di runner — dugaan saya di m29 salah lagi. Tiga rilis berturut-turut
saya mencoba menebak isi mesin CI, dan itu cara yang tidak akan selesai.

Saya berhenti menebak dan menguji batas kerasnya:

```
$ KABATASK_TCL_LIB=/usr/share/tcltk/tcl8.6 ./bin/kabatask-c   # skrip 8.6.12, dilink 8.6.16
/usr/share/tcltk/tcl8.6/init.tcl: version conflict for package "Tcl":
have 8.6.16, need exactly 8.6.12
```

**Tidak bisa dipaksa.** Kalau sistem tidak menyediakan skrip dengan versi yang
sama dengan pustaka yang dilink, tidak ada jalur kode yang bisa menolong. Jadi
masalahnya bukan "cari folder yang cocok" — melainkan **versi Tcl di runner
tidak sama dengan versi yang dipakai membangun**.

### Perbaikan: samakan versinya, lalu buktikan

- **`make skrip`** — memasang paket skrip Tcl/Tk yang versinya sepadan dengan
  pustaka yang dilink (persis dulu: `libtcl8.6=$(versi)`, lalu seri:
  `tcl8.6 tk8.6`), kemudian **membuktikan hasilnya** lewat `kabatask-c --tcl`.
  Kalau tidak ada paket yang sepadan, target ini **gagal** dengan sebab yang
  terbaca, bukan menyerahkan kegagalan ke uji antarmuka.
- **`kabatask-c --tcl`** — satu perintah diagnostik: versi Tcl/Tk yang dilink,
  folder skrip yang dipilih, dan status cocok/tidak. Dipakai CI, jadi
  jawabannya ada di log.
- **Kedua workflow** (`ci.yml` dan `rilis.yml`) menjalankan `sudo make skrip` +
  `make tcl-versi` **sebelum** uji antarmuka, sehingga kegagalan versi muncul
  sebagai pesan jelas di langkahnya sendiri.

### Bukti

| Lingkungan | Hasil |
| --- | --- |
| mesin uji (Tcl 8.6.16) | `make skrip` → cocok; `make test` 107 asersi; uji antarmuka lolos |
| chroot jammy (Tcl 8.6.12) | `make skrip` → cocok; `make test` **230 asersi**; asan bersih; **uji antarmuka lolos**; `GLIBC_2.35` |
| apron: skrip dipaksa 8.6.12 + paket 8.6.16 tak tersedia | `make skrip` **gagal dengan sebab terbaca**; `--tcl` melaporkan `TIDAK ADA folder yang cocok (yang ada: 8.6.12)` |

### Yang tidak diubah
Pemilih folder skrip (`tk_cari_skrip`) tetap ada dan tetap memilih folder yang
versinya cocok — itu benar dan berguna kalau sistem menyediakan beberapa versi.
Yang berubah: CI tidak lagi **bergantung** pada kebetulan itu.

## [1.0.0-m29] — 2026-11-27

### Perbaikan m28 belum menyelesaikan masalahnya

```
UJI TIDAK BISA JALAN: pustaka skrip Tcl tidak cocok
  Tcl yang dilink : 8.6.16
  init.tcl sistem : versi 8.6.12
```

Pesan barunya bekerja — tetapi justru menunjukkan bahwa **pemilih folder yang
saya tulis di m28 menyerah terlalu cepat**. Urutan kandidatnya menaruh salinan
bawaan paket (`/usr/lib/kabatask-c/tcl8.6`) di depan, padahal di runner ada
folder sistem yang **versinya cocok**: paket Tcl 8.6.16 dari Ubuntu 24.04
memasang skripnya di `/usr/share/tcl8.6`, sementara `/usr/share/tcltk` berisi
skrip lama 8.6.12. Karena kandidat pertama (8.6.12) tidak cocok dan folder
`/usr/share/tcl8.6` tidak ada di daftar, fungsi melaporkan "tidak ada yang
cocok" — dan uji antarmuka berhenti.

### Perbaikan
- Kandidat folder **sistem didahulukan**, dan `/usr/share/tcl8.6` serta
  `/usr/share/tk8.6` masuk daftar (di situ distro baru memasang skripnya).
  Salinan bawaan paket tetap ada sebagai **cadangan terakhir**.
- Pesan galat tetap seperti m28: menyebut versi dilink dan versi sistem.

### Dibuktikan dengan menirukan kondisi runner
Lingkungan uji disetel supaya **persis** seperti runner: `init.tcl` 8.6.12 di
`/usr/share/tcltk`, skrip 8.6.16 di `/usr/share/tcl8.6`, biner dilink 8.6.16.

| Yang diperiksa | m28 | m29 |
| --- | --- | --- |
| pemilih folder | menyerah ("tidak ada yang cocok") | memilih `/usr/share/tcl8.6` (8.6.16) |
| biner `kabatask-c` | keluar sebelum jendela tampil | **hidup sampai timeout (kode 124)** |
| `tests/uji_ui` | gagal: "pustaka skrip Tcl tidak cocok" | **semua uji antarmuka lolos** |

Kasus sebaliknya juga diuji: semua folder dipaksa 8.6.12 → biner dan uji
menolak dengan pesan yang jelas (bukan diam-diam salah).

### Dua workflow, bukan satu
`ci.yml` **dan** `rilis.yml` sama-sama menjalankan `make uji-ui`. Yang gagal
setelah m28 adalah `rilis.yml` (dipicu oleh tag) — sebelumnya hanya `ci.yml`
yang saya periksa. Keduanya sekarang memakai Makefile dan pemilih versi yang
sama, ditambah langkah diagnostik yang mencetak versi `init.tcl`/`tk.tcl`
sebelum uji antarmuka berjalan.

### Catatan cara uji
Saya sempat mencoba membuat workflow berjalan di dalam kontainer `ubuntu:22.04`.
Rencana itu **dibatalkan**: di dalam kontainer, langkah-langkah memakai `sudo`
dan `git` yang kelakuannya berbeda dari runner, dan saya tidak bisa membuktikan
rencana itu bekerja dari sini. Perbaikan yang dipakai adalah yang bisa
dibuktikan: memilih folder skrip yang benar, diuji di kedua lingkungan.

### Hasil uji
| Lingkungan | Hasil |
| --- | --- |
| mesin uji (Tcl 8.6.16 dilink, skrip 8.6.16) | `make test` **103 asersi**, uji antarmuka lolos |
| chroot jammy (Tcl 8.6.12 dilink, skrip 8.6.12) | `make test` **218 asersi**, asan bersih, **uji antarmuka lolos**, `GLIBC_2.35` |
| tiruan runner (8.6.16 dilink, skrip campur 8.6.12/8.6.16) | biner hidup, **uji antarmuka lolos** |

## [1.0.0-m28] — 2026-11-27

### Uji antarmuka gagal di CI: versi Tcl tidak cocok

```
Tcl_Init: Can't find a usable init.tcl in the following directories:
  /usr/share/tcltk/tcl8.6/init.tcl: version conflict for package "Tcl": have 8.6.16, need exactly 8.6.12
make: *** [Makefile:96: uji-ui] Error 1
```

Biner ini membawa Tcl/Tk **statis** (supaya di mesin pengguna tidak perlu paket
tambahan), tetapi skrip pustakanya — `init.tcl`, `tk.tcl` — tetap dibaca dari
sistem. Runner `ubuntu-22.04` ternyata bisa membawa pustaka Tcl dari rilis lain
(8.6.16 dari 24.04) sementara `/usr/share/tcltk` di image-nya dari 22.04
(`init.tcl` meminta "exactly 8.6.12"). Tcl menolak campuran itu mentah-mentah.

Sebelumnya `tests/uji_ui.c` **menanam** jalur `/usr/share/tcltk/tcl8.6` dan
`src/main.c` memakai folder pertama yang ada — keduanya tanpa memeriksa versi.

### Perbaikan
- **`tk_cari_skrip()`** (di `tkwrap.c`): memilih folder pustaka skrip yang
  **versinya cocok** dengan `Tcl_GetVersion()`. Setiap kandidat diperiksa isi
  `package require -exact Tcl <versi>`-nya, bukan sekadar keberadaan berkasnya.
  Kandidat: `/usr/lib/kabatask-c`, `/usr/share/tcltk`, `/usr/lib`,
  `/usr/local/lib`, dan seterusnya — untuk Tcl maupun Tk.
- **Pesan galat yang jelas** kalau tidak ada yang cocok, bukannya
  "Can't find a usable init.tcl":

  ```
  Pustaka skrip Tcl tidak cocok dengan Tcl yang dilink statis
    dilink : 8.6.16
    sistem : 8.6.12
  Pasang paket yang sepadan, misalnya: sudo apt install tcl8.6 tk8.6
  ```

  `tests/uji_ui` memakai pemilih yang sama, jadi kegagalan versi dilaporkan
  sebagai masalah konfigurasi — bukan sebagai uji yang gagal secara misterius.
- **CI membangun di dalam kontainer `ubuntu:22.04`.** Dengan begitu Tcl yang
  dilink dan `init.tcl` yang dibaca selalu dari rilis yang sama, dan glibc yang
  dipakai tetap 2.35 sesuai janji README. Ada langkah baru "Pastikan ini Ubuntu
  22.04" dan langkah diagnostik yang mencetak versi `init.tcl`/`tk.tcl` sebelum
  uji antarmuka berjalan.

### Dibuktikan di chroot Ubuntu 22.04 asli
Seluruh urutan langkah CI dijalankan di dalam chroot jammy (Tcl **8.6.12**
dilink, `init.tcl` 8.6.12):

| Langkah CI | Hasil |
| --- | --- |
| build `-Werror` | bersih |
| `make uji-fortify` | bersih |
| `make test` | **202 asersi lolos** |
| `make asan` | **207 asersi**, bersih |
| **`make uji-ui`** (langkah yang gagal) | **semua uji antarmuka lolos** |
| biner bertahan sampai timeout | kode 124 (benar) |
| `WM_CLASS` | `"kabatask-c", "Kabatask-c"` |
| `sh paket/deb.sh` + isi wajib | semua berkas ada, `.desktop` sah |

Juga diuji sebaliknya: `init.tcl` sistem sengaja diubah menjadi 8.6.12 saat
Tcl yang dilink 8.6.16 — biner dan uji menolak dengan pesan yang benar, bukan
"version conflict" yang membingungkan.

## [1.0.0-m27] — 2026-11-27

### Satu asersi lagi gagal di CI, dan sebabnya sama: dua pengamatan berbeda waktu

```
✘ PSS penuh pid 1646 <= RSS
1 gagal, 83 lulus
```

Asersi ini membandingkan PSS hasil pembacaan `smaps_rollup` dengan RSS dari
`/proc/<pid>/stat` yang dibaca **beberapa milidetik sebelumnya**. Untuk proses
yang sedang tumbuh — di runner CI ada kompilator — RSS lama lebih kecil daripada
PSS baru, sehingga muncul "PSS > RSS". Untuk satu proses itu mustahil; yang
terjadi adalah dua pengamatan pada waktu berbeda.

Dibuktikan dengan proses anak yang menambah 1 MB tiap 5 ms:

| cara | hasil |
| --- | --- |
| RSS dari `stat`, PSS dibaca 60 ms kemudian | **20 dari 20 sampel** PSS > RSS |
| keduanya dari satu `smaps_rollup` | **0 dari 20** |

### Perbaikan di aplikasi (bukan hanya di uji)
- **`pk_read_mem_ino()`**: satu pembacaan `smaps_rollup` mengembalikan **RSS
  dan PSS sekaligus**. Keduanya dihitung kernel pada saat berkas itu dibuat, jadi
  tidak ada selisih waktu di antara keduanya.
- `pk_scan` dan `pk_pss_penuh` kini **menyegarkan `rss` dari berkas yang sama**
  ketika PSS dibaca. Akibatnya isi `struct pk_proc` selalu konsisten dengan
  dirinya sendiri (`pss <= rss`), tanpa bergantung pada kapan saja ia dibaca.
- Untuk proses yang sedang tumbuh, angka memori yang ditampilkan ikut segar
  pada detak ketika PSS-nya dibaca — bukan RSS dari awal pemindaian.

### Uji
- Uji baru `tes_proses_tumbuh()`: memutar proses anak yang terus membesar, lalu
  membandingkan kedua cara. Uji ini **membuktikan bahwa pembalikan itu memang
  bisa terjadi** (kalau tidak, ia tidak membuktikan apa pun) dan bahwa cara baru
  tidak pernah menghasilkannya.
- Uji `pk_pss_penuh` kini memeriksa konsistensi struct, bukan membandingkan dua
  pembacaan.
- `-Wuse-after-free` sempat muncul saat blok uji dipindah; CI memakai `-Werror`
  sehingga itu akan menggagalkan `uji-fortify`. Sudah dibetulkan sebelum rilis.

## [1.0.0-m26] — 2026-11-27

### CI merah, dan dua-duanya salah di UJI, bukan di aplikasi

```
✘ 0 proses punya PSS pada satu detak
✘ PSS penuh pid 1652 <= RSS
```

Keduanya ditemukan pada run GitHub Actions mesin 4 inti, 160 proses.

**a) "0 proses punya PSS" — uji menuntut hal yang tidak dijamin.**
PSS dibaca dengan anggaran 48 proses per detak; dengan 160 proses, satu detak
hanya menyisir satu jendela. Di runner, hanya 9 dari 160 proses yang boleh
dibaca (`/proc/<pid>/smaps_rollup` milik root ditolak kernel), jadi bisa saja
seluruh jendela itu kosong. Sekarang uji menuntut hal yang benar: anggaran
dihormati, dan **putaran penuh** (beberapa detak) menemukan proses yang bisa
dibaca. Kalau lingkungannya memang tidak mengizinkan satu pun, uji dinyatakan
dilewati — bukan gagal.

**b) "PSS > RSS" — uji membandingkan dua proses berbeda.**
Nilai di tabel berasal dari pembacaan `stat` saat pemindaian, sedangkan
pembandingnya dibaca belakangan. Bila prosesnya berakhir dan PID-nya didaur
ulang di antara dua pembacaan, RSS milik proses lama dibandingkan dengan PSS
milik proses baru — hasilnya bisa "PSS > RSS" walau kodenya benar.

### Penguatan nyata di aplikasi
Supaya masalah itu tidak bisa terjadi di aplikasi, bukan hanya di uji:
- **`pegang_proses()`**: folder `/proc/<pid>` dibuka sebagai `O_PATH`, lalu
  `stat` dan `smaps_rollup` dibaca lewat `openat()`. Selama pegangan itu hidup,
  pembacaan tidak bisa berpindah ke proses lain walaupun PID-nya didaur ulang.
- **`struct pk_proc.stat_ino`**: inode folder `/proc/<pid>` (penanda proses yang
  tidak pernah dipakai ulang). `pk_read_pss_ino()` mengembalikannya, dan
  `pk_scan`/`pk_pss_penuh` **membuang** hasil PSS kalau inode-nya sudah berbeda.
- Catatan penting: `pidfd_open()` **tidak bisa** dipakai untuk ini.
  `/proc/self/fd/<pidfd>` adalah anon inode, bukan folder, sehingga
  `/proc/self/fd/3/stat` tidak ada. Sudah dicoba dan gagal; jalur yang dipakai
  `O_PATH` + `openat`.

### Uji
- Asersi PSS membandingkan nilai yang **dibaca pada saat yang sama** dengan
  inode yang dicocokkan.
- Asersi baru: inode `/proc/<pid>` terbaca untuk semua proses (96/96) — pengaman
  PID daur ulang benar-benar bekerja.

## [1.0.0-m25] — 2026-11-27

### Diperbaiki
- **Dialog "Application Error" setiap kali kotak cari diubah.**

  ```
  Error: can't set "::cari": wrong # args: should be "kabatask_petunjuk"
  ```

  `kabatask_petunjuk` dideklarasikan `proc kabatask_petunjuk {}`, lalu dipasang
  sebagai callback `trace add variable ::cari write`. Tcl memanggil callback
  trace dengan **tiga** argumen (nama variabel, indeks, operasi), jadi setiap
  perubahan `::cari` — termasuk yang datang dari kotak cari itu sendiri —
  berakhir dengan galat. Tk lalu memunculkan kotak galat modal yang membekukan
  aplikasi sampai diklik.

  Dua perbaikan:
  1. Prosedurnya sekarang `proc kabatask_petunjuk {args}`, jadi sah dipanggil
     dengan tiga argumen (dari trace) maupun tanpa argumen (dari kode).
  2. Trace hanya memanggil `kabatask_saring`. Petunjuk diselaraskan di
     `gambar()`, sesudah penyaringan — saat trace berjalan, widget entry belum
     disegarkan Tk sehingga keadaan "ada isi / tidak" belum bisa dipercaya.

- **Galat latar tidak lagi menjadi dialog.** Tk memasang `bgerror` bawaan yang
  memunculkan kotak modal untuk setiap galat latar. Sekarang diganti handler
  sendiri yang menulis baris pertama galat ke bilah status
  (`Galat skrip: …`). Satu salah ketik di skrip tidak boleh membuat task manager
  tidak bisa dipakai; panel ini juga tidak memakai `tk_messageBox`.

### Uji
- Uji antarmuka menirukan panggilan trace yang sebenarnya:
  `kabatask_petunjuk ::cari {} write` dan `… read` harus berhasil, dan
  `set ::cari …` tidak boleh menghasilkan galat.
- Uji `bgerror`: pesan muncul di bilah status, dialog tidak.
- Kesalahan pada versi pertama handler ini juga tertangkap uji: `argv[0]` adalah
  nama perintah (`bgerror`), bukan pesannya — bilah status sempat menulis
  "Galat skrip: bgerror". Sekarang memakai `argv[1]`.

## [1.0.0-m24] — 2026-11-27

### Diubah
- **Kolom Memori memakai PSS, bukan RSS.** Ini perbedaan yang selama ini
  membuat angka KabaTask lebih besar daripada kenyataan:

  | | per proses | 4 proses sama |
  | --- | --- | --- |
  | RSS | 14,0 MB | 55,9 MB — pustaka bersama dihitung 4x |
  | PSS | 9,3 MB | 37,3 MB — benar |

  RSS memasukkan setiap halaman pustaka bersama (libc, libX11, fontconfig)
  secara penuh ke semua proses yang memetakannya. PSS membagi halaman itu
  kepada pemakainya, sehingga jumlah PSS seluruh proses sama dengan RAM yang
  sungguh terpakai. Diukur dengan empat proses Python di mesin uji:
  **18,6 MB (33%) dulu terhitung dobel.**
- Judul kolom menjadi `Memori (PSS)` supaya tidak disangka RSS seperti di
  `ps`/`top`. Kepala kolom bisa diklik: seluruh tabel dihitung ulang dengan PSS
  penuh, lalu bilah status menjelaskan dasarnya.
- Bilah status menyebut dasar angka: `PSS 12/101 RSS 89` — 89 proses tidak
  boleh dibaca `/proc/<pid>/smaps_rollup` (milik pengguna lain) sehingga
  memakai RSS. Angka tidak disembunyikan atau ditebak.

### Tetap ringan
- Membaca `smaps_rollup` untuk semua proses tiap detak itu mahal (aplikasi
  besar punya ribuan baris peta memori). Karena itu PSS dibaca **bergiliran**:
  48 proses per detak, penanda berjalan, jadi semua proses tetap kebagian dan
  biayanya tidak tumbuh mengikuti jumlah proses. Diukur: 98 proses, PSS
  48 proses = 0,78 ms per detak.
- `pk_read_pss` memakai `read()` 8 KB dan berhenti setelah baris `Pss:` —
  tidak membaca seluruh berkas.
- **Simpanan PSS antar-detak** (kunci `pid` + waktu mulai). Tanpa ini proses
  yang tidak kebagian giliran akan ber-`pss` 0 dan kolom memorinya berkedip
  antara PSS dan RSS. PID daur ulang tidak mewarisi angka proses lain.

### Diperbaiki
- `kabatask_info_mem` dulu hanya membaca PSS tanpa menghitung ulang jumlah per
  grup, sehingga tabel tetap menampilkan angka lama (RSS) walau PSS-nya sudah
  baru. Sekarang memanggil `pk_hitung_ulang_mem`.
- Petunjuk **"Cari nama atau PID"** adalah label yang ditempel di atas entry dan
  hanya disembunyikan oleh `<FocusIn>`. Kalau isi kotak berubah tanpa fokus
  (Escape, `set ::cari`, jendela tanpa pengelola jendela), label itu tetap
  menutupi teks sehingga kotak tampak kosong padahal menyaring. Sekarang
  keadaannya diselaraskan lewat `kabatask_petunjuk` setiap kali layar digambar.
- Jaring pengaman `cmd_saring` yang membaca isi widget **dibuang**: karena Tk
  mengirim trace sebelum menyegarkan widget, isi yang dibaca masih basi dan
  nilai basi itu menimpa variabel — `set ::cari python` membuat kotak tampak
  kosong. Sumber kebenaran kini hanya variabel `::cari`.

### Uji
- 83 asersi (dari 68) di `make test`, ditambah 8 uji antarmuka baru:
  - kolom memori = PSS pembacaan langsung, bukan RSS;
  - pembacaan PSS dibatasi anggaran dan **bergiliran** antar detak;
  - angka **tidak berkedip** selama 4 detak;
  - halaman bersama 8 MB benar-benar dibagi dua (PSS/RSS = 0,51).
- Uji antarmuka membuat proses anaknya sendiri dengan pemetaan `MAP_SHARED`,
  karena di sandbox semua proses lain milik root dan tidak boleh dibaca.

## [1.0.0-m23] — 2026-11-27

### Diperbaiki
- **Kotak cari tidak menyaring apa pun.** Entry-nya dibuat tanpa
  `-textvariable`, sehingga `$::cari` yang dibaca `kabatask_saring` selalu
  kosong; tulisan bisa diketik tetapi tabel tidak berubah. Kini terhubung ke
  `::cari` dan penyaringan dipicu oleh **`trace` variabel**, bukan `<KeyRelease>`
  — jadi menempel (klik kanan), menghapus lewat menu, dan huruf besar (Shift)
  ikut bekerja.
- Bilah status menyebut jumlah hasil saat mencari
  (`CPU 2x · 1.9 GB RAM · cari sys: 4 cocok`), supaya pencarian tanpa hasil tidak
  tampak seperti aplikasi rusak.
- `Esc` mengosongkan kotak cari.
- Teks bilah status disusun utuh di C lalu dikirim dengan kurung kurawal; versi
  pertama memakai kutip bersarang di dalam format Tcl sehingga perintahnya putus
  dan `catch` menelan galatnya.
- `cmd_saring` menyalin isi variabel ke buffer milik sendiri lebih dulu
  (`-Wdangling-pointer`).

### Uji
- Uji lama **menyamar**: ia menyetel `set ::cari ssh` langsung, jadi lolos
  walaupun kotak cari di aplikasi asli tidak berfungsi. Sekarang uji mengetik ke
  entry, memeriksa `-textvariable`, dan memastikan pencarian tanpa hasil
  dilaporkan di bilah status.

## [1.0.0-m22] — 2026-11-27

### Diperbaiki
- **Tanda pilihan (mark biru) hilang pada baris dengan pemakaian besar.**
  Pencocokan pilihan antar-detak memakai PID yang tertulis di teks baris, padahal
  satu grup bisa berpindah dari `nama (PID)` ke `nama (N proses)` ketika jumlah
  anggotanya berubah — pada baris berat (mis. browser > 1 GB) ini sering terjadi.
  Pilihan kini disimpan sebagai **nama grup** (kunci utama) + PID (cadangan).
- Pilihan tidak lagi langsung dibuang ketika barisnya tidak ditemukan pada satu
  detak; dibuang hanya setelah 4 detak berturut-turut hilang.
- **Akhiri tugas memakai indeks baris yang berubah tiap detak**, sehingga pada
  baris berat tombolnya bisa menunjuk proses lain atau menolak dengan "proses
  sistem". Kini grup dicari lewat nama yang tersimpan.
- Tombol Akhiri tugas tetap mati saat baris **gabungan** (N proses) dipilih;
  sekarang menyala dan menampilkan penjelasan yang jujur bahwa grup berisi
  beberapa proses.

### Ditambahkan
- Uji antarmuka: tanda pilihan bertahan 6/6 gambar ulang, dan baris gabungan
  bisa ditandai lalu bertahan.

## [1.0.0-m21] — 2026-11-27

### Diperbaiki
- **`Ctrl+Shift+Esc` masih memanggil `kabatask`** (versi Python) sehingga muncul
  *"Failed to execute child process 'kabatask' (No such file or directory)"*.
  Pintasan papan tuts XFCE disimpan di kanal xfconf
  `xfce4-keyboard-shortcuts` (`/commands/custom/<Primary><Shift>Escape`), **bukan**
  di berkas `.desktop`, jadi perbaikan m20 tidak menyentuhnya.
  `kabatask-shortcut` sekarang membaca kanal itu, menandai entri yang masih mati
  pada `status`, dan menimpanya pada `pasang`; perintah baru `tuts` untuk hanya
  itu. Nama tombol tidak diubah, hanya perintahnya.
- Pesan D-Bus dari `xfconf-query` bocor ke stdout ketika keluarannya dipipa,
  sehingga entri palsu ikut terbaca sebagai hasil.

## [1.0.0-m20] — 2026-11-27

### Ditambahkan
- **`kabatask-shortcut`** — pengelola entri menu dan pintasan tanpa sudo:
  `status` (periksa), `pasang` (buat menu + pintasan Desktop + betulkan launcher
  panel + papan tuts), `bersihkan` (buang sisa versi Python). Setiap berkas yang
  ditimpa disalin ke `.bak`.

### Diperbaiki
- **WM_CLASS jendela adalah `tk`/`Tk`**, bukan nama aplikasi. Akibatnya panel
  XFCE tidak pernah mencocokkan jendela dengan pintasannya dan memakai ikon
  bawaan Tk. `argv0` kini diatur ke `kabatask-c` sebelum `Tk_Init`, menghasilkan
  `res_name=kabatask-c`, `res_class=Kabatask-c`.
- `.desktop` tidak punya `StartupWMClass` maupun `TryExec`; ditambahkan
  (lolos `desktop-file-validate`).
- Paket tidak menyatakan `Replaces:`/`Conflicts: kabatask`, padahal versi Python
  dan C sama-sama memasang `/usr/bin/kabatask-c` — dpkg/GDebi berhenti dengan
  "mencoba menimpa berkas milik paket lain". Keduanya kini dinyatakan.
- `paket/deb.sh` sempat **berhenti menyalin `kabatask-perf`** ke dalam `.deb`
  tanpa peringatan; dikembalikan dan diperiksa dari isi paket.
- Komentar `#` di dalam berkas `.desktop` dihapus — bukan bagian spesifikasi.

## [1.0.0-m19] — 2026-11-27

### Ditambahkan
- **Ikon baru**: garis detak nadi biru + pinguin Linux, dalam sembilan ukuran
  (16–512 px) di `hicolor` plus `/usr/share/pixmaps`.

### Diperbaiki
- Paket hanya membawa **satu** ukuran ikon (16×16) karena perulangan penyalin
  berhenti (`break`) setelah berkas pertama ditemukan — ikon besar tampak pecah.
- Jendela tidak memasang ikon sama sekali (tidak ada `wm iconphoto`), sehingga
  taskbar/Alt-Tab memakai ikon bawaan Tk. Sekarang
  `wm iconphoto . -default` dipakai.
- `Icon=` di `.desktop` disamakan dengan nama berkas ikon (`kabatask-c`).

## [1.0.0-m18] — 2026-11-27

### Diperbaiki
- **Frekuensi GPU dan RC6 selalu `-1`** pada mesin dengan lebih dari satu node
  DRM: nama kartu terbaca dari `card1`, sedangkan berkas `gt/` ada di `card0`.
  m17 masih menebak daftar folder tetap. Kini **semua `cardN`** ditelusuri dan
  berkas dikenali dari **pola nama** (`*freq*cur*`, `*rc6*residency*`), bukan
  nama tetap.
- **`izin perf (errno): 0` dilaporkan sebagai "terbuka"** padahal artinya "belum
  pernah dicoba" — pencarian nama event berhenti lebih awal. Nilai `-1` kini
  berarti "berkas event tidak ada, bukan soal izin".
- Nama event PMU dicari lewat pola `*busy*` di `events/`, bukan nama tetap;
  `perf_event_open` mencoba dua bentuk (`pid=0,cpu=-1` lalu `pid=-1,cpu=0`).
- `kabatask-perf sysctl-0` (nilai 0) menggantikan `sysctl-2`: event engine i915
  adalah event **seluruh sistem**, dan `paranoid=2` hanya membuka pengukuran
  per-proses.

## [1.0.0-m17] — 2026-11-27

### Ditambahkan
- `kabatask-perf` (`status` / `beri` / `hapus`) untuk mengurus izin perf.
- `pk_gpu_pmu_galat()` — errno perf dilaporkan apa adanya, bukan disimpulkan.

### Diperbaiki
- Frekuensi/RC6 dibaca dari `power/`; kartu `card*` yang punya `driver`
  diutamakan; nilai `rc6_ms` tidak lagi tertimpa `-1` setelah pembacaan berhasil.

## [1.0.0-m16] — 2026-11-27

### Ditambahkan
- Rantai sumber pemakaian GPU: **gt_busy → PMU i915 → RC6 → perkiraan
  frekuensi**, setiap angka disertai sumbernya di panel.

## [1.0.0-m15] — 2026-11-27

### Ditambahkan
- Halaman **Kinerja**: CPU per-inti, memori, disk, jaringan, dan GPU.
- `--periksa` melaporkan keadaan pembacaan tanpa membuka jendela.

## [1.0.0-m14]

### Diperbaiki
- Penandaan baris bertahan antar-detak: pilihan diingat sebagai **PID**, bukan
  indeks baris (yang berubah setiap detik). Sebelumnya event `<<TreeviewSelect>>`
  yang dipicu proses `delete` menimpa pilihan pengguna, sehingga tanda biru
  hilang seketika dan tombol **Akhiri tugas** mati lagi.
- Baris tabel yang tertimpa perintah `item` untuk baris yang sudah dihapus
  (sebagian baris tidak pernah muncul).
- Persen di kartu mini diperkecil (10 pt) dan angka panel 12 pt — dulu persen
  tampak lebih besar daripada judulnya.

## [1.0.0-m13]

### Diperbaiki
- Keterangan kanan atas mengikuti halaman: CPU → nama prosesor, Memori → memori
  fisik, Disk → perangkat disk, Jaringan → adapter, GPU → nama kartu. Dulu selalu
  nama CPU sehingga halaman terkesan tidak berganti.
- `tk_aman()` mempertahankan baris baru (dulu diganti `_`).

### Ditambahkan
- Tombol **Akhiri tugas** dengan konfirmasi, SIGTERM (bukan SIGKILL), menolak
  PID 1 dan dirinya sendiri.

## [1.0.0-m12]

### Diperbaiki
- Butir sidebar aktif kini biru Windows 11 (dulu perintahnya menunjuk frame, bukan
  label; gaya `SisiAktif.TLabel` juga salah argumen).
- Kartu Kinerja berbingkai, menyala saat kursor di atas, dan yang terpilih
  bertanda biru; judul halaman mengikuti kartu yang diklik.
- Panel GPU membaca `/sys/class/drm` + `hwmon` tanpa program luar.
- Baris statistik Memori dipasangkan ulang.

### Ditambahkan
- Baris grup di tabel Proses punya pengguna, status, dan jumlah thread; urutan
  "paling berat dulu" (CPU lalu memori).

## [1.0.0-m11]

### Diperbaiki
- Grafik Kinerja tidak lagi menumpuk: perintah `delete semua` dibaca Tk sebagai
  *tag*, sehingga kanvas tidak pernah dikosongkan — sekarang `delete all`.
- Tombol ID/EN mengubah **seluruh** teks: satu perintah Tcl yang gagal dulu
  membatalkan sisa skrip; sekarang tiap perintah dijalankan sendiri.
- Halaman GPU menjelaskan keadaannya di dalam panel, tanpa dialog modal.

### Ditambahkan
- Lima kartu kiri (CPU · Memori · Disk · Jaringan · GPU) bisa diklik dan
  mengganti panel kanan, masing-masing dengan warna sendiri.

## [1.0.0-m10]

- Halaman Kinerja disusun ulang mengikuti Windows 11: empat kartu mini dengan
  percikan di kiri, nama prosesor + grafik area 60 detik di kanan, delapan baris
  statistik di bawahnya.
- Data CPU jujur: sampel dengan jeda < 0,2 s tidak dipakai, sehingga grafik tidak
  melompat 0 → 50 % → 0 %.

## [1.0.0-m9]

- Nomor versi dinaikkan; pemasangan lewat GDebi tidak lagi tampak macet
  (6 berkas dalam paket).

## [1.0.0-m8]

- Skrip Tcl dibongkar ke `$XDG_RUNTIME_DIR` sekali saja; `dpkg -i` selesai dalam
  0,1 detik.
- Paket portabel `.tar.gz` (cukup ekstrak dan jalankan).

## [1.0.0-m7]

- `tcl8.6` + `tk8.6` dikemas jadi satu `skrip.tar.gz` (346 berkas → 1 berkas),
  karena pemasang GUI mendaftarkan berkas satu per satu dan tampak macet di mesin
  tua.

## [1.0.0-m6]

- `--ukur-saja` dijalankan sebelum `Tk_Init`; `postinst` dihapus; kompresi
  `-Zgzip`.

## [1.0.0-m1]–[m5]

- Kerangka C11 + Tk statis; tata letak meniru Windows 11 Task Manager.
- Sidebar (Proses / Kinerja / Tentang), kartu ringkasan, tabel proses.
- Sampler `/proc`: CPU %, memori, PSS (`smaps_rollup`), disk, jaringan.

---

## Catatan tentang angka

Selama pengembangan, beberapa klaim di README versi lama sempat keliru dan sudah
dikoreksi. Yang penting untuk diketahui pembaca:

- **Pemakaian GPU tanpa izin perf bukan angka pasti.** Angka dari RC6 atau
  frekuensi adalah **perkiraan**, dan panel menyebutkannya.
- **`CAP_PERFMON` tidak berlaku di semua kernel.** Pada Ubuntu 6.8 (Mint 22) dan
  Debian dengan level `perf_event_paranoid >= 3`, kernel hanya menerima
  `CAP_SYS_ADMIN` (Launchpad #2131046). Karena itu proyek ini **tidak**
  menyarankan `setcap`.
- **`sysctl kernel.perf_event_paranoid=0` membuka perf untuk seluruh sistem.**
  Itu pilihan pengguna, bukan bawaan, dan selalu dapat dikembalikan lewat
  `kabatask-perf sysctl-batal`.
