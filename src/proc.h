/* proc.h — pembaca /proc untuk KabaTask-C.
 *
 * Semua yang diperlukan untuk menghitung CPU %, memori (RSS dan PSS), daftar
 * proses, dan statistik sistem. Tidak ada dependensi selain libc + Linux.
 */
#ifndef KABATASK_PROC_H
#define KABATASK_PROC_H

#include <sys/types.h>

#define PK_MAX_PROSES 1024
#define PK_NAME_MAX 64
#define PK_CMDLINE_MAX 256

/* satu proses */
struct pk_proc {
    pid_t pid;
    pid_t ppid;
    char name[PK_NAME_MAX];       /* nama dari /proc/<pid>/stat (comm) */
    char user[32];                /* nama pengguna pemilik proses */
    char state;                   /* R, S, D, Z, T, ... */
    int nice;
    int threads;

    unsigned long long utime;     /* tick CPU mode user */
    unsigned long long stime;     /* tick CPU mode kernel */
    unsigned long long start;     /* waktu mulai (tick sejak boot) */

    unsigned long long vsz;       /* ukuran memori virtual (bita) */
    /* RSS vs PSS — ini yang paling sering disalahpahami:
     *
     *   RSS = seluruh halaman proses yang sedang berada di RAM. Halaman
     *         pustaka bersama (libc, libX11, GTK, font) ikut dihitung penuh
     *         di SETIAP proses yang memakainya. Empat proses yang memakai
     *         libc 2 MB melaporkan 4 x 2 MB walau RAM-nya hanya 2 MB.
     *   PSS = RSS, tetapi setiap halaman bersama dibagi rata kepada semua
     *         proses yang memetakannya (halaman privat tetap dihitung penuh).
     *         Kalau 4 proses memakai satu halaman 4 KB, masing-masing
     *         menyumbang 1 KB. Jumlah PSS seluruh proses = RAM yang benar-
     *         benar terpakai, tanpa dobel.
     *
     * PSS dibaca dari /proc/<pid>/smaps_rollup (kernel 4.14+). Di proses besar
     * berkas ini bisa puluhan ribu baris, jadi membacanya tiap detak untuk
     * semua proses membuat aplikasi berat. Karena itu `pss` diisi bergiliran
     * (dibatasi PK_PSS_PER_DETAK), sementara `rss` selalu segar. */
    unsigned long long rss;       /* RSS (bita) — murah, dari stat (field 24) */
    unsigned long long pss;       /* PSS (bita) — dari smaps_rollup; 0 = belum dibaca */
    /* Inode folder /proc/<pid> saat proses dibaca. Dipakai untuk memastikan
     * pembacaan RSS dan PSS mengenai proses yang SAMA: PID bisa didaur ulang
     * di antara dua pembacaan, inode tidak. */
    unsigned long long stat_ino;

    double cpu;                   /* % CPU, skala 100% = seluruh mesin */
    double mem_pct;               /* % dari total RAM (pakai pss, jatuh ke rss) */
};

/* --- keterangan prosesor (dibaca sekali, isinya tetap) --- */
/* Data GPU (khusus GPU Intel lewat /sys/class/drm — tanpa dependensi).
 * vendor "none" berarti tidak ditemukan. */
