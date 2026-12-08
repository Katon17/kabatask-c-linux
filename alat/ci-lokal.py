#!/usr/bin/env python3
"""ci-lokal.py — jalankan .github/workflows/ci.yml DI MESIN SENDIRI,
persis seperti GitHub menjalankannya.

Kenapa alat ini ada
-------------------
Dua kali perbaikan dinyatakan "hijau" padahal CI GitHub merah. Sebabnya
bukan kode, melainkan CARA mengujinya:

1. Skrip CI dulu diuji dengan `bash skrip.sh` — tanpa `-e`, tanpa `pipefail`.
   Gabungan `set -e` + SIGPIPE (dari `dpkg-deb | grep -q`) tidak pernah
   muncul, sehingga pemeriksaan isi .deb terlihat lolos padahal tidak
   memeriksa apa pun (m40).
2. Langkah-langkah dulu disalin dengan tangan ke skrip lain. Setiap salinan
   adalah kesempatan menyimpang; satu kutip yang salah membuat hasil uji
   tidak berarti apa-apa.

Alat ini tidak menyalin apa pun. Ia MEMBACA ci.yml, mengambil setiap
langkah, dan menjalankannya sebagai proses `bash` tersendiri dengan baris
`shell:` yang sama seperti di workflow — di dalam `container:` yang sama.

Pemakaian
---------
    python3 alat/ci-lokal.py                 # di dalam repo, podman
    python3 alat/ci-lokal.py --kering        # cetak rencana, jangan jalankan
    python3 alat/ci-lokal.py --langkah 8     # mulai dari langkah nomor 8

Butuh: podman (atau docker) dan image `container:` dari workflow.

Catatan kepemilikan berkas
--------------------------
Kontainer berjalan sebagai root, dan langkah "Bungkus .deb" menulis ke
`paket/` di dalam repo. Setelah selesai, berkas-berkas itu milik root
sehingga `make deb` berikutnya gagal dengan "Permission denied". Kalau itu
terjadi:

    sudo chown -R "$USER:$USER" .
    sudo rm -rf paket/akar

Menjalankan alat ini dengan `sudo` membuat masalah itu lebih sering, karena
berkas yang dibuat di sisi host juga menjadi milik root.
"""

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

try:
    import yaml
except ImportError:
    sys.exit("butuh PyYAML: pip install pyyaml")


def baca_workflow(jalur):
    with open(jalur, encoding="utf-8") as f:
        return yaml.safe_load(f)


def ambil_job(wf):
    jobs = wf.get("jobs") or {}
    if len(jobs) != 1:
        sys.exit(f"workflow ini punya {len(jobs)} job; alat ini menangani satu job")
    nama, job = next(iter(jobs.items()))
    return nama, job


def shell_efektif(wf, job):
    """Baris `shell:` yang dipakai GitHub untuk job ini."""
    job_shell = (((job.get("defaults") or {}).get("run") or {}).get("shell"))
    wf_shell = (((wf.get("defaults") or {}).get("run") or {}).get("shell")) or "bash -e {0}"
    return job_shell or wf_shell


def langkah_teks(job):
    """Ambil langkah-langkah beserta perintahnya; `uses:` ditandai."""
    hasil = []
    for s in job.get("steps") or []:
        nama = s.get("name") or s.get("uses") or "(tanpa nama)"
        if "run" in s:
            hasil.append((nama, s["run"]))
        else:
            hasil.append((nama, None))
    return hasil


