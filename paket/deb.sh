#!/bin/sh
# paket.sh — bungkus KabaTask-C jadi .deb dengan dependensi seminimal mungkin.
#
# Tk dan Tcl dilink STATIS, jadi paketnya tidak butuh libtk8.6/libtcl8.6,
# apalagi python3. Dependensi yang tersisa hanya library yang sudah pasti ada
# di setiap desktop Linux.
#
# Pemakaian: sh paket/deb.sh <versi> <arch>
set -e

VERSI="${1:-0.0.0}"
ARCH="${2:-amd64}"
HERE=$(cd "$(dirname "$0")/.." && pwd)
AKAR="$HERE/paket/akar"
DEB="$HERE/paket/kabatask-c_${VERSI}_${ARCH}.deb"

rm -rf "$AKAR"
mkdir -p "$AKAR/DEBIAN" \
         "$AKAR/usr/bin" \
         "$AKAR/usr/share/applications" \
         "$AKAR/usr/share/doc/kabatask-c"

# --- kendali paket -------------------------------------------------------
# Replaces/Conflicts: versi Python (paket "kabatask") sudah tidak dipakai dan
# berkas binarernya sama-sama /usr/bin/kabatask-c, jadi keduanya tidak boleh
# terpasang bersamaan. Catatan: berkas control tidak boleh berisi komentar "#".
cat > "$AKAR/DEBIAN/control" <<EOF
Package: kabatask-c
Version: $VERSI
Replaces: kabatask
Conflicts: kabatask
Section: utils
Priority: optional
Architecture: $ARCH
Maintainer: Katon Bagaskoro <225383610+Katon17@users.noreply.github.com>
Depends: libc6 (>= 2.34), libtcl8.6 (>= 8.6), libtk8.6 (>= 8.6), libfreetype6 | libfreetype6t64, libfontconfig1, libx11-6
Homepage: https://github.com/Katon17/kabatask
Description: Task manager super ringan (C + Tk, tanpa Python)
 Versi C dari KabaTask. Tidak memerlukan python3 maupun python3-tk. Tk/Tcl
 dilink dinamis dari libtcl8.6/libtk8.6, sehingga pustaka dan skrip pustakanya
 selalu satu versi — penyebab kegagalan "version conflict for package Tcl".
EOF

# --- berkas --------------------------------------------------------------
cp "$HERE/bin/kabatask-c" "$AKAR/usr/bin/kabatask-c"
chmod 755 "$AKAR/usr/bin/kabatask-c"

# Pustaka skrip Tcl/Tk TIDAK ikut dibawa.
#
# Ini keputusan hasil bug m32. Dulu paket membawa salinan skrip Tcl dari distro
# tempat .deb DIBANGUN. Itu bekerja hanya kalau mesin pengguna kebetulan memakai
# versi Tcl yang sama; kalau tidak, Tcl menolak dan jendela tidak pernah terbuka:
#
#   /tmp/kabatask-c-skrip-1000/tcl8.6/init.tcl:
#   version conflict for package "Tcl": have 8.6.16, need exactly 8.6.12
#
# Paket m32 dibangun di Ubuntu 22.04 (Tcl 8.6.12) lalu dipasang di Mint 22.3
# (Tcl 8.6.16) — persis kasus itu, dan aplikasinya tidak bisa dibuka.
#
# Karena biner sekarang memakai libtcl8.6/libtk8.6 DINAMIS (tercatat di
# Depends), skrip yang benar sudah ada di mesin pengguna dan dijamin satu paket
# dengan pustakanya. Menyalin skrip sendiri hanya menambah kemungkinan salah.
# Biner tetap bisa memakai paket skrip bawaan kalau ada (main.c memeriksa
# versinya lebih dulu), tetapi paket ini tidak lagi menyediakannya.

