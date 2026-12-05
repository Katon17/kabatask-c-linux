#!/usr/bin/env python3
"""banding.py — versi Python dari banding.c, untuk membandingkan hasil.

Mengeluarkan angka dengan kunci yang sama persis, supaya bisa dibandingkan
baris per baris dengan keluaran C.
"""
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                "..", "..", "kabatask-repo", "src"))

import kabatask as K  # noqa: E402


def baca_hz():
    return os.sysconf("SC_CLK_TCK")


def main():
    smp = K.Sampler()
    smp.sample_system()
    smp.sample_processes()
    n1 = {p.pid: (p.start, p.utime + p.stime) for p in smp.procs}

    time.sleep(1.0)

    smp.sample_system()
    smp.sample_processes()

    for p in smp.procs:
        p.pss = K.read_pss(p.pid)

    total_rss = sum(p.rss for p in smp.procs)
    total_pss = sum((p.pss or p.rss) for p in smp.procs)
    pss_terbaca = sum(1 for p in smp.procs if p.pss)

    print(f"proses_total {len(smp.procs)}")
    print(f"ncpu {smp.ncpu}")
    print(f"pss_terbaca {pss_terbaca}")
    print(f"total_rss {total_rss}")
    print(f"total_pss {total_pss}")
    print(f"mem_total_kb {smp.total_mem // 1024}")
    print(f"cpu_sistem {smp.cpu_util:.2f}")
    print("--- proses ---")
    for p in smp.procs[:10]:
        print(f"{p.pid} {p.name} {p.cpu:.2f} {p.rss} {p.pss}")


if __name__ == "__main__":
    main()