def siapkan_bash(baris_shell):
    """Ubah `bash --noprofile --norc -eo pipefail {0}` menjadi argv bash.

    {0} diganti nama berkas skrip yang kita tulis, dan kita menjalankan
    `bash <opsi...> /tmp/langkah.sh` — jalur yang sama persis dengan GitHub.
    """
    bagian = baris_shell.split()
    if bagian[0] != "bash":
        sys.exit(f"hanya shell 'bash' yang didukung, dapat: {baris_shell}")
    opsi = bagian[1:]
    if "{0}" not in opsi:
        sys.exit(f"baris shell tidak memuat {{0}}: {baris_shell}")
    argv = ["bash"] + [o for o in opsi if o != "{0}"]
    return argv + ["/tmp/langkah.sh"]


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--workflow", default=".github/workflows/ci.yml")
    ap.add_argument("--kering", action="store_true", help="cetak rencana saja")
    ap.add_argument("--langkah", type=int, default=1, help="mulai dari langkah ini")
    ap.add_argument("--mesin", default=None, help="podman/docker (otomatis)")
    ap.add_argument("--repositori", default=".", help="salinan repo yang dipakai")
    ap.add_argument("--simpan-log", default=None, help="tulis log lengkap ke berkas")
    args = ap.parse_args()

    wf = baca_workflow(args.workflow)
    _, job = ambil_job(wf)
    baris_shell = shell_efektif(wf, job)
    argv_bash = siapkan_bash(baris_shell)
    image = job.get("container") or "ubuntu:22.04"
    if isinstance(image, dict):
        image = image.get("image", "ubuntu:22.04")

    langkah = langkah_teks(job)
    print(f"workflow      : {args.workflow}")
    print(f"job           : {job.get('name')}")
    print(f"container     : {image}")
    print(f"shell         : {baris_shell}")
    print(f"jumlah langkah: {len(langkah)}")
    print()

    if args.kering:
        for no, (nama, perintah) in enumerate(langkah, 1):
            tanda = "(uses: dilewati)" if perintah is None else ""
            print(f" {no:>2}. {nama} {tanda}")
        return 0

    mesin = args.mesin or ("podman" if shutil.which("podman") else
                           "docker" if shutil.which("docker") else None)
    if not mesin:
        sys.exit("butuh podman atau docker")

    repo = os.path.abspath(args.repositori)
    if not os.path.isdir(os.path.join(repo, ".git")) and not os.path.isfile(
            os.path.join(repo, "Makefile")):
        sys.exit(f"{repo} tidak terlihat seperti repo proyek")

    log = open(args.simpan_log, "w", encoding="utf-8") if args.simpan_log else None
    gagal = []

    def tulis(teks):
        print(teks, flush=True)
        if log:
            log.write(teks + "\n")
            log.flush()

    # SATU kontainer untuk SEMUA langkah.
    #
    # Versi pertama alat ini menjalankan tiap langkah dengan `podman run --rm`,
    # sehingga paket yang dipasang di langkah "Pasang perkakas" hilang sebelum
    # langkah berikutnya — hasilnya "make: command not found" di 11 langkah.
    # GitHub memakai satu kontainer dari awal sampai akhir job, jadi di sini
    # pun begitu: kontainer dinyalakan sekali, tiap langkah masuk lewat exec.
    nama_kontainer = f"kabatask-ci-{os.getpid()}"
    subprocess.run([mesin, "rm", "-f", nama_kontainer],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    nyala = subprocess.run(
        [mesin, "run", "-d", "--name", nama_kontainer,
         "--network=host", "--cgroupns=host",
         "--security-opt", "seccomp=unconfined",
         "-v", f"{repo}:/kerja:Z", "-w", "/kerja", image,
         "sleep", "infinity"],
        text=True, capture_output=True)
    if nyala.returncode != 0:
        sys.exit("gagal menyalakan kontainer:\n" + nyala.stderr)
    tulis(f"(kontainer {nama_kontainer} menyala)")

    try:
        for no, (nama, perintah) in enumerate(langkah, 1):
            if no < args.langkah:
                continue
            tulis(f"=== LANGKAH {no}: {nama}")
            if perintah is None:
                tulis("  -> DILEWATI (langkah uses:)")
                continue
            with tempfile.NamedTemporaryFile("w", suffix=".sh", delete=False,
                                             encoding="utf-8") as f:
                f.write(perintah)
                jalur = f.name
            try:
                subprocess.run([mesin, "cp", jalur, f"{nama_kontainer}:/tmp/langkah.sh"],
                               check=True, stdout=subprocess.DEVNULL)
            finally:
                os.unlink(jalur)
            hasil = subprocess.run(
                [mesin, "exec", "-w", "/kerja", nama_kontainer] + argv_bash,
                text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            tulis(hasil.stdout.rstrip())
            if hasil.returncode == 0:
                tulis("  -> OK")
            else:
                tulis(f"  -> GAGAL (kode {hasil.returncode})")
                gagal.append(nama)
    finally:
        subprocess.run([mesin, "rm", "-f", nama_kontainer],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    tulis("")
    if gagal:
        tulis(f"{len(gagal)} LANGKAH GAGAL: " + ", ".join(gagal))
        return 1
    tulis("SEMUA LANGKAH CI LOLOS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
