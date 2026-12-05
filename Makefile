# Makefile — KabaTask-C
#
#   make            bangun biner kabatask-c (Tk dilink statis)
#   make test       jalankan tes sampler + model (tanpa GUI)
#   make uji-ui     uji antarmuka di X virtual (butuh Xvfb/DISPLAY)
#   make banding    bandingkan sampler C dengan versi Python
#   make asan       bangun dengan AddressSanitizer + UBSan lalu tes
#   make deb        bungkus .deb (Tk dilink statis, dependensi minimal)
#   make bersih     hapus hasil build

NAMA      := kabatask-c
VERSI     := $(shell cat VERSION)
ARCH      := $(shell dpkg --print-architecture 2>/dev/null || echo amd64)

CC        ?= gcc
CFLAGS    ?= -O2 -std=c11 -Wall -Wextra
CFLAGS    += -Isrc
LDFLAGS   ?=

# Tk/Tcl: coba pkg-config dulu, kalau tidak ada pakai jalur manual
TCL_INC   := $(shell pkg-config --cflags tcl 2>/dev/null || echo -I/usr/include/tcl8.6)
TCL_LIBS  := $(shell pkg-config --libs tk 2>/dev/null || echo -ltk8.6 -ltcl8.6 -lX11)

# Pustaka statis Tk butuh Xft, fontconfig, Xss, Xext, z
X_LIBS    := -lXft -lfontconfig -lX11 -lXss -lXext -lz -lm -ldl -lpthread

# Shim: src/shim.c menyediakan fmod sendiri supaya biner tidak menuntut glibc 2.38
INTI      := src/proc.c src/model.c src/shim.c
GUI       := src/main.c src/ui.c src/tkwrap.c
BINER     := bin/kabatask-c

TEST      := tests/test_proc
BANDING   := tests/banding
UJI_UI    := tests/uji_ui

.PHONY: semua test banding uji-ui asan deb bersih bantu cek-glibc uji-fortify

semua: $(BINER) $(TEST) $(BANDING)
	@echo
	@echo "Siap. Biner: $(BINER)  (versi $(VERSI))"
	@echo "Uji cepat:   make test"

$(BINER): $(GUI) $(INTI) src/*.h VERSION
	@mkdir -p bin
	$(CC) $(CFLAGS) -DVERSION_PAKET='"$(VERSI)"' -DKABATASK_VERSI='"$(VERSI)"' \
	  -o $@ $(GUI) $(INTI) $(TCL_INC) \
	  -Wl,-Bstatic -ltk8.6 -ltcl8.6 -Wl,-Bdynamic $(X_LIBS)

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

$(UJI_UI): tests/uji_ui.c src/ui.c src/tkwrap.c $(INTI) src/*.h
	@mkdir -p tests
	$(CC) $(CFLAGS) -o $@ tests/uji_ui.c src/ui.c src/tkwrap.c $(INTI) $(TCL_INC) \
	  -Wl,-Bstatic -ltk8.6 -ltcl8.6 -Wl,-Bdynamic $(X_LIBS)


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

bersih:
	rm -f $(TEST) $(BANDING) $(UJI_UI) $(BINER)
	rm -rf paket/akar paket/kabatask-c_*.deb

bantu:
	@sed -n '2,10p' Makefile
