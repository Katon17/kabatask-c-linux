# Makefile — KabaTask-C
#
#   make            bangun biner kabatask-c
#   make test       jalankan tes sampler (tanpa GUI)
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
# Shim: src/shim.c menyediakan fmod sendiri supaya biner tidak menuntut glibc 2.38
SHIM      := src/shim.c
TCL_INC   := $(shell pkg-config --cflags tcl 2>/dev/null || echo -I/usr/include/tcl8.6)
TCL_LIB   := $(shell pkg-config --libs tk 2>/dev/null || echo -ltk8.6 -ltcl8.6 -lX11)

SRC_INTI  := src/proc.c
SRC_UI    := src/proc.c
TEST      := tests/test_proc
BANDING   := tests/banding

.PHONY: semua test banding asan deb bersih bantu

semua: $(TEST) $(BANDING)
	@echo
	@echo "Siap. Jalankan:  make test"

$(TEST): tests/test_proc.c src/proc.c src/proc.h
	@mkdir -p tests
	$(CC) $(CFLAGS) -o $@ tests/test_proc.c src/proc.c

$(BANDING): tests/banding.c src/proc.c src/proc.h
	@mkdir -p tests
	$(CC) $(CFLAGS) -o $@ tests/banding.c src/proc.c

test: $(TEST)
	@./$(TEST)

banding: $(BANDING)
	@./$(BANDING)

# AddressSanitizer + UndefinedBehaviorSanitizer: wajib untuk kode C
asan: CFLAGS += -g -fsanitize=address,undefined -fno-omit-frame-pointer
asan: test

deb: semua
	@sh paket/deb.sh "$(VERSI)" "$(ARCH)"

bersih:
	rm -f $(TEST) $(BANDING) prototipe prototipe-statis
	rm -rf paket/kabatask_*.deb paket/akar

bantu:
	@sed -n '2,12p' Makefile