cat > "$AKAR/usr/share/applications/kabatask-c.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Version=1.0
Name=KabaTask-C
GenericName=Task Manager
Comment=Task manager super ringan (C + Tk, tanpa Python)
Exec=kabatask-c
TryExec=kabatask-c
Icon=kabatask-c
StartupWMClass=kabatask-c
Terminal=false
Categories=System;Monitor;
Keywords=task;manager;processes;memory;cpu;gpu;kabatask;
StartupNotify=false
EOF

# --- ikon ---------------------------------------------------------------
# Dulu hanya SATU ukuran yang disalin (16x16 — hasil "break" setelah berkas
# pertama ditemukan), sehingga ikon besar di menu aplikasi tampak pecah/blur.
# Sekarang SETIAP ukuran ikut, dan nama berkasnya sama dengan Icon= di
# .desktop (kabatask-c) supaya XFCE bisa memasangkannya.
for ukuran in 16 22 24 32 48 64 128 256 512; do
    SRC="$HERE/ikon/kabatask-${ukuran}.png"
    if [ -f "$SRC" ]; then
        mkdir -p "$AKAR/usr/share/icons/hicolor/${ukuran}x${ukuran}/apps"
        cp "$SRC" "$AKAR/usr/share/icons/hicolor/${ukuran}x${ukuran}/apps/kabatask-c.png"
    fi
done

# Ikon NETRAL untuk baris proses yang tidak punya .desktop (daemon, bash,
# node, ...). Dipasang di dua tempat karena ui.c mencari di keduanya: hicolor
# lebih dulu, lalu folder data paket. Tanpa berkas ini baris tanpa .desktop
# akan tampil tanpa gambar sama sekali.
if [ -f "$HERE/ikon/proses-umum-24.png" ]; then
    mkdir -p "$AKAR/usr/share/icons/hicolor/24x24/apps" \
             "$AKAR/usr/share/kabatask-c"
    cp "$HERE/ikon/proses-umum-24.png" \
       "$AKAR/usr/share/icons/hicolor/24x24/apps/kabatask-proses.png"
    cp "$HERE/ikon/proses-umum-24.png" "$AKAR/usr/share/kabatask-c/proses-umum.png"
fi

# Ikon utama untuk paket (dipakai sebagian alat, mis. AppStream/GDebi)
if [ -f "$HERE/ikon/kabatask-256.png" ]; then
    mkdir -p "$AKAR/usr/share/pixmaps"
    cp "$HERE/ikon/kabatask-256.png" "$AKAR/usr/share/pixmaps/kabatask-c.png"
fi

# --- perkakas tambahan ---------------------------------------------------
mkdir -p "$AKAR/usr/lib/kabatask-c" "$AKAR/usr/sbin"
cp "$HERE/paket/kabatask-perf" "$AKAR/usr/sbin/kabatask-perf"
chmod 755 "$AKAR/usr/sbin/kabatask-perf"

# pengelola entri menu / pintasan (tanpa sudo, menulis di folder pengguna)
cp "$HERE/paket/kabatask-shortcut" "$AKAR/usr/bin/kabatask-shortcut"
chmod 755 "$AKAR/usr/bin/kabatask-shortcut"

cp "$HERE/README.md" "$AKAR/usr/share/doc/kabatask-c/README.md" 2>/dev/null || true
cp "$HERE/VERSION" "$AKAR/usr/share/doc/kabatask-c/VERSION" 2>/dev/null || true

# Sengaja TIDAK ada postinst/preinst: paket ini hanya menaruh berkas. Sebagian
# sistem menggantung lama saat menjalankan trigger ikon, dan skrip pasca-pasang
# membuat dpkg/apt tampak "stuck". Tanpa skrip, pemasangan selesai seketika.

# --- bangun --------------------------------------------------------------
dpkg-deb --root-owner-group -Zgzip --build "$AKAR" "$DEB" >/dev/null
echo "selesai: $DEB"
echo "ukuran : $(stat -c%s "$DEB") bita"
dpkg-deb -f "$DEB" Package Version Depends
