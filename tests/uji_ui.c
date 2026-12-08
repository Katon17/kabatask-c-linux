/* uji_ui.c — uji antarmuka tanpa manusia: apakah tabel benar-benar terisi
 * proses sungguhan, dan apakah tombol-tombolnya bekerja.
 *
 * Butuh DISPLAY (X asli atau Xvfb):
 *   Xvfb :99 -screen 0 1280x800x24 &
 *   DISPLAY=:99 ./tests/uji_ui
 */
#define _POSIX_C_SOURCE 200809L
#include <tk.h>

#include "tkwrap.h"
#include "ui.h"
#include "ikon.h"
#include <dirent.h>
#include "proc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <fcntl.h>

static int gagal = 0;

/* Proses anak uji PSS.
 *
 * Kita butuh proses yang (a) milik pengguna yang sama sehingga
 * /proc/<pid>/smaps_rollup boleh dibaca, dan (b) jumlah PSS-nya bisa
 * diramalkan. Caranya: proses ini memetakan berkas 8 MB dengan MAP_SHARED,
 * lalu induknya (uji ini) memetakan berkas yang SAMA. Menurut definisi PSS,
 * halaman bersama seperti itu dibagi dua — jadi:
 *
 *      RSS anak  = ±8 MB + beberapa ratus KB (pustaka privat proses)
 *      PSS anak  = ±4 MB + beberapa ratus KB
 *
 * Itu membuat uji bisa membuktikan kolom Memori memakai PSS, bukan RSS,
 * tanpa bergantung pada pustaka bersama mana pun di mesin penguji.
 *
 * Anak mengumumkan "siap" lewat pipa supaya induk tidak perlu menebak waktu.
 */
