# Berkontribusi / Contributing

Terima kasih sudah tertarik. Proyek ini kecil, jadi aturannya juga sedikit —
tapi ada beberapa yang tidak bisa ditawar.

## Aturan utama

1. **Tanpa dependensi baru.** Biner hanya boleh menautkan: libc, libX11, libXext,
   libXss, libXft, libfontconfig, zlib, libm, pthread. Tk/Tcl **dilink statis** ke
   dalam biner. PR yang menambah GTK, glib, atau pustaka pihak ketiga akan
   ditolak — bukan karena tidak bagus, tetapi karena alasan proyek ini ada adalah
   agar tetap ringan dan tidak menarik dependensi.
2. **Tanpa Python di jalur rilis.** `prototipe.py` hanya arsip pembanding dan
   tidak pernah dipasang.
3. **Semua teks dua bahasa.** Setiap string baru wajib punya pasangan Indonesia
   dan Inggris. Uji antarmuka gagal kalau ada yang kurang.
4. **Nama dalam Bahasa Indonesia.** Variabel, fungsi, dan komentar memakai Bahasa
   Indonesia (`pk_baca_proses()`, `gambar_grafik()`), bukan `read_processes()`.
5. **Tidak ada angka palsu.** Kalau data tidak terbaca, tulis alasannya — jangan
   menggambar garis nol atau menampilkan `0 %` supaya terlihat "hidup".
6. **Hak istimewa bersifat pilihan.** Fitur yang butuh izin harus tetap berguna
   tanpa izin (dengan angka perkiraan yang disebut terang-terangan), dan tidak
   boleh mengubah setelan sistem tanpa persetujuan pengguna.
7. **Membaca lebih dulu, menebak belakangan.** Kalau berkas sysfs bisa berpindah
   tempat antar-kernel, cari berdasarkan pola nama — jangan menuliskan daftar
   folder tetap.

## Sebelum mengirim PR

Semua ini harus hijau:

```bash
make                  # biner rilis, -Werror
make test             # 68 asersi sampler/model
make asan             # AddressSanitizer + UBSan, harus bersih

# uji antarmuka butuh layar
Xvfb :99 -screen 0 1280x800x24 &
DISPLAY=:99 make uji-ui
```

Dependensi build (paket **-dev**, bukan runtime — `libtk8.6` saja tidak berisi
`tk.h`):

```bash
sudo apt install build-essential tcl8.6-dev tk8.6-dev \
                 libx11-dev libxext-dev libxss-dev libxft-dev \
                 libfontconfig1-dev zlib1g-dev xvfb
```

Kalau perubahanmu menyentuh kemasan:

```bash
make bersih && make deb
dpkg-deb -c paket/kabatask-c_*_amd64.deb     # periksa isi, jangan percaya saja
```

## Gaya kode

- C11, tanpa ekstensi GNU.
- `-Wall -Wextra -Werror` — peringatan adalah galat.
- Tidak ada `malloc` tanpa pemeriksaan; tidak ada `strcpy`, `sprintf`, atau
  `strcat` (pakai `snprintf` dan periksa pemotongannya).
- Komentar menjelaskan **mengapa**, bukan apa. Contoh yang baik:

  ```c
  /* argv0 diatur sebelum Tk_Init: tanpa ini Tk mendaftarkan jendela sebagai
   * "tk"/"Tk", sehingga panel XFCE tidak bisa mencocokkannya dengan .desktop. */
  ```

- Setiap perbaikan bug disertai uji yang **gagal sebelum** perbaikan. Ini yang
  membedakan "sudah diperbaiki" dari "sepertinya sudah diperbaiki".

## Alur kerja

```bash
git clone https://github.com/Katon17/kabatask-c.git
cd kabatask-c
make && make test
git checkout -b perbaikan/nama-singkat
# ... kerjakan ...
git -c user.name=Katon17 -c user.email=225383610+Katon17@users.noreply.github.com \
    commit -am "fix: penjelasan singkat"
git push origin perbaikan/nama-singkat
```

Lalu buka Pull Request. Sertakan:

- apa yang salah **sebelum** perbaikan (keluaran terminal lebih baik daripada
  kalimat),
- bagaimana kamu mengujinya,
- keluaran `make test` sebelum dan sesudah.

## Melaporkan bug

Sertakan selalu:

```bash
kabatask-c --periksa
kabatask-c --versi
cat /etc/os-release | head -3
uname -r
```

Untuk masalah GPU, tambahkan:

```bash
kabatask-perf status
find /sys/class/drm -maxdepth 4 \( -name "*freq*" -o -name "*rc6*" \) 2>/dev/null
```

Untuk masalah pintasan/ikon:

```bash
kabatask-shortcut status
xprop WM_CLASS          # lalu klik jendela KabaTask-C
```

## Lisensi kontribusi

Dengan mengirim PR, kamu setuju kontribusimu dilisensikan dengan MIT, sama
seperti proyek ini.
