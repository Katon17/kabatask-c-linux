#!/bin/sh
# ukur.sh — jalankan prototipe di dalam X virtual (Xvfb) dan laporkan hasilnya.
# Dibutuhkan: xvfb
set -e
if ! command -v Xvfb >/dev/null 2>&1; then
  echo "Xvfb belum terpasang. Jalankan: sudo apt install xvfb" >&2
  exit 1
fi
Xvfb :99 -screen 0 1280x800x24 >/dev/null 2>&1 &
XVFB_PID=$!
sleep 1
DISPLAY=:99 ./prototipe "$@"
kill $XVFB_PID 2>/dev/null || true
