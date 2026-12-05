# Makefile — KabaTask-C
#
#   make            bangun biner kabatask-c (Tk dilink statis)
#   make test       jalankan tes sampler + model (tanpa GUI)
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

.PHONY: semua test banding asan deb bersih bantu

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
	rm -f $(TEST) $(BANDING) $(BINER)
	rm -rf paket/akar paket/kabatask-c_*.deb

bantu:
	@sed -n '2,10p' Makefile
