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
cat > "$AKAR/DEBIAN/control" <<EOF
Package: kabatask-c
Version: $VERSI
Section: utils
Priority: optional
Architecture: $ARCH
Maintainer: Katon Bagaskoro <225383610+Katon17@users.noreply.github.com>
Depends: libc6 (>= 2.34), libfreetype6, libfontconfig1, libx11-6
Homepage: https://github.com/Katon17/kabatask
Description: Task manager super ringan (C + Tk, tanpa Python)
 Versi C dari KabaTask. Tk dan Tcl dilink statis sehingga tidak memerlukan
 python3 maupun python3-tk. Satu berkas biner, langsung jalan.
EOF

# --- berkas --------------------------------------------------------------
cp "$HERE/bin/kabatask-c" "$AKAR/usr/bin/kabatask-c"
chmod 755 "$AKAR/usr/bin/kabatask-c"

cat > "$AKAR/usr/share/applications/kabatask-c.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=KabaTask-C
Comment=Task manager super ringan (C + Tk)
Exec=kabatask-c
Icon=kabatask
Terminal=false
Categories=System;Monitor;
Keywords=task;manager;processes;memory;cpu;
EOF

# ikon diambil dari repo Python kalau ada
for ukuran in 16 22 24 32 48 64 128 256 512; do
    SRC="$HERE/../kabatask-repo/pkg/ikon/$ukuran.png"
    [ -f "$SRC" ] || SRC="$HERE/../kabatask-repo/docs/screenshots/ikon-512.png"
    if [ -f "$SRC" ]; then
        mkdir -p "$AKAR/usr/share/icons/hicolor/${ukuran}x${ukuran}/apps"
        cp "$SRC" "$AKAR/usr/share/icons/hicolor/${ukuran}x${ukuran}/apps/kabatask.png"
        break
    fi
done

cp "$HERE/README.md" "$AKAR/usr/share/doc/kabatask-c/README.md" 2>/dev/null || true
cp "$HERE/VERSION" "$AKAR/usr/share/doc/kabatask-c/VERSION" 2>/dev/null || true

cat > "$AKAR/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q /usr/share/icons/hicolor 2>/dev/null || true
fi
exit 0
EOF
chmod 755 "$AKAR/DEBIAN/postinst"

# --- bangun --------------------------------------------------------------
dpkg-deb --root-owner-group -Zxz --build "$AKAR" "$DEB" >/dev/null
echo "selesai: $DEB"
echo "ukuran : $(stat -c%s "$DEB") bita"
dpkg-deb -f "$DEB" Package Version Depends
