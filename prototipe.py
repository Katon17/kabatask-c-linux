#!/usr/bin/env python3
"""prototipe.py — pembanding untuk prototipe.c.

Membangun UI yang sama persis (ttk::treeview dengan 200 baris) memakai Python
+ tkinter, lalu mengukur hal yang sama: waktu start dan RSS.
Jalankan lewat ukur-python.sh supaya memakai X virtual.
"""
import os
import sys
import time

T0 = time.perf_counter()

import tkinter as tk
from tkinter import ttk


def rss_kb() -> int:
    with open("/proc/self/status", encoding="utf-8") as f:
        for line in f:
            if line.startswith("VmRSS:"):
                return int(line.split()[1])
    return 0


root = tk.Tk()
root.title("KabaTask-C (prototipe)")
root.geometry("900x560")

t_tk = time.perf_counter()

kolom = ("cpu", "mem")
tree = ttk.Treeview(root, columns=kolom, show="tree headings")
tree.heading("cpu", text="CPU")
tree.heading("mem", text="Memori")
for i in range(200):
    tree.insert("", "end", text=f"p{i}", values=("1.2", "3.4"))
tree.pack(fill="both", expand=True)

root.update_idletasks()
t_ui = time.perf_counter()

# biaya baca /proc
t_a = time.perf_counter()
total = 0
for _ in range(20):
    for _ in range(200):
        with open("/proc/self/stat", encoding="utf-8") as f:
            f.readline()
            total += 1
t_b = time.perf_counter()

kb = rss_kb()
print(f"waktu start Tcl+Tk      : {(t_tk - T0) * 1000:6.1f} ms")
print(f"bangun UI (200 baris)   : {(t_ui - t_tk) * 1000:6.1f} ms")
print(f"total sampai UI tampil  : {(t_ui - T0) * 1000:6.1f} ms")
print(f"baca /proc 200x x20     : {(t_b - t_a) * 1000:6.2f} ms  "
      f"({(t_b - t_a) * 1000 / 4000:.3f} ms per proses)")
print(f"RSS biner C             : {kb:6d} KiB ({kb / 1024:.1f} MiB)")
print(f"pembacaan /proc berhasil: {total} dari 4000")

if len(sys.argv) > 1 and sys.argv[1] == "--tetap":
    print("\n(nilai --tetap: mainloop aktif, tekan Ctrl-C untuk keluar)")
    root.mainloop()
root.destroy()
