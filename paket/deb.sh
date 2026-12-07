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

# Pustaka skrip Tcl/Tk ikut dibawa.
#
# Kenapa perlu: biner membawa Tcl/Tk STATIS versi tertentu (mis. 8.6.16), tetapi
# init.tcl di sistem pengguna bisa versi lain (Mint 22.3 = 8.6.14). Tcl menuntut
# versi yang sama persis ("package require -exact Tcl 8.6.16") sehingga menolak
# init.tcl sistem:
#
#   version conflict for package "Tcl": have 8.6.16, need exactly 8.6.14
#
# Dengan membawa pustaka skripnya sendiri ke /usr/lib/kabatask-c/, biner selalu
# memakai pasangan yang cocok, di distro mana pun. Sengaja TIDAK ditaruh di
# /usr/share/tcltk/ karena folder itu milik paket libtcl8.6/libTk8.6 sistem —
# menaruh berkas di sana membuat dpkg menolak dengan
# "trying to overwrite ... which is also in package libtcl8.6".
# PENTING: folder yang dipilih harus VERSINYA COCOK dengan biner. Mengambil
# folder pertama yang ada (kesalahan versi lama) menghasilkan .deb yang membawa
# skrip 8.6.12 bersama biner 8.6.16 — panel proses menolak jalan di mesin
# pengguna. Versi biner ditanyakan langsung ke biner itu sendiri.
TCL_SKRIP=""
TK_SKRIP=""
if [ -x "$HERE/bin/kabatask-c" ]; then
    TCL_SKRIP=$("$HERE/bin/kabatask-c" --tcl 2>/dev/null \
        | sed -n 's|^skrip Tcl *: \([^ ]*\)/init\.tcl.*|\1|p')
    TK_SKRIP=$("$HERE/bin/kabatask-c" --tcl 2>/dev/null \
        | sed -n 's|^skrip Tk *: \([^ ]*\)/tk\.tcl.*|\1|p')
fi
# Cadangan: cari sendiri, dengan syarat versinya sama dengan yang dilink.
if [ -z "$TCL_SKRIP" ] || [ -z "$TK_SKRIP" ]; then
    VERSI_BINER=$("$HERE/bin/kabatask-c" --tcl 2>/dev/null \
        | sed -n 's/^dilink *: Tcl \([0-9.]*\).*/\1/p')
    [ -n "$VERSI_BINER" ] || VERSI_BINER="8.6.16"
    for kandidat in /usr/share/tcltk/tcl8.6 /usr/share/tcl/tcl8.6 \
                    /usr/share/tcl8.6 /usr/lib/tcl8.6; do
        if [ -f "$kandidat/init.tcl" ] && [ -d "$kandidat/encoding" ] \
           && grep -q "exact Tcl *$VERSI_BINER" "$kandidat/init.tcl"; then
            TCL_SKRIP="$kandidat"
            break
        fi
    done
    for kandidat in /usr/share/tcltk/tk8.6 /usr/share/tcl/tk8.6 /usr/share/tk8.6; do
        if [ -f "$kandidat/tk.tcl" ] \
           && grep -q "exact Tk *$VERSI_BINER" "$kandidat/tk.tcl"; then
            TK_SKRIP="$kandidat"
            break
        fi
    done
fi
# Menyerah dengan berisik lebih baik daripada mengirim .deb yang pasti rusak.
if [ -z "$TCL_SKRIP" ] || [ -z "$TK_SKRIP" ]; then
    echo "GALAT: tidak ada folder skrip Tcl/Tk yang versinya cocok dengan biner." >&2
    "$HERE/bin/kabatask-c" --tcl >&2 || true
    echo "       .deb yang membawa skrip versi lain akan gagal di mesin pengguna." >&2
    exit 1
fi
echo "skrip Tcl yang dibawa: $TCL_SKRIP"
echo "skrip Tk yang dibawa : $TK_SKRIP"

# Pustaka skrip dikemas jadi SATU berkas .tar.gz, bukan 346 berkas terpisah.
# Alasannya: pemasang GUI (GDebi / PackageKit) menghitung dan mendaftarkan setiap
# berkas satu per satu. Dengan 346 berkas, jendela pemasang tampak "macet" di
# mesin tua. Dengan satu berkas, pemasangan selesai dalam hitungan detik.
# Biner membongkarnya sendiri ke folder sementara saat dijalankan (lihat main.c).
if [ -n "$TCL_SKRIP" ] && [ -n "$TK_SKRIP" ]; then
    SEMENTARA=$(mktemp -d)
    mkdir -p "$SEMENTARA/kabatask-c"
    cp -a "$TCL_SKRIP" "$SEMENTARA/kabatask-c/tcl8.6"
    cp -a "$TK_SKRIP" "$SEMENTARA/kabatask-c/tk8.6"
    mkdir -p "$AKAR/usr/lib/kabatask-c"
    tar czf "$AKAR/usr/lib/kabatask-c/skrip.tar.gz" -C "$SEMENTARA/kabatask-c" tcl8.6 tk8.6
    rm -rf "$SEMENTARA"
    echo "pustaka skrip: satu berkas $(stat -c%s "$AKAR/usr/lib/kabatask-c/skrip.tar.gz") bita"
else
    echo "PERINGATAN: pustaka skrip Tcl/Tk tidak ditemukan, biner akan memakai milik sistem" >&2
fi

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
