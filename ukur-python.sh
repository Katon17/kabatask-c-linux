#!/bin/sh
# ukur-python.sh — pembanding Python untuk prototipe.c (pakai X virtual).
set -e
Xvfb :98 -screen 0 1280x800x24 >/dev/null 2>&1 &
PID=$!
sleep 1
DISPLAY=:98 python3 prototipe.py "$@"
kill $PID 2>/dev/null || true