struct pk_gpuinfo {
    char vendor[24];                  /* "Intel", "AMD", "NVIDIA", ... */
    char driver[40];                  /* driver yang terpasang */
    char nama[80];                    /* nama GPU / kartu */
    int ada;                          /* 1 = kartu ditemukan */
    int pemakaian_pct;                /* -1 = tidak tersedia */
    int mem_total_mb;                 /* memori total (dari i915, 0 = tak tahu) */
    int mem_terpakai_mb;              /* memori terpakai (0 = tak tahu) */
    int suhu_c;                       /* -1 = tidak terbaca */
    int suhu_pinjam;                  /* 1 = angka suhu dipinjam dari paket CPU
                                       * (iGPU Intel tidak punya hwmon sendiri) */
    /* Kipas. Kartu diskret (amdgpu) membuka fan1_input sendiri. iGPU tidak:
     * satu kipas perangkat mendinginkan CPU dan GPU sekaligus, jadi angka itu
     * DIPINJAM dan ditandai kipas_perangkat = 1 — tidak pernah disebut
     * "kipas GPU". */
    int kipas_perangkat;
    char sensor_kipas_gpu[40];
    int kipas_pct_gpu;
    char sensor_suhu[40];             /* "coretemp", "amdgpu", ... — asal angka */
    int kipas_rpm;                    /* -1 = tidak terbaca */
    int maks_mhz, kini_mhz;           /* -1 = tidak terbaca */
    char sumber_pemakaian[40];        /* asal angka: "gt_busy (sysfs)",
                                       * "perf (i915 PMU)", "perkiraan frekuensi" */
    long rc6_ms;                      /* RC6 residency (ms) — waktu GPU tidur;
                                       * -1 = tidak tersedia */
    int pmu_ada;                      /* 1 = /sys/bus/event_source/devices/i915 ada */
    char catatan[120];                /* penjelasan kalau ada yang tidak terbaca */
};

void pk_read_gpuinfo(struct pk_gpuinfo *out);

/* Kalau driver tidak membuka angka pemakaian GPU, isi pemakaian_pct dengan
 * perkiraan dari frekuensi (kini/maks)dan tulis asal-usulnya di catatan.
 * Tidak melakukan apa-apa kalau pemakaian sudah terbaca atau frekuensi kosong. */
void pk_gpu_perkiraan(struct pk_gpuinfo *out);

/* iGPU Intel tidak punya hwmon sendiri. Kalau suhu kartu tidak terbaca,
 * pinjam suhu PAKET CPU (coretemp/k10temp) dan tandai suhu_pinjam = 1 supaya
 * antarmuka menyebut asalnya. Tidak pernah dipanggil untuk AMD/NVIDIA. */
void pk_gpu_suhu_pinjam(struct pk_gpuinfo *out);

/* Kalau kartu tidak punya fan*_input sendiri (semua iGPU), pinjam kipas
 * PERANGKAT dari driver EC dan tandai kipas_perangkat = 1. */
void pk_gpu_kipas_pinjam(struct pk_gpuinfo *out);

/* --- suhu CPU ---------------------------------------------------------- */
/* Dibaca dari /sys/class/hwmon (coretemp, k10temp, zenpower, cpu_thermal;
 * acpitz hanya sebagai cadangan). Tanpa dependensi dan tanpa root.
 * `sensor` WAJIB ditampilkan bersama angkanya: acpitz adalah sensor
 * motherboard di banyak laptop, bukan sensor inti CPU. */
struct pk_suhu_cpu {
    int cpu_c;          /* -1 = tidak terbaca / tidak ada sensor */
    int kipas_rpm;      /* -1 = tidak ada fan*_input di hwmon mana pun */
    char sensor[40];    /* "coretemp", "k10temp", "acpitz", ... */
    char sensor_kipas[40]; /* "thinkpad", "dell_smm", ... — asal angka kipas */
    int kipas_pct;         /* -1 = pwm*_input tidak ada; 0..100 dari pwm (read-only) */
};

int pk_baca_suhu_cpu(struct pk_suhu_cpu *out);

/* Pemakaian GPU lewat perf_event_open pada PMU i915 — jalur yang dipakai
 * intel-gpu-top. Berhasil kalau /proc/sys/kernel/perf_event_paranoid <= 0.
 * 0 = angka terisi, -1 = tidak diizinkan / tidak tersedia. */
int pk_gpu_pmu_pct(struct pk_gpuinfo *out);

/* Sebab terakhir kegagalan perf_event_open: 0 = tidak ada, EACCES/EPERM =
 * izin (perf_event_paranoid / tanpa CAP_PERFMON), ENOENT = event tidak dikenal. */