static pid_t jalankan_anak_pss(int *fd_siap, void **peta_induk, size_t *ukuran)
{
    *fd_siap = -1;
    *peta_induk = NULL;
    *ukuran = 0;

    const size_t UKURAN = 8u * 1024u * 1024u;
    char jalur[] = "/tmp/kabatask-pss-XXXXXX";
    int fd = mkstemp(jalur);
    if (fd < 0)
        return -1;
    unlink(jalur);                      /* tetap hidup selama masih dipetakan */
    if (ftruncate(fd, (off_t)UKURAN) != 0) {
        close(fd);
        return -1;
    }

    /* Pemetaan milik induk: separuh halaman bersama menjadi milik induk. */
    void *milik_induk = mmap(NULL, UKURAN, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (milik_induk == MAP_FAILED) {
        close(fd);
        return -1;
    }
    memset(milik_induk, 0xA5, UKURAN);  /* pastikan halaman benar-benar hadir */

    int pipa[2];
    if (pipe(pipa) != 0) {
        munmap(milik_induk, UKURAN);
        close(fd);
        return -1;
    }

    pid_t anak = fork();
    if (anak < 0) {
        munmap(milik_induk, UKURAN);
        close(fd);
        close(pipa[0]);
        close(pipa[1]);
        return -1;
    }

    if (anak == 0) {
        close(pipa[0]);
        /* nama unik supaya tidak menyatu dengan grup proses lain di tabel */
        prctl(PR_SET_NAME, "ujipss", 0, 0, 0);
        void *p = mmap(NULL, UKURAN, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (p == MAP_FAILED)
            _exit(1);
        for (size_t k = 0; k < UKURAN; k += 4096)
            ((volatile char *)p)[k] = 0x11;   /* halaman benar-benar di RAM */
        if (write(pipa[1], "s", 1) != 1)
            _exit(1);
        close(pipa[1]);
        struct timespec lama = {60, 0};
        nanosleep(&lama, NULL);
        _exit(0);
    }

    close(pipa[1]);
    close(fd);
    *fd_siap = pipa[0];
    *peta_induk = milik_induk;
    *ukuran = UKURAN;
    return anak;
}



static void periksa(const char *nama, int syarat, const char *catatan)
{
    if (syarat) {
        printf("  [OK]    %s%s%s\n", nama, catatan && *catatan ? ": " : "", catatan ? catatan : "");
    } else {
        printf("  [GAGAL] %s%s%s\n", nama, catatan && *catatan ? ": " : "", catatan ? catatan : "");
        gagal++;
    }
}

/* Jalankan perintah Tcl, kembalikan hasilnya sebagai int. */
static int angka(Tcl_Interp *i, const char *perintah)
{
    if (Tcl_Eval(i, perintah) != TCL_OK)
        return -1;
    return atoi(Tcl_GetStringResult(i));
}

static const char *teks(Tcl_Interp *i, const char *perintah)
{
    static char simpan[4][256];
    static int giliran = 0;
    char *tujuan = simpan[giliran++ % 4];
    tujuan[0] = '\0';
    if (Tcl_Eval(i, perintah) == TCL_OK)
        snprintf(tujuan, 256, "%s", Tcl_GetStringResult(i));
    return tujuan;
}


/* Jalankan proses tidur dengan nama berkas yang UNIK ("uji-tdr-<pid uji>").
 *
 * Uji lama memakai `sh -c 'exec sleep 60'`. Nama "sleep" bisa tersaring oleh
 * sakelar "Tampilkan proses sistem" (nama berkas 15 karakter pertama dipakai
 * sebagai nama proses), dan di kontainer COW nama itu bisa tidak muncul sama
 * sekali — akibatnya baris proses tidak ditemukan dan uji penandaan gagal
 * (CI m37/m38: "baris proses bisa ditandai: pid=4091 baris=").
 *
 * Dengan menyalin /bin/sleep ke /tmp dengan nama unik, barisnya pasti ada,
 * pasti terlihat, dan tidak bergantung pada isi daftar nama sistem.
 * Hasil: pid proses (>0) atau -1. */
static int jalankan_tidur_unik(char *nama, size_t panjang)
{
    const char *sumber = access("/bin/sleep", X_OK) == 0 ? "/bin/sleep"
                       : access("/usr/bin/sleep", X_OK) == 0 ? "/usr/bin/sleep"
                       : NULL;
    if (!sumber)
        return -1;
    /* comm dipotong kernel jadi 15 karakter: "uji-tdr-" + 7 digit = 15 */
    snprintf(nama, panjang, "uji-tdr-%d", (int)(getpid() % 10000000));

    char tujuan[128];
    snprintf(tujuan, sizeof tujuan, "/tmp/%s", nama);

    /* salin dulu (tanpa shell, supaya tidak ada masalah kutip) */
    int masuk = open(sumber, O_RDONLY);
    if (masuk < 0)
        return -1;
    int keluar = open(tujuan, O_WRONLY | O_CREAT | O_TRUNC, 0755);
    if (keluar < 0) {
        close(masuk);
        return -1;
    }
    char buf[4096];
    ssize_t n;
    while ((n = read(masuk, buf, sizeof buf)) > 0) {
        ssize_t tulis = 0;
        while (tulis < n) {
            ssize_t w = write(keluar, buf + tulis, (size_t)(n - tulis));
            if (w <= 0) {
                close(masuk);
                close(keluar);
                return -1;
            }
            tulis += w;
        }
    }
    close(masuk);
    close(keluar);

    /* jalankan: nama proses = basename(tujuan) = nama unik */
    pid_t anak = fork();
    if (anak == 0) {
        execl(tujuan, tujuan, "60", (char *)NULL);
        _exit(127);
    }
    return anak > 0 ? (int)anak : -1;
}

/* Hapus berkas proses unik (dipanggil setelah uji selesai). */
static void bersihkan_tidur_unik(const char *nama)
{
    char jalur[160];
    snprintf(jalur, sizeof jalur, "/tmp/%s", nama);
    unlink(jalur);
}

/* Tunggu sampai proses dengan nama itu benar-benar terlihat di tabel UI.
 * Hasil: id baris (kosong kalau tidak ketemu dalam batas waktu). */
static int tunggu_baris_nama(Tcl_Interp *i, struct pk_ui *ui, const char *nama,
                             char *keluar, size_t panjang, int *jumlah_baris)
{
    char skrip[600];
    for (int putaran = 0; putaran < 40; putaran++) {
        pk_ui_detak(ui);
        Tcl_Eval(i, "update");
        snprintf(skrip, sizeof skrip,
                 "set ::b {}; "
                 "foreach r [.batang.isi.tumpuk.proses.bingkai.t children {}] {"
                 "  if {[string match {*%s*} [.batang.isi.tumpuk.proses.bingkai.t "
                 "item $r -text]]} {set ::b $r; break}"
                 "}; set ::b", nama);
        if (Tcl_Eval(i, skrip) == TCL_OK && Tcl_GetStringResult(i)[0]) {
            snprintf(keluar, panjang, "%s", Tcl_GetStringResult(i));
            *jumlah_baris = angka(i, "llength "
                                     "[.batang.isi.tumpuk.proses.bingkai.t "
                                     "children {}]");
            return 0;
        }
        struct timespec j = {0, 100000000L};
        nanosleep(&j, NULL);
    }
    *jumlah_baris = atoi(Tcl_GetStringResult(i));
    return -1;
}

int main(void)
{
    Tcl_Interp *i = Tcl_CreateInterp();
    if (!i) {
        fprintf(stderr, "Tcl_CreateInterp gagal\n");
        return 1;
    }
    /* Pustaka skrip Tcl/Tk: pakai folder yang VERSINYA COCOK dengan Tcl/Tk
     * yang dilink ke biner uji ini.
     *
     * Dulu di sini tertanam "/usr/share/tcltk/tcl8.6" tanpa pemeriksaan versi.
     * Di runner GitHub, pustaka Tcl-nya 8.6.16 (dari Ubuntu 24.04) sedangkan
     * /usr/share/tcltk/tcl8.6/init.tcl dari 22.04 meminta "exactly 8.6.12",
     * sehingga uji antarmuka gagal dengan:
     *   version conflict for package "Tcl": have 8.6.16, need exactly 8.6.12
     * Pesan itu membingungkan karena tidak menyebut sebab sebenarnya. */
    char versi_tcl[32] = "";
    const char *lib_tcl = getenv("KABATASK_TCL_LIB");
    if (!lib_tcl)
        lib_tcl = tk_cari_skrip('t', versi_tcl, sizeof versi_tcl);
    if (!lib_tcl) {
        int a = 0, b = 0, c = 0;
        Tcl_GetVersion(&a, &b, &c, NULL);
        fprintf(stderr,
                "UJI TIDAK BISA JALAN: pustaka skrip Tcl tidak cocok\n"
                "  Tcl yang dilink : %d.%d.%d\n"
                "  init.tcl sistem : versi %s\n"
                "Pasang paket yang sepadan (tcl%d.%d / tk%d.%d) atau set\n"
                "KABATASK_TCL_LIB dan KABATASK_TK_LIB ke folder yang benar.\n",
                a, b, c, versi_tcl[0] ? versi_tcl : "(tidak ditemukan)", a, b, a, b);
        return 1;
    }
    Tcl_SetVar(i, "tcl_library", lib_tcl, TCL_GLOBAL_ONLY);

    char versi_tk[32] = "";
    const char *lib_tk = getenv("KABATASK_TK_LIB");
    if (!lib_tk)
        lib_tk = tk_cari_skrip('k', versi_tk, sizeof versi_tk);
    if (!lib_tk) {
        int a = 0, b = 0, c = 0;
        Tcl_GetVersion(&a, &b, &c, NULL);
        fprintf(stderr,
                "UJI TIDAK BISA JALAN: pustaka skrip Tk tidak cocok\n"
                "  Tk yang dilink  : %d.%d.%d\n"
                "  tk.tcl sistem   : versi %s\n"
                "Paket yang sepadan: tk%d.%d\n",
                a, b, c, versi_tk[0] ? versi_tk : "(tidak ditemukan)", a, b);
        return 1;
    }
    Tcl_SetVar(i, "tk_library", lib_tk, TCL_GLOBAL_ONLY);

    if (Tcl_Init(i) != TCL_OK) {
        fprintf(stderr, "Tcl_Init: %s\n", Tcl_GetStringResult(i));
        return 1;
    }
    if (Tk_Init(i) != TCL_OK) {
        fprintf(stderr, "Tk_Init: %s (DISPLAY diset?)\n", Tcl_GetStringResult(i));
        return 1;
    }

    struct pk_ui *ui = NULL;
    pk_ui_init(&ui, i);
    pk_ui_detak(ui);

    printf("Uji antarmuka KabaTask-C\n");

    int semua = angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t children {}]");
    char catatan[128];
    snprintf(catatan, sizeof catatan, "%d baris", semua);
    /* Tabel tidak boleh kosong, DAN harus mewakili proses yang benar-benar ada.
     * Ambang lama "> 5" menganggap mesin selalu punya banyak proses; di dalam
     * kontainer CI (yang hanya menjalankan 4 proses) asersi itu gagal padahal
     * tabelnya benar. Yang diuji sekarang: jumlah baris sepadan dengan jumlah
     * proses nyata di /proc. */
    {
        int proses_nyata = 0;
        DIR *dproc = opendir("/proc");
        if (dproc) {
            struct dirent *e;
            while ((e = readdir(dproc)) != NULL) {
                const char *nm = e->d_name;
                if (nm[0] >= '1' && nm[0] <= '9') {
                    int semua_angka = 1;
                    for (int q = 0; nm[q]; q++)
                        if (nm[q] < '0' || nm[q] > '9')
                            semua_angka = 0;
                    if (semua_angka)
                        proses_nyata++;
                }
            }
            closedir(dproc);
        }
        snprintf(catatan, sizeof catatan,
                 "%d baris tabel, %d proses di /proc", semua, proses_nyata);
        periksa("tabel terisi setelah detak pertama",
                semua > 0 && semua >= proses_nyata / 4, catatan);
    }

    /* Data tiruan lama berisi p0..p199. Pastikan tidak ada lagi. */
    snprintf(catatan, sizeof catatan, "%s", teks(i, "lindex [.batang.isi.tumpuk.proses.bingkai.t children {}] 0"));
    periksa("baris pertama punya id grup", strncmp(catatan, "g", 1) == 0, catatan);

    const char *nama_pertama = teks(i, ".batang.isi.tumpuk.proses.bingkai.t item [lindex [.batang.isi.tumpuk.proses.bingkai.t children {}] 0] -text");
    periksa("nama proses bukan data tiruan",
            nama_pertama[0] && strncmp(nama_pertama, "p1", 2) != 0, nama_pertama);

    /* PID tampil di ujung teks baris tunggal: "systemd (1)". Baris grup tidak
     * punya PID ("node (2 proses)"), jadi kita cari baris yang benar-benar
     * menampilkan PID lebih dulu — bukan mengambil angka dari jumlah proses. */
    int pid = 0;
    char nama_baris[128] = "";
    {
        int jumlah = angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t children {}]");
        for (int k = 0; k < jumlah && pid == 0; k++) {
            char skrip[300];
            snprintf(skrip, sizeof skrip,
                     ".batang.isi.tumpuk.proses.bingkai.t item [lindex "
                     "[.batang.isi.tumpuk.proses.bingkai.t children {}] %d] -text", k);
            const char *isi = teks(i, skrip);
            const char *buka = strrchr(isi, '(');
            if (!buka)
                continue;
            const char *tutup = strchr(buka, ')');
            if (!tutup || tutup == buka + 1)
                continue;
            int semua_angka = 1;
            for (const char *c = buka + 1; c < tutup; c++)
                if (*c < '0' || *c > '9')
                    semua_angka = 0;
            if (!semua_angka)
                continue;
            pid = atoi(buka + 1);
            snprintf(nama_baris, sizeof nama_baris, "%.*s", (int)(buka - isi), isi);
            while (nama_baris[0] && nama_baris[strlen(nama_baris) - 1] == ' ')
                nama_baris[strlen(nama_baris) - 1] = '\0';
        }
    }
    snprintf(catatan, sizeof catatan, "pid=%d nama=%s", pid, nama_baris);
    periksa("kolom PID terisi", pid > 0, catatan);

    /* PID itu harus benar-benar ada di /proc, dan namanya cocok. */
    if (pid > 0) {
        char jalur[64], comm[64] = {0};
        snprintf(jalur, sizeof jalur, "/proc/%d/comm", pid);
        FILE *f = fopen(jalur, "r");
        if (f) {
            if (fgets(comm, sizeof comm, f)) {
                size_t n = strlen(comm);
                while (n > 0 && (comm[n - 1] == '\n' || comm[n - 1] == '\r'))
                    comm[--n] = '\0';
            }
            fclose(f);
        }
        /* Baris untuk proses INI sendiri sengaja dinamai "KabaTask-C" oleh
         * model (PK_KAT_SENDIRI), BUKAN diambil dari /proc/<pid>/comm. Jadi
         * membandingkan comm dengan teks baris itu salah: di mesin tempat
         * biner bernama uji_ui hasilnya selalu "uji_ui vs [KabaTask-C]".
         * Uji lokal lama lolos hanya karena berjalan di dalam kontainer
         * dengan empat proses sehingga baris pertama bukan proses sendiri
         * (bug tersembunyi sejak m39). Untuk baris itu yang diperiksa:
         * PID-nya memang getpid(), dan nama yang ditampilkan memang
         * "KabaTask-C". */
        int diri_sendiri = (pid == (int)getpid());
        snprintf(catatan, sizeof catatan, "/proc/%d/comm = %s vs [%s]%s", pid,
                 comm[0] ? comm : "(tidak ada)", nama_baris,
                 diri_sendiri ? " (proses ini sendiri, nama dari model)" : "");
        int cocok = comm[0] != '\0' &&
                    (diri_sendiri ? strncmp(nama_baris, "KabaTask-C", 10) == 0
                                  : strcmp(comm, nama_baris) == 0);
        periksa("PID itu ada di /proc dan namanya cocok", cocok, catatan);
    }

    const char *user = teks(i, ".batang.isi.tumpuk.proses.bingkai.t set [lindex [.batang.isi.tumpuk.proses.bingkai.t children {}] 0] user");
    periksa("kolom pengguna terisi", user[0] != '\0', user);

    const char *status = teks(i, ".batang.isi.tumpuk.proses.bingkai.t set [lindex [.batang.isi.tumpuk.proses.bingkai.t children {}] 0] status");
    periksa("status terbaca (bukan huruf mentah)",
            strcmp(status, "S") != 0 && strcmp(status, "R") != 0, status);

    /* Kotak cari — DIKETIK lewat entry, bukan dengan menyetel ::cari langsung.
     *
     * Uji lama memakai "set ::cari ssh" sehingga lolos walau entry-nya tidak
     * punya -textvariable sama sekali; akibatnya kotak cari di aplikasi asli
     * bisa diketik tanpa menyaring apa pun (m22: keluhan pengguna). Uji ini
     * meniru pengguna: mengetik ke entry, lalu menekan tombol lewat binding. */
    {
        const char *tv = teks(i, ".batang.isi.tumpuk.proses.cari.e cget -textvariable");
        snprintf(catatan, sizeof catatan, "-textvariable=[%s]", tv);
        periksa("kotak cari terhubung ke variabel ::cari",
                strcmp(tv, "::cari") == 0, catatan);

        /* Kata yang diketik diambil dari NAMA BARIS PERTAMA tabel, bukan
         * "ssh" yang ditanam. Dulu uji ini menuntut adanya proses bernama ssh
         * — di kontainer CI tidak ada proses ssh sama sekali, sehingga asersi
         * gagal padahal penyaringnya bekerja. Dengan nama nyata, uji ini
         * menguji penyaring untuk lingkungan apa pun. */
        char kata[96] = "";
        {
            /* -text, BUKAN "set ... #0": kolom #0 (pohon) tidak bisa di-set
             * lewat "set" (Tk: "Display column #0 cannot be set"). */
            snprintf(kata, sizeof kata, "%.80s",
                     teks(i, ".batang.isi.tumpuk.proses.bingkai.t item "
                             "[lindex [.batang.isi.tumpuk.proses.bingkai.t "
                             "children {}] 0] -text"));
            char *sp = strchr(kata, ' ');   /* buang " (N proses)" */
            if (sp) *sp = '\0';
            if (!kata[0]) snprintf(kata, sizeof kata, "zzzz");
        }
        char perintah[256];
        snprintf(perintah, sizeof perintah,
                 ".batang.isi.tumpuk.proses.cari.e delete 0 end;"
                 ".batang.isi.tumpuk.proses.cari.e insert end {%s}; update", kata);
        Tcl_Eval(i, perintah);
        const char *var = teks(i, "set ::cari");
        snprintf(catatan, sizeof catatan, "::cari=[%s]", var);
        periksa("mengetik di kotak cari mengisi ::cari", strcmp(var, kata) == 0, catatan);

        /* tidak perlu event tombol: variabel ::cari dipantau (trace) */
        Tcl_Eval(i, "update");
        int tersaring = angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t children {}]");
        snprintf(catatan, sizeof catatan, "kata=[%s]: %d baris dari %d",
                 kata, tersaring, semua);
        periksa("kata dari baris pertama menyaring tabel",
                tersaring > 0 && tersaring < semua, catatan);

        /* pencarian yang tidak menghasilkan apa pun harus terlihat jelas */
        Tcl_Eval(i, ".batang.isi.tumpuk.proses.cari.e delete 0 end");
        Tcl_Eval(i, ".batang.isi.tumpuk.proses.cari.e insert end zzzz-tidak-ada; update");
        int kosong = angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t children {}]");
        const char *kanan = teks(i, ".status.kanan cget -text");
        snprintf(catatan, sizeof catatan, "%d baris, status=[%s]", kosong, kanan);
        periksa("pencarian tanpa hasil memberi tahu di bilah status",
                kosong == 0 && strstr(kanan, "cocok") != NULL, catatan);

        /* dikosongkan memulihkan seluruh daftar */
        Tcl_Eval(i, ".batang.isi.tumpuk.proses.cari.e delete 0 end; update");
        int balik = angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t children {}]");
        snprintf(catatan, sizeof catatan, "%d baris (semula %d)", balik, semua);
        periksa("menghapus isi kotak cari memulihkan daftar", balik == semua, catatan);
    }


    /* Bahasa */
    Tcl_Eval(i, "kabatask_setbhs 1");
    const char *judul_en = teks(i, ".batang.isi.tumpuk.proses.bingkai.t heading user -text");
    Tcl_Eval(i, "kabatask_setbhs 0");
    const char *judul_id = teks(i, ".batang.isi.tumpuk.proses.bingkai.t heading user -text");
    snprintf(catatan, sizeof catatan, "%s / %s", judul_en, judul_id);
    periksa("judul kolom ikut bahasa",
            strcmp(judul_en, "User") == 0 && strcmp(judul_id, "Pengguna") == 0, catatan);

    /* Semua label yang terlihat harus ikut bahasa — bukan hanya judul kolom.
     *
     * Keluhan pengguna (m41): setelah menekan EN, tombol "Akhiri tugas" dan
     * satuan "kB/dtk" tetap berbahasa Indonesia. Sebabnya cmd_bahasa hanya
     * memperbarui sebagian widget; label yang ditulis harfiah di skrip Tcl
     * tidak pernah disentuh lagi. Uji ini memeriksa tiap label satu per satu,
     * jadi label baru yang lupa didaftarkan langsung ketahuan. */
    {
        static const char *uji_label[][2] = {
            /* widget Tcl, teks yang benar saat bahasa Inggris */
            {".batang.isi.tumpuk.proses.cari.akhir", "End task"},
            {".batang.isi.tumpuk.proses.kartu.disk.a", "MB/s"},
            {".batang.isi.tumpuk.proses.kartu.net.a",  "kB/s"},
            {".batang.isi.tumpuk.kinerja.badan.kiri.disk.a", "MB/s"},
            {".batang.isi.tumpuk.kinerja.badan.kiri.net.a",  "kB/s"},
        };
        /* Wajib: blok di atas baru saja mengembalikan bahasa ke Indonesia. */
        Tcl_Eval(i, "kabatask_setbhs 1");
        int n_uji = (int)(sizeof uji_label / sizeof uji_label[0]);
        for (int k = 0; k < n_uji; k++) {
            char perintah[256];
            snprintf(perintah, sizeof perintah, "%s cget -text", uji_label[k][0]);
            const char *nilai = teks(i, perintah);
            snprintf(catatan, sizeof catatan, "%s = \"%s\" (harus memuat \"%s\")",
                     uji_label[k][0], nilai, uji_label[k][1]);
            periksa("label ikut bahasa Inggris", strstr(nilai, uji_label[k][1]) != NULL, catatan);
        }
    }
    Tcl_Eval(i, "kabatask_setbhs 0");

    /* Jeda */
    int sebelum = angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t children {}]");
    Tcl_Eval(i, "kabatask_pause");
    pk_ui_detak(ui);
    int sesudah = angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t children {}]");
    periksa("jeda menahan gambar ulang", sebelum == sesudah, "");
    Tcl_Eval(i, "kabatask_pause");

    /* Gambar ulang tidak menumpuk baris */
    struct timespec ts = {1, 0};
    nanosleep(&ts, NULL);
    pk_ui_detak(ui);
    int ulang = angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t children {}]");
    snprintf(catatan, sizeof catatan, "%d baris", ulang);
    periksa("gambar ulang tidak menumpuk",
            ulang > 0 && ulang <= semua + 5, catatan);

    /* Halaman: hanya satu yang boleh tampil */
    Tcl_Eval(i, "kabatask_halaman 1");
    Tcl_Eval(i, "update");
    periksa("halaman Kinerja tampil, Proses tidak",
            angka(i, "winfo ismapped .batang.isi.tumpuk.kinerja") == 1 &&
                angka(i, "winfo ismapped .batang.isi.tumpuk.proses") == 0, "");
    Tcl_Eval(i, "kabatask_halaman 2");
    Tcl_Eval(i, "update");
    periksa("halaman Tentang tampil",
            angka(i, "winfo ismapped .batang.isi.tumpuk.tentang") == 1, "");
    int kredit_ok = strstr(teks(i, ".batang.isi.tumpuk.tentang.kredit cget -text"),
                           "Katon Bagaskoro") != NULL;
    int ai_ok = strstr(teks(i, ".batang.isi.tumpuk.tentang.ai cget -text"), "19") != NULL;
    int saweria_ok = strcmp(teks(i, ".batang.isi.tumpuk.tentang.tautan.saweria cget -text"),
                            "Saweria") == 0;
    int kofi_ok = strcmp(teks(i, ".batang.isi.tumpuk.tentang.tautan.kofi cget -text"),
                         "Ko-fi") == 0;
    snprintf(catatan, sizeof catatan, "kredit=%d ai19=%d saweria=%d kofi=%d",
             kredit_ok, ai_ok, saweria_ok, kofi_ok);
    periksa("Tentang memuat kredit + 19 AI + 2 tautan donasi",
            kredit_ok && ai_ok && saweria_ok && kofi_ok, catatan);
    Tcl_Eval(i, "kabatask_halaman 0");
    Tcl_Eval(i, "update");
    periksa("kembali ke Proses, tabel terisi lagi",
            angka(i, "winfo ismapped .batang.isi.tumpuk.proses") == 1 &&
                angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t children {}]") > 0, "");

    /* ---- m11: lima kartu Kinerja bisa diklik ---- */
    Tcl_Eval(i, "kabatask_halaman 1");
    Tcl_Eval(i, "update");
    {
        static const char *kartu[] = {"cpu", "mem", "disk", "net", "gpu"};
        /* uji ini berjalan dalam bahasa ID (bawaan aplikasi) */
        static const char *harap[] = {"CPU", "Memori", "Disk", "Jaringan", "GPU"};
        int semua_ok = 1;
        for (int k = 0; k < 5; k++) {
            char skrip[400];
            snprintf(skrip, sizeof skrip,
                     "event generate .batang.isi.tumpuk.kinerja.badan.kiri.%s "
                     "<Button-1> -x 20 -y 20; update; "
                     ".batang.isi.tumpuk.kinerja.badan.kanan.gjudul cget -text",
                     kartu[k]);
            if (Tcl_Eval(i, skrip) != TCL_OK ||
                strcmp(Tcl_GetStringResult(i), harap[k]) != 0) {
                semua_ok = 0;
                snprintf(catatan, sizeof catatan, "kartu %s -> %s", kartu[k],
                         Tcl_GetStringResult(i));
                break;
            }
        }
        periksa("lima kartu Kinerja bisa diklik (CPU/Memori/Disk/Jaringan/GPU)",
                semua_ok, semua_ok ? "cpu mem disk net gpu" : catatan);
    }


    /* ---- m22: tanda pilihan BERTAHAN saat tabel dibangun ulang ----
     * Keluhan pengguna: "mark biru langsung hilang", terutama pada baris yang
     * pemakaiannya besar (mis. firefox-bin > 1 GB) — di situ jumlah proses
     * dalam grup berubah-ubah sehingga teks barisnya berganti dari
     * "nama (PID)" menjadi "nama (N proses)". Pilihan sekarang disimpan
     * sebagai NAMA grup, jadi barisnya tetap ketemu. */
    {
        Tcl_Eval(i, "kabatask_halaman 0");
        pk_ui_detak(ui);
        Tcl_Eval(i, "update");

        /* pilih baris pertama lewat event yang sama seperti klik pengguna */
        int anak = angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t children {}]");
        char baris0[256] = "";
        snprintf(baris0, sizeof baris0,
                 "lindex [.batang.isi.tumpuk.proses.bingkai.t children {}] 0");
        if (anak > 0) {
            char skrip[400];
            snprintf(skrip, sizeof skrip,
                     "set ::b0 [%s]; "
                     ".batang.isi.tumpuk.proses.bingkai.t selection set $::b0; "
                     "kabatask_pilihan; set ::b0", baris0);
            if (Tcl_Eval(i, skrip) == TCL_OK) { /* id baris tersimpan di ::b0 */ }

            const char *id0 = teks(i, "set ::b0");
            char nama0[256] = "";
            snprintf(nama0, sizeof nama0, "%s", id0);
            /* detak berkali-kali: pilihan harus tetap menempel */
            int masih = 0;
            char pilihan_akhir[8][64];
            for (int k = 0; k < 6; k++) {
                pk_ui_detak(ui);
                Tcl_Eval(i, "update");
                int n = angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t selection]");
                if (n == 1) {
                    const char *sel = teks(i,
                        "lindex [.batang.isi.tumpuk.proses.bingkai.t selection] 0");
                    snprintf(pilihan_akhir[k], sizeof pilihan_akhir[k], "%s", sel);
                    masih++;
                } else {
                    pilihan_akhir[k][0] = '\0';
                }
            }
            snprintf(catatan, sizeof catatan,
                     "pilihan=%s, bertahan %d/6 detak", nama0, masih);
            periksa("tanda pilihan bertahan setelah 6 kali gambar ulang", masih == 6, catatan);

            /* tombol Akhiri tugas harus tetap aktif selama ada pilihan */
            const char *keadaan = teks(i,
                ".batang.isi.tumpuk.proses.cari.akhir cget -state");
            snprintf(catatan, sizeof catatan, "state=%s", keadaan);
            periksa("Akhiri tugas tetap aktif selama baris masih ditandai",
                    strcmp(keadaan, "normal") == 0, catatan);
        } else {
            periksa("tabel punya baris untuk diuji pilihannya", 0, "tabel kosong");
        }
    }

    /* ---- m22: baris gabungan (grup > 1 proses) juga bisa dipilih ---- */
    {
        /* cari baris yang teksnya memuat "proses"/"processes" */
        int n = angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t children {}]");
        int ketemu = -1;
        char id_gabung[64] = "";
        for (int k = 0; k < n && k < 60; k++) {
            char skrip[400];
            snprintf(skrip, sizeof skrip,
                     "set ::t [.batang.isi.tumpuk.proses.bingkai.t item "
                     "[lindex [.batang.isi.tumpuk.proses.bingkai.t children {}] %d] "
                     "-text]; set ::t", k);
            const char *t2 = teks(i, skrip);
            if (strstr(t2, "proses)") || strstr(t2, "processes)")) {
                ketemu = k;
                snprintf(skrip, sizeof skrip,
                         "lindex [.batang.isi.tumpuk.proses.bingkai.t children {}] %d", k);
                snprintf(id_gabung, sizeof id_gabung, "%s", teks(i, skrip));
                break;
            }
        }
        if (ketemu >= 0) {
            char skrip[400];
            snprintf(skrip, sizeof skrip,
                     ".batang.isi.tumpuk.proses.bingkai.t selection set {%s}; "
                     "kabatask_pilihan", id_gabung);
            Tcl_Eval(i, skrip);
            int bertahan = 1;
            for (int k = 0; k < 4; k++) {
                pk_ui_detak(ui);
                Tcl_Eval(i, "update");
                if (angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t selection]") != 1)
                    bertahan = 0;
            }
            snprintf(catatan, sizeof catatan, "baris=%s, bertahan=%d", id_gabung, bertahan);
            periksa("baris gabungan (N proses) bisa ditandai dan bertahan",
                    bertahan, catatan);
        } else {
            printf("  [lewat] tidak ada baris gabungan pada detak ini\n");
        }
    }

    /* ---- m11: kanvas tidak menumpuk (dulu "delete semua" gagal) ---- */
    {
        Tcl_Eval(i, "kabatask_kinerja 0");
        for (int k = 0; k < 4; k++) {
            pk_ui_detak(ui);
            Tcl_Eval(i, "update");
        }
        char skrip[300];
        snprintf(skrip, sizeof skrip,
                 "llength [.batang.isi.tumpuk.kinerja.badan.kanan.kotak.grafik "
                 "find all]");
        int item = Tcl_Eval(i, skrip) == TCL_OK ? atoi(Tcl_GetStringResult(i)) : -1;
        snprintf(catatan, sizeof catatan, "%d item setelah 4 detak", item);
        /* 3 garis bantu + isi + garis = 5; lebih dari 8 berarti menumpuk */
        periksa("kanvas grafik dikosongkan tiap detak (tidak menumpuk)",
                item >= 0 && item <= 8, catatan);
    }

    /* ---- m11: bahasa berganti utuh, termasuk Tentang dan sidebar ---- */
    {
        Tcl_Eval(i, "kabatask_setbhs 1");
        Tcl_Eval(i, "update");
        int sidebar = strcmp(teks(i, ".batang.sisi.dalam.kinerja.t cget -text"),
                             "Performance") == 0;
        int kredit = strcmp(teks(i, ".batang.isi.tumpuk.tentang.kredit cget -text"),
                            "Made by Katon Bagaskoro") == 0;
        int versi = strncmp(teks(i, ".batang.isi.tumpuk.tentang.versi cget -text"),
                            "version ", 8) == 0;
        int stat = strcmp(teks(i,
                     ".batang.isi.tumpuk.kinerja.badan.kanan.stat.pemakaian.l "
                     "cget -text"), "Utilization") == 0;
        snprintf(catatan, sizeof catatan, "sidebar=%d kredit=%d versi=%d stat=%d",
                 sidebar, kredit, versi, stat);
        periksa("EN mengubah sidebar, Tentang, dan baris statistik sekaligus",
                sidebar && kredit && versi && stat, catatan);
        Tcl_Eval(i, "kabatask_setbhs 0");
        Tcl_Eval(i, "update");
        int balik = strcmp(teks(i, ".batang.sisi.dalam.kinerja.t cget -text"),
                           "Kinerja") == 0;
        periksa("ID mengembalikan seluruh teks", balik, "");
    }

    /* ---- m12: butir sidebar aktif berwarna biru (gaya SisiAktif) ---- */
    {
        Tcl_Eval(i, "kabatask_halaman 1");
        Tcl_Eval(i, "update");
        const char *gaya = teks(i, ".batang.sisi.dalam.kinerja.t cget -style");
        snprintf(catatan, sizeof catatan, "gaya=%s", gaya);
        periksa("butir sidebar aktif memakai gaya biru",
                strcmp(gaya, "SisiAktif.TLabel") == 0, catatan);
    }

    /* ---- m12: judul panel ikut kartu yang diklik ---- */
    {
        Tcl_Eval(i, "kabatask_kinerja 1");
        Tcl_Eval(i, "update");
        const char *judul = teks(i, ".batang.isi.tumpuk.kinerja.j cget -text");
        snprintf(catatan, sizeof catatan, "judul=%s", judul);
        periksa("judul halaman ikut berubah saat kartu Memori diklik",
                strcmp(judul, "Memori") == 0, catatan);
        Tcl_Eval(i, "kabatask_kinerja 0");
    }

    /* ---- m12: halaman GPU tidak menyisakan grafik jenis lain ---- */
    {
        Tcl_Eval(i, "kabatask_kinerja 2");
        Tcl_Eval(i, "update");
        Tcl_Eval(i, "kabatask_kinerja 4");
        Tcl_Eval(i, "update");
        int item = angka(i,
            "llength [.batang.isi.tumpuk.kinerja.badan.kanan.kotak.grafik find all]");
        snprintf(catatan, sizeof catatan, "%d item di kanvas GPU", item);
        periksa("kanvas GPU bersih (tidak menampilkan grafik Disk)",
                item >= 0 && item <= 2, catatan);
        Tcl_Eval(i, "kabatask_kinerja 0");
    }

    /* ---- m13: label GPU tidak dobel, header ikut jenis ---- */
    {
        Tcl_Eval(i, "kabatask_halaman 1; kabatask_kinerja 4");
        Tcl_Eval(i, "update");
        const char *l4 = teks(i, ".batang.isi.tumpuk.kinerja.badan.kanan.stat."
                                 "thread.l cget -text");
        const char *l3 = teks(i, ".batang.isi.tumpuk.kinerja.badan.kanan.stat."
                                 "proses.l cget -text");
        snprintf(catatan, sizeof catatan, "label3=%s label4=%s", l3, l4);
        periksa("label GPU tidak dobel (Kartu/Pemakaian)", strcmp(l3, l4) != 0,
                catatan);
        Tcl_Eval(i, "kabatask_kinerja 0");
    }
    {
        Tcl_Eval(i, "kabatask_kinerja 1");
        Tcl_Eval(i, "update");
        const char *ket = teks(i, ".batang.isi.tumpuk.kinerja.badan.kanan.model "
                                  "cget -text");
        int bukan_cpu = strstr(ket, "memori") != NULL || strstr(ket, "Memori") != NULL;
        snprintf(catatan, sizeof catatan, "keterangan=%s", ket);
        periksa("keterangan kanan atas tidak lagi menampilkan nama CPU di Memori",
                bukan_cpu, catatan);
        Tcl_Eval(i, "kabatask_kinerja 0");
    }

    /* ---- m13: Akhiri tugas benar-benar mengakhiri proses ----
     * Proses uji memakai nama UNIK (salinan /bin/sleep di /tmp), bukan
     * "sleep": nama "sleep" bisa tersaring oleh sakelar "Tampilkan proses
     * sistem" atau tidak muncul sama sekali di kontainer, sehingga barisnya
     * tidak ditemukan dan uji gagal padahal aplikasinya benar. */
    {
        Tcl_Eval(i, "kabatask_halaman 0");
        Tcl_Eval(i, "update");
        char nama_uji[32] = "";
        int pid = jalankan_tidur_unik(nama_uji, sizeof nama_uji);
        periksa("proses uji bernama unik bisa dijalankan", pid > 0 && nama_uji[0],
                pid > 0 ? nama_uji : "sumber sleep tidak ditemukan");
        if (pid > 0) {
            char baris_uji[64] = "";
            int jumlah = 0;
            int ketemu = tunggu_baris_nama(i, ui, nama_uji, baris_uji,
                                           sizeof baris_uji, &jumlah);
            snprintf(catatan, sizeof catatan, "%s -> baris=[%s] (%d baris tabel)",
                     nama_uji, baris_uji, jumlah);
            periksa("baris proses uji muncul di tabel", ketemu == 0 && jumlah > 0,
                    catatan);

            if (ketemu == 0) {
                char skrip[400];
                snprintf(skrip, sizeof skrip,
                         ".batang.isi.tumpuk.proses.bingkai.t selection set {%s};"
                         " update; .batang.isi.tumpuk.proses.cari.akhir cget -state",
                         baris_uji);
                Tcl_Eval(i, skrip);
                snprintf(catatan, sizeof catatan, "state=%s", Tcl_GetStringResult(i));
                periksa("tombol Akhiri tugas aktif setelah baris dipilih",
                        strcmp(Tcl_GetStringResult(i), "normal") == 0, catatan);
            }

            int rc = pk_akhiri_proses(pid, 0);
            int masih = 1;
            for (int putaran = 0; putaran < 30 && masih; putaran++) {
                struct timespec j = {0, 100000000L};
                nanosleep(&j, NULL);
                masih = pk_masih_hidup(pid);
            }
            if (masih)
                pk_akhiri_proses(pid, 1);
            /* Proses uji adalah ANAK proses uji ini. Tanpa waitpid, anak yang
             * sudah mati tetap terlihat sebagai zombie di /proc sehingga
             * barisnya masih ada di tabel. Pungut di sini. */
            waitpid((pid_t)pid, NULL, 0);
            snprintf(catatan, sizeof catatan, "rc=%d hidup=%d (%s)", rc, masih,
                     nama_uji);
            periksa("Akhiri tugas menghentikan proses (SIGTERM)",
                    rc == 0 && !masih, catatan);

            snprintf(catatan, sizeof catatan, "pid1=%d diri=%d",
                     pk_akhiri_proses(1, 0), pk_akhiri_proses((int)getpid(), 0));
            periksa("Akhiri tugas menolak PID 1 dan dirinya sendiri",
                    pk_akhiri_proses(1, 0) == -1 &&
                        pk_akhiri_proses((int)getpid(), 0) == -1, catatan);

            bersihkan_tidur_unik(nama_uji);
        }
    }

    /* ---- m14: penandaan baris bertahan setelah tabel digambar ulang ----
     * Memakai proses bernama unik supaya barisnya pasti ada dan terlihat. */
    {
        Tcl_Eval(i, "kabatask_halaman 0");
        Tcl_Eval(i, "update");
        char nama_uji[32] = "";
        int pid = jalankan_tidur_unik(nama_uji, sizeof nama_uji);
        if (pid > 0) {
            char salinan[64] = "";
            int jumlah = 0;
            int ketemu = tunggu_baris_nama(i, ui, nama_uji, salinan,
                                           sizeof salinan, &jumlah);
            snprintf(catatan, sizeof catatan, "%s pid=%d baris=[%s] (%d baris)",
                     nama_uji, pid, salinan, jumlah);
            periksa("baris proses bisa ditandai", ketemu == 0, catatan);

            char skrip[400];
            snprintf(skrip, sizeof skrip,
                     ".batang.isi.tumpuk.proses.bingkai.t selection set {%s}; update",
                     salinan);
            Tcl_Eval(i, skrip);
            for (int k = 0; k < 3; k++) {
                pk_ui_detak(ui);
                Tcl_Eval(i, "update");
            }
            const char *sesudah =
                teks(i, ".batang.isi.tumpuk.proses.bingkai.t selection");
            snprintf(catatan, sizeof catatan, "sebelum=[%s] sesudah=[%s]", salinan,
                     sesudah);
            periksa("penandaan bertahan setelah 3 detak (tidak hilang)",
                    salinan[0] && strcmp(salinan, sesudah) == 0, catatan);
            periksa("tombol Akhiri tugas tetap aktif setelah 3 detak",
                    strcmp(teks(i, ".batang.isi.tumpuk.proses.cari.akhir cget -state"),
                           "normal") == 0, "");

            pk_akhiri_proses(pid, 0);
            for (int putaran = 0; putaran < 30 && pk_masih_hidup(pid); putaran++) {
                struct timespec j = {0, 100000000L};
                nanosleep(&j, NULL);
            }
            if (pk_masih_hidup(pid))
                pk_akhiri_proses(pid, 1);
            waitpid((pid_t)pid, NULL, 0);   /* pungut anak -> barisnya hilang */
            pk_ui_detak(ui);
            Tcl_Eval(i, "update");
            snprintf(catatan, sizeof catatan, "selection=[%s]",
                     teks(i, ".batang.isi.tumpuk.proses.bingkai.t selection"));
            periksa("tanda dilepas otomatis setelah prosesnya berakhir",
                    teks(i, ".batang.isi.tumpuk.proses.bingkai.t selection")[0] == '\0',
                    catatan);

            bersihkan_tidur_unik(nama_uji);
        }
    }

    /* ---- petunjuk di dalam kotak cari tidak boleh menutupi isinya ----
     *
     * Dulu petunjuk hanya disembunyikan oleh <FocusIn>. Kalau isi kotak
     * berubah tanpa fokus (Escape, set ::cari, jendela tanpa WM), label
     * petunjuk tetap menutupi entry sehingga teksnya tidak terlihat. */
    {
        printf("\nPetunjuk kotak cari:\n");
        Tcl_Eval(i, ".batang.isi.tumpuk.proses.cari.e delete 0 end");
        Tcl_Eval(i, "set ::cari {}");
        Tcl_Eval(i, "focus -force .batang.isi.tumpuk.proses.bingkai.t");
        Tcl_Eval(i, "kabatask_petunjuk");
        const char *kosong = teks(i, ".batang.isi.tumpuk.proses.cari.eh cget -text");
        snprintf(catatan, sizeof catatan, "petunjuk=[%s]", kosong);
        periksa("kotak kosong & tanpa fokus: petunjuk tampil",
                kosong[0] != '\0', catatan);

        /* Isi diubah TANPA memfokuskan entry — inilah kasus yang dulu rusak. */
        Tcl_Eval(i, "set ::cari python");
        Tcl_Eval(i, "kabatask_petunjuk");
        const char *isi_tanpa_fokus = teks(i, ".batang.isi.tumpuk.proses.cari.eh cget -text");
        const char *isi_entry = teks(i, ".batang.isi.tumpuk.proses.cari.e get");
        snprintf(catatan, sizeof catatan, "petunjuk=[%s] entry=[%s]",
                 isi_tanpa_fokus, isi_entry);
        periksa("isi kotak berubah tanpa fokus: petunjuk disembunyikan",
                isi_tanpa_fokus[0] == '\0', catatan);

        /* Callback trace variabel dipanggil Tcl dengan TIGA argumen. Versi
         * pertama kabatask_petunjuk dideklarasikan `{}` sehingga setiap
         * perubahan ::cari gagal ("wrong # args") dan dialog galat Tk muncul
         * di layar pengguna. Uji ini menirukan panggilan trace yang sebenarnya,
         * jadi kesalahan seperti itu tidak bisa lolos lagi. */
        {
            static const char *opsi[] = {"write", "write", "read"};
            int rc1 = Tcl_Eval(i, "set ::cari trace1");
            int rc2 = Tcl_Eval(i, "kabatask_petunjuk ::cari {} write");
            int rc3 = Tcl_Eval(i, "kabatask_petunjuk ::cari {} read");
            snprintf(catatan, sizeof catatan,
                     "set=%d trace(write)=%d trace(read)=%d (%s)%s%s",
                     rc1, rc2, rc3, Tcl_GetStringResult(i),
                     opsi[0] ? "" : "", opsi[0]);
            periksa("perubahan ::cari tidak menghasilkan galat Tcl", rc1 == TCL_OK, catatan);
            periksa("kabatask_petunjuk sah dipanggil sebagai callback trace (3 argumen)",
                    rc2 == TCL_OK && rc3 == TCL_OK, catatan);
        }

        /* Galat latar (bgerror) tidak boleh memunculkan dialog yang membekukan
         * aplikasi; pesannya harus muncul di bilah status. */
        {
            int rc = Tcl_Eval(i, "bgerror {uji: galat buatan\njejak tumpukan di sini}");
            const char *st = teks(i, ".status.kanan cget -text");
            snprintf(catatan, sizeof catatan, "rc=%d status=[%s]", rc, st);
            periksa("galat latar dilaporkan di bilah status, bukan dialog",
                    rc == TCL_OK && strstr(st, "Galat skrip") != NULL &&
                    strstr(st, "uji: galat buatan") != NULL &&
                    strstr(st, "jejak tumpukan") == NULL, catatan);
        }

        /* Dikosongkan lagi: petunjuk kembali. */
        Tcl_Eval(i, "set ::cari {}");
        Tcl_Eval(i, "kabatask_petunjuk");
        snprintf(catatan, sizeof catatan, "petunjuk=[%s]",
                 teks(i, ".batang.isi.tumpuk.proses.cari.eh cget -text"));
        periksa("kotak dikosongkan: petunjuk kembali tampil",
                teks(i, ".batang.isi.tumpuk.proses.cari.eh cget -text")[0] != '\0',
                catatan);

        Tcl_Eval(i, "kabatask_saring");
        Tcl_Eval(i, "update");
    }

    /* ---- kolom Memori memakai PSS, bukan RSS ----
     *
     * Ini yang membedakan KabaTask dari ps/top: halaman pustaka bersama dibagi
     * ke setiap proses yang memetakannya, jadi jumlah kolom memori tidak
     * menghitung libc/libX11 berkali-kali. Yang diuji di sini BUKAN rumusnya
     * (itu di test_proc), melainkan kenyataan bahwa angkanya benar-benar
     * berasal dari PSS yang dibaca dari /proc/<pid>/smaps_rollup. */
    {
        printf("\nKolom memori (PSS):\n");
        /* Proses anak milik pengguna yang sama: satu-satunya proses yang
         * /proc/<pid>/smaps_rollup-nya PASTI boleh dibaca. Tanpa ini uji
         * pembandingan angka selalu terlewati di mesin yang proses lainnya
         * milik root (sandbox, kontainer). */
        int pipa_siap = -1;
        void *peta_induk = NULL;
        size_t ukuran_peta = 0;
        pid_t anak_pss = jalankan_anak_pss(&pipa_siap, &peta_induk, &ukuran_peta);
        if (pipa_siap >= 0) {
            char tanda = 0;
            if (read(pipa_siap, &tanda, 1) != 1)
                printf("  (anak PSS tidak mengirim tanda siap)\n");
            close(pipa_siap);
        }
        printf("  anak PSS: pid=%d %s\n", (int)anak_pss,
               anak_pss > 0 ? "hidup" : "GAGAL DIJALANKAN");
        struct timespec tunda = {0, 300 * 1000 * 1000L};
        nanosleep(&tunda, NULL);

        pk_ui_detak(ui);
        Tcl_Eval(i, "update");

        /* 1. Kepala kolom menyebut dasarnya, supaya tidak disangka RSS. */
        const char *judul = teks(i, ".batang.isi.tumpuk.proses.bingkai.t "
                                    "heading mem -text");
        snprintf(catatan, sizeof catatan, "heading=%s", judul);
        periksa("kepala kolom menyebut PSS", strstr(judul, "PSS") != NULL, catatan);

        /* 2. Klik kepala kolom memicu penghitungan PSS penuh (tanpa dialog).
         *    Anak PSS harus sudah tercatat di tabel & PSS-nya terbaca. */
        int err = Tcl_Eval(i, "kabatask_info_mem");
        snprintf(catatan, sizeof catatan, "rc=%d %s", err, Tcl_GetStringResult(i));
        periksa("kepala kolom bisa diklik (kabatask_info_mem jalan)",
                err == TCL_OK, catatan);
        const char *status_mem = teks(i, ".status.kanan cget -text");
        snprintf(catatan, sizeof catatan, "status=[%s]", status_mem);
        periksa("bilah status menjelaskan dasar angka memori",
                strstr(status_mem, "PSS") != NULL, catatan);

        /* 3. Angka yang tampil di kolom harus PSS, bukan RSS.
         *
         * Jangan memilih baris pertama yang teksnya memuat "(<angka>)" — teks
         * seperti "Socket Process (3 proses)" bukan PID. Yang dipakai: baris
         * yang PID-nya benar-benar ada di /proc DAN namanya cocok dengan
         * /proc/<pid>/comm, sama seperti pemeriksaan PID di atas. */
        int pid2 = 0;
        {
            int jumlah = angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t children {}]");
            /* Semua baris disisir: baris anak uji ada di urutan bawah (CPU 0),
             * jadi berhenti pada baris pertama yang cocok akan melewatkannya. */
            for (int k = 0; k < jumlah; k++) {
                char skrip[300];
                snprintf(skrip, sizeof skrip,
                         ".batang.isi.tumpuk.proses.bingkai.t item [lindex "
                         "[.batang.isi.tumpuk.proses.bingkai.t children {}] %d] -text", k);
                Tcl_Eval(i, skrip);
                const char *isi = Tcl_GetStringResult(i);
                const char *buka = strrchr(isi, '(');
                if (!buka)
                    continue;
                int calon = atoi(buka + 1);
                if (calon <= 1)
                    continue;
                char jalur[64], comm[64] = {0};
                snprintf(jalur, sizeof jalur, "/proc/%d/comm", calon);
                FILE *fc = fopen(jalur, "r");
                if (!fc)
                    continue;
                if (fgets(comm, sizeof comm, fc)) {
                    size_t np = strlen(comm);
                    while (np > 0 && (comm[np-1] == '\n' || comm[np-1] == '\r'))
                        comm[--np] = '\0';
                }
                fclose(fc);
                /* nama baris = teks sebelum " (" — spasi sebelum kurung dibuang */
                size_t panjang_nama = (size_t)(buka - isi);
                while (panjang_nama > 0 && isi[panjang_nama - 1] == ' ')
                    panjang_nama--;
                if (panjang_nama != strlen(comm) || strncmp(isi, comm, panjang_nama) != 0)
                    continue;
                /* utamakan proses anak uji ini */
                if (calon == (int)anak_pss) {
                    pid2 = calon;
                    break;
                }
                if (pid2 == 0)
                    pid2 = calon;
            }
        }
        if (pid2 > 0) {
            /* Tabel dibandingkan dengan PSS yang dibaca LANGSUNG dari /proc.
             * Proses uji ini sendiri masih bertumbuh (memuat .desktop untuk
             * ikon, dsb.), jadi satu angka saja bisa meleset karena
             * pertumbuhan itu — bukan karena tabelnya salah. Karena itu PSS
             * dibaca SEBELUM dan SESUDAH tabel, lalu yang terdekat yang
             * dipakai; selisih murni pertumbuhan bisa dikenali. */
            unsigned long long pss_awal = pk_read_pss(pid2);
            pk_ui_detak(ui);
            Tcl_Eval(i, "update");
            unsigned long long pss_akhir = pk_read_pss(pid2);
            double tabel_mb = -1;
            const char *mem_teks = "";
            int jumlah = angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t children {}]");
            for (int k = 0; k < jumlah; k++) {
                char s3[400];
                snprintf(s3, sizeof s3,
                         ".batang.isi.tumpuk.proses.bingkai.t item [lindex "
                         "[.batang.isi.tumpuk.proses.bingkai.t children {}] %d] -text", k);
                Tcl_Eval(i, s3);
                const char *isi = Tcl_GetStringResult(i);
                const char *buka = strrchr(isi, '(');
                if (!buka || atoi(buka + 1) != pid2)
                    continue;
                snprintf(s3, sizeof s3,
                         "lindex [.batang.isi.tumpuk.proses.bingkai.t item [lindex "
                         "[.batang.isi.tumpuk.proses.bingkai.t children {}] %d] -values] 4", k);
                Tcl_Eval(i, s3);
                mem_teks = Tcl_GetStringResult(i);
                tabel_mb = atof(mem_teks);
                break;
            }
            double mb_awal = (double)pss_awal / 1048576.0;
            double mb_akhir = (double)pss_akhir / 1048576.0;
            double selisih_awal = tabel_mb - mb_awal;
            double selisih_akhir = tabel_mb - mb_akhir;
            if (selisih_awal < 0) selisih_awal = -selisih_awal;
            if (selisih_akhir < 0) selisih_akhir = -selisih_akhir;
            double selisih_pss = selisih_awal < selisih_akhir ? selisih_awal : selisih_akhir;

            unsigned long long rss = 0;
            struct pk_proc pp;
            if (pk_read_proc(pid2, &pp) == 0)
                rss = pp.rss;
            double selisih_rss = tabel_mb - (double)rss / 1048576.0;
            if (selisih_rss < 0) selisih_rss = -selisih_rss;

            snprintf(catatan, sizeof catatan,
                     "pid %d: tabel=%.1fM PSS(sebelum/sesudah)=%.1f/%.1fM RSS=%.1fM",
                     pid2, tabel_mb, mb_awal, mb_akhir, (double)rss / 1048576.0);

            /* Toleransi 1.5 MB: proses ini masih memuat ikon/.desktop saat uji
             * berjalan, jadi angkanya memang bergerak. Yang diuji adalah
             * "tabel memakai PSS", bukan "angka beku". */
            periksa("angka kolom Memori = PSS dari /proc/<pid>/smaps_rollup",
                    tabel_mb >= 0 && selisih_pss < 1.5, catatan);
            if (rss > pss_akhir && (double)(rss - pss_akhir) / 1048576.0 > 1.0)
                periksa("angka itu bukan RSS (RSS jelas lebih besar)",
                        selisih_pss < selisih_rss, catatan);

            if (pid2 == (int)anak_pss && rss > 0) {
                double rasio = (double)pss_akhir / (double)rss;
                snprintf(catatan, sizeof catatan,
                         "anak uji: PSS/RSS = %.2f (RSS %.1f MB, PSS %.1f MB)",
                         rasio, (double)rss / 1048576.0, (double)pss_akhir / 1048576.0);
                periksa("halaman bersama 8 MB dibagi dua (PSS/RSS 0.35..0.8)",
                        rasio > 0.35 && rasio < 0.80, catatan);
            }
        }

        /* 4. Angka tidak boleh BERKEDIP antar detak.
         *
         * pk_scan membaca PSS bergiliran, jadi ada proses yang pada suatu detak
         * tidak dibaca dan pss-nya 0. Tanpa simpanan antar-detak, kolom memori
         * proses itu melompat antara PSS dan RSS (7 MB → 15 MB → 7 MB). */
        if (pid2 > 0) {
            unsigned long long pss_acuan = pk_read_pss(pid2);
            double terbesar = 0, terkecil = 1e18;
            for (int d = 0; d < 4; d++) {
                pk_ui_detak(ui);
                Tcl_Eval(i, "update");
                int jumlah = angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t children {}]");
                for (int k = 0; k < jumlah; k++) {
                    char s3[300];
                    snprintf(s3, sizeof s3,
                             ".batang.isi.tumpuk.proses.bingkai.t item [lindex "
                             "[.batang.isi.tumpuk.proses.bingkai.t children {}] %d] -text", k);
                    Tcl_Eval(i, s3);
                    const char *isi = Tcl_GetStringResult(i);
                    const char *buka = strrchr(isi, '(');
                    if (!buka || atoi(buka + 1) != pid2)
                        continue;
                    snprintf(s3, sizeof s3,
                             "lindex [.batang.isi.tumpuk.proses.bingkai.t item [lindex "
                             "[.batang.isi.tumpuk.proses.bingkai.t children {}] %d] "
                             "-values] 4", k);
                    Tcl_Eval(i, s3);
                    double mb = atof(Tcl_GetStringResult(i));
                    if (mb > terbesar)
                        terbesar = mb;
                    if (mb < terkecil)
                        terkecil = mb;
                    break;
                }
            }
            snprintf(catatan, sizeof catatan,
                     "4 detak: terkecil %.1fM terbesar %.1fM (PSS acuan %.1fM)",
                     terkecil, terbesar, pss_acuan / 1048576.0);
            periksa("angka memori tidak berkedip PSS/RSS antar detak",
                    terbesar - terkecil < 0.6, catatan);
        }

        if (peta_induk && ukuran_peta)
            munmap(peta_induk, ukuran_peta);
        if (anak_pss > 0) {
            kill(anak_pss, SIGTERM);
            waitpid(anak_pss, NULL, 0);
        }
    }

    /* --- ikon aplikasi per baris ---------------------------------------
     *
     * Permintaan pengguna: tiap proses punya ikon aplikasinya. Yang diuji:
     *  1. pemetaan nama proses -> berkas ikon benar-benar bekerja
     *  2. tabel memasang gambar pada kolom nama (bukan hanya teks)
     *  3. proses yang tidak punya .desktop TIDAK diberi ikon tebakan
     *     (memakai ikon KabaTask-C sebagai cadangan, jadi barisnya tetap
     *     rapi dan tidak menyesatkan)
     */
    {
        ikon_lupakan();
        int jumlah = ikon_jumlah_peta();
        snprintf(catatan, sizeof catatan,
                 "%d pasangan proses->ikon dari /usr/share/applications", jumlah);
        /* Kontainer CI bisa tidak punya satu pun berkas .desktop (image
         * ubuntu:22.04 polos). Nol pasangan di sana bukan kerusakan: yang
         * penting peta bisa dibangun tanpa crash, dan kalau ada .desktop,
         * pemetaannya benar-benar menghasilkan pasangan. */
        {
            int ada_desktop = 0;
            DIR *dap = opendir("/usr/share/applications");
            if (dap) {
                struct dirent *e;
                while ((e = readdir(dap)) != NULL) {
                    size_t ln = strlen(e->d_name);
                    if (ln > 8 && strcmp(e->d_name + ln - 8, ".desktop") == 0)
                        ada_desktop = 1;
                }
                closedir(dap);
            }
            if (ada_desktop)
                periksa("pemetaan ikon aplikasi terbaca", jumlah > 0, catatan);
            else
                periksa("tanpa .desktop, peta ikon kosong tapi tidak rusak",
                        jumlah == 0, catatan);
        }

        /* Ikon milik aplikasi ini sendiri harus ketemu — TETAPI hanya kalau
         * paketnya memang terpasang di mesin ini. Di CI, uji antarmuka jalan
         * SEBELUM paket dipasang, sehingga /usr/share/applications/
         * kabatask-c.desktop belum ada; dulu asersi ini menuntut tanpa syarat
         * dan akan membuat CI merah. Yang diuji: kalau .desktop-nya ada, ikon
         * harus ketemu; kalau tidak ada, tidak boleh ada tebakan. */
        const char *jalur = ikon_cari("kabatask-c");
        if (access("/usr/share/applications/kabatask-c.desktop", R_OK) == 0) {
            periksa("ikon KabaTask-C ditemukan lewat .desktop",
                    jalur != NULL && access(jalur, R_OK) == 0,
                    jalur ? jalur : "tidak ditemukan");
        } else {
            snprintf(catatan, sizeof catatan,
                     "paket belum terpasang (%s) — ikon aplikasi dilewati",
                     jalur ? jalur : "tidak ditemukan");
            periksa("ikon KabaTask-C tidak ditebak saat .desktop belum ada",
                    jalur == NULL, catatan);
        }

        /* nama yang jelas tidak punya .desktop tidak boleh ditebak */
        periksa("nama tanpa .desktop tidak diberi ikon aplikasi tebakan",
                ikon_cari("proses-karangan-yang-tidak-ada-12345") == NULL,
                "ikon_cari() mengembalikan NULL");
        /* proses tanpa .desktop tetap mendapat ikon NETRAL (bukan tebakan
         * aplikasi), supaya tiap baris punya penanda yang sama besarnya */
        snprintf(catatan, sizeof catatan, "ikon umum: %s",
                 ikon_umum() ? ikon_umum() : "(tidak ada — baris tanpa gambar)");
        periksa("ada ikon netral untuk proses tanpa .desktop",
                ikon_umum() != NULL && access(ikon_umum(), R_OK) == 0, catatan);

        /* tabel: baris pertama harus punya -image yang berisi photo image */
        pk_ui_detak(ui);
        Tcl_Eval(i, "update");
        int ada_gambar = 0, ada_baris = 0;
        int jumlah_baris = angka(i, "llength [.batang.isi.tumpuk.proses.bingkai.t children {}]");
        for (int k = 0; k < jumlah_baris && k < 5; k++) {
            char s4[400];
            snprintf(s4, sizeof s4,
                     ".batang.isi.tumpuk.proses.bingkai.t item [lindex "
                     "[.batang.isi.tumpuk.proses.bingkai.t children {}] %d] -image", k);
            Tcl_Eval(i, s4);
            const char *g = Tcl_GetStringResult(i);
            ada_baris++;
            if (g[0])
                ada_gambar++;
        }
        snprintf(catatan, sizeof catatan, "%d dari %d baris pertama punya gambar",
                 ada_gambar, ada_baris);
        /* Kalau ikon netral tidak tersedia (mis. dijalankan tanpa folder ikon),
         * yang wajib hanyalah baris aplikasi yang punya .desktop. */
        /* Yang diuji: baris yang MEMANG ada. Setiap baris harus punya gambar —
         * ikon aplikasinya kalau .desktop-nya ada, kalau tidak ikon netral.
         * Tabel yang kosong (jarang, mis. semuanya tersaring) dilewati. */
        periksa("kolom nama memasang gambar ikon",
                ada_baris == 0 || ada_gambar == ada_baris, catatan);

        /* --- cache ikon: TIDAK BOLEH ada photo image baru tiap detak --------
         * Kebocoran m35: "set peta $::kabatask_ikon_peta" MENYALIN dict di
         * Tcl, jadi cache tidak pernah terisi dan tiap detak membuat satu
         * photo image per baris (82 gambar/detak, RSS +400 KB/detik). Uji ini
         * menangkapnya dengan dua cara: jumlah gambar harus berhenti
         * bertambah, dan isi peta harus bertambah. */
        {
            int gambar_awal = angka(i, "llength [image names]");
            int peta_awal = angka(i, "dict size $::kabatask_ikon_peta");
            for (int k = 0; k < 3; k++) {
                pk_ui_detak(ui);
                Tcl_Eval(i, "update");
            }
            int gambar_akhir = angka(i, "llength [image names]");
            int peta_akhir = angka(i, "dict size $::kabatask_ikon_peta");
            snprintf(catatan, sizeof catatan,
                     "3 detak: gambar %d -> %d, isi cache ikon %d -> %d",
                     gambar_awal, gambar_akhir, peta_awal, peta_akhir);
            periksa("detak tidak membuat photo image baru (cache ikon bekerja)",
                    gambar_akhir <= gambar_awal, catatan);
            periksa("cache ikon tersimpan di variabel global",
                    peta_akhir > 0, catatan);
        }
    }

    pk_ui_bebas(ui);
    Tcl_DeleteInterp(i);

    if (gagal) {
        printf("\n%d uji GAGAL\n", gagal);
        return 1;
    }
    printf("\nSemua uji antarmuka lolos.\n");
    return 0;
}
