# Makefile — KabaTask-C
#
#   make            bangun biner kabatask-c (Tk/Tcl dilink dinamis)
#   make test       jalankan tes sampler + model (tanpa GUI)
#   make uji-ui     uji antarmuka di X virtual (butuh Xvfb/DISPLAY)
#   make banding    bandingkan sampler C dengan versi Python
#   make asan       bangun dengan AddressSanitizer + UBSan lalu tes
#   make deb        bungkus .deb (Tk/Tcl dinamis, dependensi minimal)
#   make skrip      samakan versi skrip Tcl/Tk dengan pustaka yang dilink (sudo)
#   make tcl-versi  cetak versi Tcl/Tk yang dilink + folder skrip yang dipilih
#   make bersih     hapus hasil build

NAMA      := kabatask-c
VERSI     := $(shell cat VERSION)
ARCH      := $(shell dpkg --print-architecture 2>/dev/null || echo amd64)

CC        ?= gcc
CFLAGS    ?= -O2 -std=c11 -Wall -Wextra
CFLAGS    += -Isrc
LDFLAGS   ?=

# Tk/Tcl: coba pkg-config dulu, kalau tidak ada pakai jalur manual.
#
# Versi pustaka ditanyakan ke compiler-spec Tcl, bukan ditebak.
TCL_INC   := $(shell pkg-config --cflags tcl 2>/dev/null || echo -I/usr/include/tcl8.6)
TCL_LIBS  := $(shell pkg-config --libs tk 2>/dev/null || echo -ltk8.6 -ltcl8.6 -lX11)

# MESIN INI punya DUA Tcl: header di /usr/include/tcl8.6 (bisa 8.6.16) dan
# pustaka dinamis yang dipakai mesin pengguna (libtcl8.6.so, 8.6.12 di
# Ubuntu 22.04 / 8.6.16 di 24.04). Kalau biner dilink statis ke pustaka yang
# TIDAK sama dengan pustaka dinamis sistem, skrip Tcl-nya tidak akan cocok:
#
#   version conflict for package "Tcl": have 8.6.16, need exactly 8.6.12
#
# Karena itu pustaka Tk/Tcl sengaja DILINK DINAMIS. Ukurannya lebih kecil,
# skrip selalu cocok dengan pustaka yang sama (dpkg menjamin keduanya satu
# paket), dan .deb yang dibangun di runner mana pun tetap benar di mesin
# pengguna. Versi minimum yang dituntut dicatat sebagai Depends.
# Versi PUSTAKA DINAMIS yang akan ada di mesin pengguna (bukan versi header).
LIB_TCL_VERSI := $(shell dpkg-query -W -f='$${Version}' libtcl8.6 2>/dev/null | sed 's/[^0-9.].*//')
# Tanda kutip di dalam Makefile merepotkan: ambil angka dari baris itu saja.
HDR_TCL_VERSI := $(shell sed -n '/^#define TCL_PATCH_LEVEL/{s/[^0-9.]//g;p;q}' /usr/include/tcl8.6/tcl.h 2>/dev/null)
HDR_TCL_VERSI := $(if $(HDR_TCL_VERSI),$(HDR_TCL_VERSI),$(TCL_PENUH))
CAMPUR        := $(if $(LIB_TCL_VERSI),$(if $(filter $(LIB_TCL_VERSI),$(HDR_TCL_VERSI)),,ya),)

PUSTAKA_TCL := -ltk8.6 -ltcl8.6
TCL_MAYOR := $(shell echo 'puts [lindex [split [info tclversion] .] 0]' | tclsh 2>/dev/null)
TCL_MINOR := $(shell echo 'puts [lindex [split [info tclversion] .] 1]' | tclsh 2>/dev/null)
TCL_MAYOR := $(if $(TCL_MAYOR),$(TCL_MAYOR),8)
TCL_MINOR := $(if $(TCL_MINOR),$(TCL_MINOR),6)
TCL_SERI  := $(TCL_MAYOR).$(TCL_MINOR)
TCL_PENUH := $(shell echo 'puts [info patchlevel]' | tclsh 2>/dev/null)
TCL_PENUH := $(if $(TCL_PENUH),$(TCL_PENUH),$(TCL_SERI))

# Tk butuh Xft, fontconfig, Xss, Xext, z
X_LIBS    := -lXft -lfontconfig -lX11 -lXss -lXext -lz -lm -ldl -lpthread

# Shim: src/shim.c menyediakan fmod sendiri supaya biner tidak menuntut glibc 2.38
INTI      := src/proc.c src/model.c src/shim.c
IKON      := src/ikon.c
GUI       := src/main.c src/ui.c src/tkwrap.c $(IKON)
BINER     := bin/kabatask-c