int pk_gpu_pmu_galat(void);

struct pk_cpuinfo {
    char model[80];                   /* "Intel(R) Core(TM) i7-7600U CPU @ 2.80GHz" */
    int inti;                         /* inti fisik */
    int logis;                        /* thread / logical processors */
    int soket;                        /* jumlah soket (physical id unik) */
    int max_mhz;                      /* frekuensi maksimum (0 kalau tak diketahui) */
    int l1_kb, l2_kb, l3_kb;          /* ukuran cache, 0 kalau tak diketahui */
};

/* Baca /proc/cpuinfo + /sys/devices/system/cpu. Cukup dipanggil sekali. */
void pk_read_cpuinfo(struct pk_cpuinfo *out);

/* Frekuensi rata-rata saat ini (MHz). */
int pk_cpu_mhz_sekarang(void);

/* --- nilai sistem --- */
struct pk_system {
    unsigned long long cpu_total;     /* jumlah semua tick */
    unsigned long long cpu_idle;      /* idle + iowait */
    long mem_total_kb;
    long mem_avail_kb;
    long swap_total_kb;
    long swap_free_kb;
    int ncpu;
};

/* --- lalu lintas disk & jaringan (untuk kartu ringkasan) --- */
struct pk_iosys {
    unsigned long long disk_sector_baca;    /* sektor 512 B dibaca */
    unsigned long long disk_sector_tulis;   /* sektor 512 B ditulis */
    unsigned long long net_rx;              /* bita diterima */
    unsigned long long net_tx;              /* bita dikirim */
    /* Waktu aktif disk: jumlah milidetik alat menghabiskan waktu untuk I/O.
     * Dibaca dari kolom ke-10 /proc/diskstats (field 9). Dipakai halaman Disk
     * supaya "Waktu aktif" tidak lagi tampil sebagai tanda pisah. */
    unsigned long long disk_ms_aktif;
};

/* Baca /proc/diskstats dan /proc/net/dev. 0 kalau berhasil. */
int pk_read_iosys(struct pk_iosys *out);

/* --- daftar perangkat untuk halaman Disk & Jaringan --- */
#define PK_MAKS_PERANGKAT 12
struct pk_perangkat {
    char nama[40];                    /* sda, nvme0n1, wlan0, enp0s31f6 */
    char keterangan[64];              /* model disk / jenis antarmuka */
    unsigned long long nilai;         /* bita (disk) atau bita (jaringan) */
    int aktif;                        /* 1 = sedang ada lalu lintas */
};

/* Disk: model dari /sys/block/<nama>/device/model, lalu lintas dari
 * /proc/diskstats (baca+tulis sejak boot). 0 kalau berhasil. */
int pk_daftar_disk(struct pk_perangkat *out, int maks);

/* Jaringan: antarmuka nyata (tanpa lo), keterangan dari operstate/tipe.
 * 0 kalau berhasil. */
int pk_daftar_jaringan(struct pk_perangkat *out, int maks);

/* Waktu mulai sistem (detik sejak boot), untuk uptime */
double pk_uptime_sec(void);

/* --- pembacaan --- */

/* Baca satu proses. Kembalikan 0 kalau berhasil, -1 kalau gagal/tidak ada. */
int pk_read_proc(pid_t pid, struct pk_proc *out);

/* Baca PSS satu proses dari /proc/<pid>/smaps_rollup.
 * Mengembalikan bita, atau 0 kalau tidak boleh dibaca / tidak ada. */
unsigned long long pk_read_pss(pid_t pid);

/* Sama seperti pk_read_pss, tetapi sekaligus mengembalikan inode folder
 * /proc/<pid> yang benar-benar dibaca. Pemanggil bisa membandingkannya dengan
 * pk_proc.stat_ino untuk memastikan RSS dan PSS berasal dari proses yang sama
 * (PID bisa didaur ulang di antara dua pembacaan). Mengembalikan bita, atau 0
 * kalau tidak boleh dibaca / tidak ada. */
