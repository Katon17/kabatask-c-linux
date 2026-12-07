# KabaTask-C

[Bahasa Indonesia](README.md) · **English**

![KabaTask-C — Processes page](docs/proses.png)

A **very lightweight** task manager for Linux, written in **C11 + Tk (statically
linked)**. No Python, no GTK, no Electron. One binary, runs straight away — built
for old laptops that are still in daily use.

The layout follows Windows 11 Task Manager: sidebar with
Processes / Performance / About, summary cards, a process table, and 60-second
graphs.

| | |
|---|---|
| **Version** | `1.0.0-m34` |
| **License** | MIT |
| **Language** | C11 (no third-party libraries) |
| **Runtime dependencies** | `libc6`, `libtcl8.6`, `libtk8.6`, `libfreetype6`, `libfontconfig1`, `libx11-6` — all already installed on Ubuntu 22.04 / Mint 21 and newer |
| **RSS with the window open** | 12.2–12.9 MiB (machine dependent) |
| **Time to window** | 35–58 ms (machine dependent) |
| **Tested on** | Linux Mint 22.3 XFCE (ThinkPad X270), Debian 13, Ubuntu 22.04+ |

---

## Contents

- [Install](#install)
- [Usage](#usage)
- [Screenshots](#screenshots)
- [Why the C version](#why-the-c-version)
- [Performance page and honest numbers](#performance-page-and-honest-numbers)
- [Shortcuts and menu entry](#shortcuts-and-menu-entry)
- [Build from source](#build-from-source)
- [Repository layout](#repository-layout)
- [CPU formula](#cpu-formula)
- [Compatibility notes](#compatibility-notes)
- [Troubleshooting](#troubleshooting)
- [Roadmap](#roadmap)
- [License and credits](#license-and-credits)

---

## Install

Download `kabatask-c_1.0.0-m30_amd64.deb` from the
[Releases](https://github.com/Katon17/kabatask-c/releases) page, then **double
click** it (GDebi) or:

```bash
sudo apt install ./kabatask-c_1.0.0-m30_amd64.deb
```

Check it:

```bash
kabatask-c --versi       # version banner (the tool's own output is Indonesian)
kabatask-c --periksa     # what it can read from /proc and /sys, no window opened
```

The command line flags and the diagnostic output stay in Indonesian on purpose:
renaming them would break the guides and issue reports that already exist. The
**application interface itself** switches between Indonesian and English with the
ID / EN button.

### Once after installing

```bash
kabatask-shortcut status     # show what is installed (changes nothing)
kabatask-shortcut pasang     # menu entry + desktop shortcut + panel + Ctrl+Shift+Esc
xfce4-panel -r               # reload the panel so icons refresh
```

(The tool's subcommands are Indonesian: `pasang` = install, `status` = check,
`tuts` = keyboard shortcuts only, `bersihkan` = clean up.)

If you previously used the Python version of KabaTask, see
[Shortcuts and menu entry](#shortcuts-and-menu-entry).

### Uninstall

```bash
sudo apt remove kabatask-c
```

There is no `postinst`/`preinst` script at all — the package only places files.
Reason: on some older machines the icon triggers hang for a long time, and a
post-install script makes GDebi look stuck.

---

## Usage

```bash
kabatask-c                    # open the window
kabatask-c --periksa          # print read status, then exit
kabatask-c --ukur             # print statistics, then open the window
kabatask-c --ukur-saja        # print statistics, then exit (for CI)
kabatask-c --versi            # print version
```

Inside the application:

| Control | Meaning |
|---|---|
| Search box | filter by name or PID |
| **Jeda** (Pause) | stop refreshing the table (so numbers hold still while you read) |
| **ID / EN** | switch language without restarting |
| **Akhiri tugas** (End task) | SIGTERM to the selected process, with confirmation; refuses PID 1 and itself |
| Clicking a card in Performance | switches the right panel: CPU · Memory · Disk · Network · GPU |

CPU scale: **100 % = the whole machine**, same as `top` and XFCE Task Manager.
One full core on a 4-thread machine shows as **25 %**.

---

## Screenshots

**Processes page** — the Memory column uses **PSS**: shared memory is split
across the processes that map it, unlike RSS which counts shared libraries in
full for every process.

![KabaTask-C Processes page](docs/proses.png)

**Performance page** — CPU, memory, disk, network and GPU in one 60-second
graph.

![KabaTask-C Performance page](docs/kinerja.png)

**App icons on every row** — each icon comes from the application's `.desktop`
file (`Icon=`, `Exec=`, `StartupWMClass=`), never guessed from the process name.
Processes without a `.desktop` entry (daemons, `bash`, system services) get a
neutral grey window icon, so no row is left without a marker.

![Processes page with app icons](docs/proses-ikon.png)

The screenshots show the Indonesian interface; the EN button renders the same
layout in English.

---

## Why the C version

Many Linux users avoid Python applications because they must install `python3`
and `python3-tk`. KabaTask-C removes that requirement entirely.

| | KabaTask (Python) | **KabaTask-C** |
|---|---|---|
| Package dependencies | `python3 (>= 3.8)`, `python3-tk` | `libc6`, `libfreetype6`, `libfontconfig1`, `libx11-6` |
| `python3` required? | yes | **no** |
| RSS with the window open | 20.9 MiB | **12.2–12.9 MiB** |
| Time to window | 70.9 ms | **34.6–57.6 ms** |
| Reading `/proc` per process | 0.012 ms | **0.004 ms** |

These numbers come from measuring the same machine with an identical UI
(`ttk::treeview`, 200 rows). Details in [HASIL-UKUR.md](HASIL-UKUR.md) (Indonesian).

The two versions **can coexist**: the packages differ (`kabatask` vs
`kabatask-c`). Since m20 the C package declares `Replaces:`/`Conflicts: kabatask`
because the binary target is the same (`/usr/bin/kabatask-c`) — installing the C
version replaces the Python one cleanly instead of aborting with "trying to
overwrite a file that is also in another package".

---

## Performance page and honest numbers

This section describes the rule this project holds to: **every number must have a
source, and an estimate must be labelled as an estimate.**

### CPU, memory, disk, network

Read directly from `/proc/stat`, `/proc/meminfo`, `/proc/diskstats` and
`/proc/net/dev`. Samples taken less than 0.2 s apart are discarded so the graph
does not jump 0 → 50 % → 0 % because of rounding.

### GPU — four read paths, in order

GPU utilisation is not a single number on Linux; it depends on the driver and the
kernel. KabaTask-C therefore tries four paths and **writes which one it used** in
the card title and the Notes line:

| Order | Source | Needs permission? | Shown as |
|---|---|---|---|
| 1 | `gt_busy` / `gt_busy_percent` in sysfs | no | `· gt_busy (sysfs)` |
| 2 | i915 PMU through `perf_event_open` | **yes** (`perf_event_paranoid <= 0`) | `· PMU i915 (perf)` |
| 3 | RC6 residency (share of time the GPU is awake) | no | `· RC6 residency (sysfs)` |
| 4 | current GPU frequency vs maximum | no | `· perkiraan frekuensi` (frequency estimate) |

Paths 1–3 read real data. Path 4 is an **estimate**, and the panel says so
plainly — it is never disguised as a measured value.

Reading sysfs **never guesses file locations**: every `cardN` under
`/sys/class/drm` is walked (`gt/`, `gt/gt0/`, `power/`, `device/gt/`,
`device/gt/gt0/`) and files are recognised by **name pattern** (`*freq*cur*`,
`*freq*max*`, `*rc6*residency*`). This exists because one real laptop reports the
card name from `card1` while the `gt/` files live under `card0`.

> **Important note on permissions.** The i915 engine event is a **system-wide**
> event, so the kernel only allows it when `perf_event_paranoid <= 0`. `setcap
> cap_perfmon+ep` **does not help** on Ubuntu/Mint kernel 6.8 — the Ubuntu patch
> there only accepts `CAP_SYS_ADMIN` (Launchpad #2131046). That is why the main
> path in this project is RC6 + frequency, which **needs no permission at all**;
> perf numbers are a bonus only if you choose to open them:

```bash
kabatask-perf status              # inspect, changes nothing
sudo kabatask-perf sysctl-0       # paranoid = 0 (SYSTEM WIDE), asks for confirmation
sudo kabatask-perf sysctl-batal   # restore the original value
```

### Other accepted limitations

- **Per-process memory** uses PSS (`/proc/PID/smaps_rollup`) where available,
  because RSS counts shared pages many times over. PSS is always ≤ RSS.
- **Processes owned by other users**: `/proc/PID/io` and part of `smaps_rollup`
  are unreadable without privilege; the application shows what it can read, not
  zero.
- **Graphs are never drawn from empty data.** If there has been no traffic yet,
  the panel says why.

---

## Shortcuts and menu entry

The Python version and the C version use different command names (`kabatask` vs
`kabatask-c`), so old shortcuts point at a file that no longer exists.
`kabatask-shortcut` fixes four places at once, **without sudo** (everything stays
inside your home directory):

```bash
kabatask-shortcut status      # check everything, change nothing
kabatask-shortcut pasang      # fix everything
kabatask-shortcut tuts        # keyboard shortcut only (Ctrl+Shift+Esc)
kabatask-shortcut bersihkan   # remove leftover Python-version entries
```

| Location | How it is handled |
|---|---|
| `~/.local/share/applications/kabatask-c.desktop` | created (wins over a system entry with the same name) |
| `~/Desktop/kabatask-c.desktop` | created if a Desktop folder exists |
| `~/.config/xfce4/panel/launcher-*/…desktop` | overwritten in place, panel layout unchanged |
| xfconf `xfce4-keyboard-shortcuts` | `/commands/custom/<Primary><Shift>Escape` pointed at `kabatask-c` |
| Python-version entries whose Exec no longer exists | removed |

Every file that gets overwritten is copied to `filename.bak` first.

**Why is a separate tool needed for the keyboard shortcut?** Because in XFCE
`Ctrl+Shift+Esc` is not stored in a `.desktop` file but in the xfconf channel
`xfce4-keyboard-shortcuts` as a shell command. Replacing the menu entry does not
fix it, and pressing the key prints:

```
Failed to execute child process "kabatask" (No such file or directory)
```

---

## Build from source

```bash
sudo apt install build-essential tcl8.6-dev tk8.6-dev \
                 libx11-dev libxext-dev libxss-dev libxft-dev \
                 libfontconfig1-dev zlib1g-dev xvfb

make            # release binary + tests + comparison tool
make test       # 68 assertions, no GUI
make asan       # AddressSanitizer + UBSan, must be clean
make uji-fortify  # build with _FORTIFY_SOURCE=3 (Ubuntu default)
make cek-glibc    # must report GLIBC_2.35 or lower
make deb        # build the .deb (Tk statically linked)

# the UI test needs a display
Xvfb :99 -screen 0 1280x800x24 &
DISPLAY=:99 make uji-ui
```

The release binary (`make` assembles this command):

```bash
gcc -O2 -std=c11 -Wall -Wextra -Werror -Isrc -I/usr/include/tcl8.6 \
    -DKABATASK_VERSI='"1.0.0-m22"' \
    -o bin/kabatask-c src/main.c src/ui.c src/tkwrap.c src/model.c \
                      src/proc.c src/shim.c \
    -Wl,-Bstatic -ltk8.6 -ltcl8.6 -Wl,-Bdynamic \
    -lXft -lfontconfig -lX11 -lXss -lXext -lz -lm -ldl -lpthread

ldd bin/kabatask-c | grep -E 'libtk|libtcl'   # must be empty
```

Warnings are errors (`-Werror`). If you add code, read
[CONTRIBUTING.md](CONTRIBUTING.md) (bilingual).

> **Build on Ubuntu 22.04, not on a newer distro.** The binary requests the glibc
> of the machine it was built on, and the static `libtk8.6.a` of newer distros
> pulls in newer glibc symbols. Built on a new runner it demanded glibc 2.42 and
> would not install on Mint 22.3 (glibc 2.39). `make cek-glibc` guards this.

---

## Repository layout

```
src/proc.c          /proc and /sys readers: stat, statm, meminfo, smaps_rollup,
                    diskstats, net/dev, processes, owners, plus i915 GPU sysfs
src/proc.h          API + cpu_pct formula (identical to the Python version)
src/model.c         one tick: read system + processes, compute CPU %, group them
src/model.h         pk_app / pk_grup structures, own/app/background/system category
src/ui.c            Tk interface: dark theme, table, search, pause, ID/EN, graphs
src/ui.h            pk_ui_init / pk_ui_detak / pk_ui_jeda / pk_ui_bebas
src/tkwrap.c        Tcl_Eval wrapper so a Tcl error cannot kill the program
src/main.c          entry point: --versi, --periksa, --ukur, --ukur-saja
src/shim.c          own fmod & C23 symbols → glibc minimum 2.35
tests/test_proc.c   68 assertions: CPU formula, name parsing, PSS ≤ RSS, scan,
                    Disk/Network devices, disk busy time, GPU sysfs
tests/uji_ui.c      UI tests without a human (table, search, pause, i18n, marks)
tests/banding.c     output comparison against the Python version
paket/deb.sh        .deb builder with minimal dependencies
paket/kabatask-perf     perf permission tool (status|sysctl-0|sysctl-batal|hapus)
paket/kabatask-shortcut menu & shortcut tool (status|pasang|tuts|bersihkan)
ikon/               icon sources, nine sizes (16–512 px)
docs/               two screenshots (proses.png, kinerja.png)
HASIL-UKUR.md       all Python vs C measurements (Indonesian)
CHANGELOG.md        change history
CONTRIBUTING.md     contribution rules (bilingual)
README.md           Indonesian README
prototipe.c         early single-file binary (archive, unused)
prototipe.py        early Python version for comparison (archive)
```

---

## CPU formula

Identical to the Python version so numbers from both applications can be
compared:

```c
double pk_cpu_pct(unsigned long long ticks_delta, double dt_sec, int ncpu)
{
    if (dt_sec <= 0.0 || ncpu <= 0) return 0.0;
    return (double)ticks_delta / pk_hz() / dt_sec * 100.0 / ncpu;
}
```

---

## Compatibility notes

### Bundled Tcl/Tk

The binary carries a specific **static Tcl/Tk**. Because `init.tcl` demands an
exact version match, the package also ships the Tcl/Tk script library under
`/usr/lib/kabatask-c/`. Since m7 that library is packed as a **single file**
`skrip.tar.gz` which the binary unpacks itself into
`$XDG_RUNTIME_DIR/kabatask-c-skrip-<uid>/` on first run. Reason: GUI installers
(GDebi, PackageKit) register files one by one, and 346 files made the installer
window look stuck on old machines. Unpacking costs about 34 ms the first time and
nothing afterwards (there is a `.siap` marker).

Without this, on Linux Mint 22.3 (Tcl 8.6.14) you get:

```
version conflict for package "Tcl": have 8.6.16, need exactly 8.6.14
```

The library is deliberately **not** placed in `/usr/share/tcltk/`, because that
folder belongs to the system `libtcl8.6` package and dpkg would refuse.

### glibc

The binary requires **glibc >= 2.35** (Ubuntu 22.04 / Mint 21 and newer).
`src/shim.c` patches two sources of a glibc 2.38 requirement:

1. **`fmod`** — called from inside the statically linked `libtk8.6.a`.
2. **`__isoc23_sscanf` / `__isoc23_strtoull` / …** — since glibc 2.38 the headers
   redirect the ordinary functions to these C23 symbols. Without the patch the
   binary requires `GLIBC_2.38` and fails on Ubuntu 22.04 with
   `version 'GLIBC_2.38' not found`.

Verify:

```bash
objdump -T /usr/bin/kabatask-c | grep -oP 'GLIBC_[0-9.]+' | sort -uV | tail -1
# must be GLIBC_2.35, not 2.38
```

---

## Troubleshooting

<details>
<summary><b>The GPU panel says it cannot read anything</b></summary>

Run:

```bash
kabatask-c --periksa
find /sys/class/drm -maxdepth 4 \( -name "*freq*" -o -name "*rc6*" \) 2>/dev/null
```

What to look at in `--periksa`:

- `frekuensi kini/maks` — if `-1`, the sysfs file was not found (not a permission issue)
- `izin perf (errno)` — `0` = actually opened; `13` = denied by the kernel; `-1` = the event file does not exist

If you see `errno 13` and want perf numbers, read the
[permission note](#gpu--four-read-paths-in-order) above.
</details>

<details>
<summary><b>The taskbar icon is still Tk's default icon</b></summary>

Check the window class:

```bash
xprop WM_CLASS            # then click the KabaTask-C window
```

- `WM_CLASS = "tk", "Tk"` → you are running an older build (m19 or below)
- `WM_CLASS = "kabatask-c", "Kabatask-c"` → correct, matches `StartupWMClass`

If that is right but the icon is still old:

```bash
sudo gtk-update-icon-cache -f /usr/share/icons/hicolor
xfce4-panel -r
```
</details>

<details>
<summary><b>Ctrl+Shift+Esc prints "Failed to execute child process kabatask"</b></summary>

```bash
kabatask-shortcut tuts
```
</details>

<details>
<summary><b>Installing through GDebi looks stuck</b></summary>

Wait — do not delete `/var/lib/dpkg/lock*`. That lock protects the dpkg database;
removing it can break the system. If it really is stuck, check who holds it:

```bash
sudo fuser -v /var/lib/dpkg/lock-frontend
```
</details>

<details>
<summary><b>"version conflict for package Tcl"</b></summary>

The package is incomplete — `/usr/lib/kabatask-c/skrip.tar.gz` is missing.
Reinstall:

```bash
sudo apt install --reinstall ./kabatask-c_1.0.0-m30_amd64.deb
```
</details>

---

## Roadmap

- [x] **M1** — skeleton + `/proc` sampler (CPU %, memory, PSS)
- [x] **M2** — process table from `/proc` + search box + pause + ID/EN i18n
- [x] **M3** — Windows 11 style layout: sidebar, summary cards, Performance, About
- [x] **M4** — Disk/Network pages with graphs on their own scale
- [x] **M5** — GPU: `gt_busy` → i915 PMU → RC6 → frequency estimate
- [x] **M6** — sysfs reads stop guessing file locations; honest perf errno
- [x] **M7** — nine icon sizes, `wm iconphoto`, correct WM_CLASS
- [x] **M8** — official shortcut replacing the Python version (`kabatask-shortcut`)
- [ ] **Next** — automated releases (tag → `.deb` + AppImage), Wayland support
      when Tk is ready, and a Javanese translation

---

## License and credits

MIT — see [LICENSE](LICENSE). Same as the [Python version of KabaTask](https://github.com/Katon17/kabatask).

Made in Semarang by **Katon Bagaskoro**, with help from 19 AI models.

Support development: [Saweria](https://saweria.co/kabako) · [Ko-fi](https://ko-fi.com/katonbagaskoro)

---

## Version history

The full m1 → m30 table is in [CHANGELOG.md](CHANGELOG.md) (Indonesian). The last
three:

| Version | Summary |
| ------- | --- |
| `1.0.0-m34` | **New screenshots** from a real machine (Mint 22.3): the Processes page with its Memory (PSS) column and the Performance page. Six old images removed; `tests/uji_ui` (a build artefact) left the repo. |
| `1.0.0-m33` | **The app opens again on Mint 22.3.** m32 shipped a copy of the Tcl scripts from 22.04 (8.6.12) and used it without checking the version; on a machine with Tcl 8.6.16 Tcl refused and the window never appeared. Bundled scripts are now used only when their version provably matches, and the package no longer ships Tcl scripts at all. |
| `1.0.0-m32` | **An outdated CI step was inverted.** A leftover from the static-Tk era rejected dynamic libtk/libtcl — the opposite of what m31 wants. The step now checks the dynamic libraries really are used **and** that `--tcl` reports "cocok" (matching). Confirmed in an ubuntu:22.04 container that the UI tests pass. |
| `1.0.0-m31` | **Tk/Tcl linked dynamically + memory figures no longer flicker.** Libraries and scripts come from the same package, so versions always match (the root of the recurring `version conflict`). Binary 133 KB, `.deb` 1.25 MB, glibc 2.34. PSS from a full read is now remembered, so the memory column no longer jumps PSS→RSS. |
| `1.0.0-m30` | **Tcl/Tk script versions are matched, not guessed.** `make skrip` installs the matching script package and proves it via `kabatask-c --tcl`; CI runs it before the UI tests. |
| `1.0.0-m29` | **Tcl script directories are searched in a better order.** System directories come first, `/usr/share/tcl8.6` is now a candidate, and the bundled copy is the last resort. |
| `1.0.0-m28` | **Tcl/Tk versions are checked, not guessed.** `tk_cari_skrip()` picks the script directory whose `require -exact` matches `Tcl_GetVersion()`; when none matches it says so plainly ("linked 8.6.16, system 8.6.12"). |
| `1.0.0-m27` | **RSS and PSS from one kernel snapshot.** A single `smaps_rollup` read returns both, so the Memory column cannot show "PSS > RSS" because of timing (measured in 20 of 20 samples on a growing process). |
| `1.0.0-m26` | **RSS and PSS guaranteed to come from the same process.** `/proc/<pid>` is opened `O_PATH` and read via `openat()`, its inode (`stat_ino`) is matched, and a PSS result is discarded if the PID was recycled. Two brittle test assertions were fixed. |
| `1.0.0-m25` | **The "Application Error" dialog while typing in the search box is gone.** `proc kabatask_petunjuk {}` took no arguments, yet Tcl calls `trace variable` callbacks with three — so every change to `::cari` failed with `wrong # args` and Tk raised a modal error box that froze the app. The procedure is now `{args}` and is no longer invoked from the trace (the renderer calls it). Background errors no longer become dialogs at all: a `bgerror` handler writes them to the status bar, so a script typo can never lock the app. |
| `1.0.0-m24` | **The Memory column now uses PSS instead of RSS.** RSS counts every shared library page (libc, libX11, GTK) in full for every process that maps it — four processes sharing a 2 MB libc report 8 MB while only 2 MB of RAM is used. PSS splits shared pages across their users, so the memory column summed over all processes equals RAM actually used. Measured here: 4 Python processes → RSS 55.9 MB vs PSS 37.3 MB, meaning **18.6 MB (33%) used to be double-counted**. PSS is read round-robin (48 processes per tick, kept between ticks so the number does not flicker), so the app stays light; clicking the column header recomputes the whole table at once. Also fixed: the "Cari nama atau PID" placeholder no longer covers the text you type. |
| `1.0.0-m23` | **The search box finally filters.** The entry had no `-textvariable`, so `$::cari` (which the filter reads) was never filled — you could type into it with no effect. It is now bound to `::cari` through a `trace`, so typing, pasting, deleting and capitals all filter (before, only `<KeyRelease>` did). The status bar reports the number of matches (`· cari sys: 4 cocok`), so a search with no results is obvious, and **Esc** clears the box. The old test was fixed too: it set `::cari` directly and therefore passed while the box was broken — it now types into the entry. |
| `1.0.0-m22` | **The selected row no longer loses its highlight on heavy rows.** The report "the blue mark disappears, usually when usage is above 1 GB" was not about the number itself: a row such as `firefox-bin (83112)` becomes `firefox-bin (3 processes)` when the group member count changes, and the old matching relied on the PID inside that text. The selection is now stored as **group name + PID**, dropped only after four consecutive ticks without a match, and **End task** looks the group up by name — it used to use a row index that changes every tick and could end up pointing at a different process. Two new tests: the mark survives 6/6 redraws, and a grouped row stays selectable. |
| `1.0.0-m21` | **Keyboard shortcut fixed too.** XFCE stores `Ctrl+Shift+Esc` in the xfconf channel `xfce4-keyboard-shortcuts` (`/commands/custom/<Primary><Shift>Escape`), not in a `.desktop` file, so replacing the menu entry did not help and pressing the key printed *"Failed to execute child process 'kabatask'"*. `kabatask-shortcut` now reads that channel, lists stale entries under `status`, and rewrites them under `pasang`. The key binding itself is untouched, only the command. |
| `1.0.0-m20` | **Official shortcut replacing the Python version.** (a) The window registered as `tk`/`Tk` instead of `KabaTask-C` — `argv0` is now set before `Tk_Init`, giving `WM_CLASS = kabatask-c`/`Kabatask-c`; (b) the `.desktop` file had no `StartupWMClass`; (c) the package did not declare `Replaces/Conflicts kabatask` even though both install the same binary path. Also adds the new **`kabatask-shortcut`** tool. |