TEST      := tests/test_proc
BANDING   := tests/banding
UJI_UI    := tests/uji_ui

.PHONY: semua test banding uji-ui asan deb bersih bantu cek-glibc uji-fortify \
        tcl-versi skrip periksa-versi

semua: $(BINER) $(TEST) $(BANDING)
	@echo
	@echo "Siap. Biner: $(BINER)  (versi $(VERSI))"
	@echo "Uji cepat:   make test"

$(BINER): $(GUI) $(INTI) src/*.h VERSION
	@mkdir -p bin
	$(CC) $(CFLAGS) -DVERSION_PAKET='"$(VERSI)"' -DKABATASK_VERSI='"$(VERSI)"' \
	  -o $@ $(GUI) $(INTI) $(TCL_INC) \
	  $(PUSTAKA_TCL) $(X_LIBS)

$(TEST): tests/test_proc.c src/proc.c src/model.c src/proc.h src/model.h
	@mkdir -p tests
	$(CC) $(CFLAGS) -o $@ tests/test_proc.c src/proc.c src/model.c

$(BANDING): tests/banding.c src/proc.c src/proc.h
	@mkdir -p tests
	$(CC) $(CFLAGS) -o $@ tests/banding.c src/proc.c

test: $(TEST)
	@./$(TEST)

banding: $(BANDING)
	@./$(BANDING)

$(UJI_UI): tests/uji_ui.c src/ui.c src/tkwrap.c $(IKON) $(INTI) src/*.h
	@mkdir -p tests
	$(CC) $(CFLAGS) -o $@ tests/uji_ui.c src/ui.c src/tkwrap.c $(IKON) $(INTI) $(TCL_INC) \
	  $(PUSTAKA_TCL) $(X_LIBS)


# Uji build dengan fortify, meniru Ubuntu:
#   - Ubuntu 22.04 ke atas: gcc SUDAH mendefinisikan _FORTIFY_SOURCE sendiri,
#     jadi -D langsung memberi "error: _FORTIFY_SOURCE redefined [-Werror]".
#     Karena itu -U dulu (hapus bawaan), baru -D.
#   - Fortify menambahkan warn_unused_result pada system(), fscanf(), dst.
#     Itu yang dulu membuat tests/test_proc.c gagal di runner.
uji-fortify:
	@$(MAKE) --no-print-directory bersih >/dev/null
	@$(MAKE) --no-print-directory \
	    CFLAGS="-O2 -std=c11 -Wall -Wextra -Werror -Isrc -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3" \
	    semua >/dev/null
	@echo "uji-fortify: bersih (build dengan _FORTIFY_SOURCE=3)"

# Biner harus bisa jalan di Ubuntu 22.04 / Mint 21 (glibc 2.35). Kalau angka ini
# naik, biasanya karena dikompilasi di distro yang lebih baru: pustaka statis
# Tk/Tcl di distro itu menarik simbol glibc baru. Bangun di Ubuntu 22.04.
cek-glibc: $(BINER)
	@tertinggi=$$(objdump -T $(BINER) | grep -oP 'GLIBC_[0-9.]+' | sort -uV | tail -1); \
	echo "glibc tertinggi yang dituntut: $$tertinggi"; \
	if [ "$$tertinggi" \> "GLIBC_2.35" ]; then \
	    echo "GALAT: $$tertinggi > GLIBC_2.35 → biner tidak jalan di Ubuntu 22.04/Mint 21"; \
	    echo "       bangun di Ubuntu 22.04 (lihat .github/workflows/ci.yml)"; \
	    exit 1; \
	fi

uji-ui: $(UJI_UI)
	@if [ -z "$$DISPLAY" ]; then \
	  echo "DISPLAY kosong. Jalankan X virtual dulu:"; \
	  echo "  Xvfb :99 -screen 0 1280x800x24 &"; \
	  echo "  DISPLAY=:99 make uji-ui"; \
	  exit 1; \
	fi
	@./$(UJI_UI)

# AddressSanitizer + UndefinedBehaviorSanitizer: wajib untuk kode C
asan:
	$(CC) -g -O1 -std=c11 -Wall -Wextra -Isrc -fsanitize=address,undefined \
	  -fno-omit-frame-pointer -o /tmp/kabatask-asan-tes \
	  tests/test_proc.c src/proc.c src/model.c
	@/tmp/kabatask-asan-tes
	@echo "asan: bersih"

deb: semua
	@sh paket/deb.sh "$(VERSI)" "$(ARCH)"

# ---------------------------------------------------------------------------
# Menyamakan versi Tcl/Tk: "masalah init.tcl" jadi tidak mungkin terjadi.
#
# Biner ini membawa Tcl/Tk STATIS, tetapi skrip pustakanya (init.tcl, tk.tcl)
# dibaca dari sistem. Kalau versinya berbeda, Tcl MENOLAK — dan tidak bisa
# dipaksa: terbukti, Tcl 8.6.16 menolak init.tcl 8.6.12 ("version conflict").
#
# Jadi masalahnya bukan "cari folder yang cocok", melainkan "pastikan yang
# dipasang memang satu versi". Dua target di bawah melakukan itu:
#
#   make skrip        pasang paket skrip Tcl/Tk yang SERI-nya sama dengan
#                     pustaka yang dilink (butuh sudo, dipakai CI & mesin lokal)
#   make tcl-versi    cetak versi yang dilink + hasil pemilihan folder skrip
#
# Kalau tidak ada paket yang sepadan, `make skrip` berhenti dengan pesan jelas:
# CI jadi merah dengan sebab yang terbaca, bukan "Can't find a usable init.tcl".
# ---------------------------------------------------------------------------
tcl-versi: $(BINER)
	@./$(BINER) --tcl

# Mesin dengan header Tcl dan pustaka Tcl BERBEDA versi tidak bisa dipakai
# membangun: skrip sistem hanya cocok dengan salah satunya, dan Tcl menuntut
# kecocokan persis. Di mesin begitu, menyerahlah dengan pesan jelas — jangan
# kirim .deb yang pasti rusak.
periksa-versi:
	@echo "header Tcl     : $(HDR_TCL_VERSI)"
	@echo "pustaka libtcl : $(LIB_TCL_VERSI)"
	@if [ -n "$(CAMPUR)" ]; then \
	  echo "GALAT: header Tcl ($(HDR_TCL_VERSI)) dan pustaka libtcl8.6"; \
	  echo "       ($(LIB_TCL_VERSI)) BEDA VERSI di mesin ini."; \
	  echo "       Skrip Tcl hanya cocok dengan salah satunya, jadi biner hasil"; \
	  echo "       build di sini tidak bisa memakai skrip sistem."; \
	  echo "       Perbaiki dulu: sudo apt install --reinstall libtcl8.6-dev libtk8.6-dev"; \
	  exit 1; \
	fi
	@echo "header dan pustaka satu versi: $(HDR_TCL_VERSI)"

skrip: periksa-versi
	@echo "Pustaka Tcl/Tk dilink : $(TCL_PENUH)"
	@# Coba paket yang PERSIS sepadan dulu, baru paket seri. Paket skrip Tcl
	@# duduk di paket pustaka: libtcl8.6 membawa /usr/share/tcltk/tcl8.6.
	@for p in \
	    tcl$(TCL_PENUH) tk$(TCL_PENUH) libtcl$(TCL_SERI)-=$(TCL_PENUH) \
	    libtk$(TCL_SERI)-=$(TCL_PENUH) tcl$(TCL_SERI) tk$(TCL_SERI) \
	    libtcl$(TCL_SERI) libtk$(TCL_SERI); do \
	  if apt-get install -y --no-install-recommends $$p >/dev/null 2>&1; then \
	    echo "  terpasang: $$p"; \
	  fi; \
	done; \
	for f in /usr/share/tcltk/tcl$(TCL_SERI)/init.tcl /usr/share/tcl$(TCL_SERI)/init.tcl; do \
	  if [ -r "$$f" ]; then echo "  $$f: $$(grep -m1 'require -exact' $$f)"; fi; \
	done; \
	if ./$(BINER) --tcl | grep -q "status        : cocok"; then \
	  echo "versi Tcl/Tk cocok."; \
	else \
	  echo "GALAT: skrip Tcl/Tk $(TCL_PENUH) tidak tersedia di sistem ini,"; \
	  echo "       padahal biner memakai Tcl $(TCL_PENUH) (dinamis)."; \
	  echo "       Tcl MENOLAK skrip versi lain (bukan peringatan, tapi galat),"; \
	  echo "       jadi uji antarmuka tidak bisa jalan sampai versinya sama."; \
	  ./$(BINER) --tcl; \
	  exit 1; \
	fi

bersih:
	rm -f $(TEST) $(BANDING) $(UJI_UI) $(BINER)
	rm -rf paket/akar paket/kabatask-c_*.deb

bantu:
	@sed -n '2,10p' Makefile