unsigned long long pk_read_pss_ino(pid_t pid, unsigned long long *ino);

/* Paling akurat: PSS **dan** RSS dari satu pembacaan smaps_rollup yang sama.
 *
 * Inilah cara membandingkan keduanya dengan benar. RSS dari /proc/<pid>/stat
 * dihitung kernel pada saat berkas itu dibaca; kalau prosesnya sedang tumbuh
 * (kompilasi, aplikasi yang memuat berkas), RSS beberapa milidetik kemudian
 * sudah lebih besar — dan PSS dari smaps_rollup bisa tampak melebihi RSS lama
 * itu. Untuk satu proses "PSS > RSS" mustahil; yang terjadi adalah dua
 * pengamatan pada waktu berbeda. Di sini keduanya berasal dari berkas yang
 * sama, jadi selalu konsisten.
 *
 * *rss_sekarang dan *ino boleh NULL. Mengembalikan PSS (bita), atau 0 kalau
 * prosesnya tidak ada / tidak boleh dibaca. */
unsigned long long pk_read_mem_ino(pid_t pid, unsigned long long *rss_sekarang,
                                   unsigned long long *ino);

/* Jumlah proses yang PSS-nya dibaca ulang pada satu panggilan pk_scan.
 *
 * Ini barisan berjalan (round-robin), bukan sampel acak: setiap panggilan
 * membaca `maks` proses berikutnya, jadi seluruh daftar tetap tercakup dan
 * tidak ada proses yang "lupa" diperbarui. Dengan 100 proses dan maks 48,
 * satu proses diperbarui setiap dua-tiga detak — cukup untuk angka memori
 * yang bergerak lambat, sementara bebannya tetap di bawah 1 ms per detak.
 * Isi 0 untuk menonaktifkan pembacaan PSS (dipakai uji kecepatan). */
void pk_set_pss_per_detak(int maks);
int pk_pss_per_detak(void);

/* Hitung ulang seluruh tabel PSS tanpa batas, sekali.
 * Dipakai sebelum menyusun tangkapan layar atau saat pengguna membuka
 * halaman yang memerlukan angka pasti. Mengembalikan jumlah proses yang
 * berhasil dibaca. */
int pk_pss_penuh(struct pk_proc *arr, int n);

/* Isi sistem (CPU total/idle, memori) dari /proc/stat dan /proc/meminfo. */
int pk_read_system(struct pk_system *out);

/* Pindai semua proses. Mengembalikan jumlah yang terisi, atau -1 kalau /proc
 * tidak bisa dibuka. Hasil diurutkan menurun berdasarkan CPU. */
int pk_scan(struct pk_proc *arr, int max, struct pk_system *sys);

/* Akhiri proses: SIGTERM (selalu), SIGKILL hanya kalau paksa=1.
 * Kembalian: 0 berhasil, -1 pid terlarang, -2 sudah tidak ada,
 * -3 proses sistem, -4 butuh hak administrator, -5 gagal lain. */
int pk_akhiri_proses(int pid, int paksa);
int pk_masih_hidup(int pid);

/* --- rumus --- */

/* Frekuensi clock kernel (biasanya 100). */
long pk_hz(void);

/* CPU % dengan skala 100% = SELURUH mesin (sama dengan top / XFCE).
 *
 * Ini rumus yang sama dengan cpu_pct() versi Python: ticks_delta dibagi ncpu,
 * supaya proses yang memakai 1 core penuh pada mesin 4 thread tampil 25%,
 * bukan 100%. */
double pk_cpu_pct(unsigned long long ticks_delta, double dt_sec, int ncpu);

/* CPU % sistem dari dua sampel berturut-turut. */
double pk_system_cpu_pct(unsigned long long total_a, unsigned long long idle_a,
                         unsigned long long total_b, unsigned long long idle_b);

#endif /* KABATASK_PROC_H */
