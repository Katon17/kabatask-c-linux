/* banding.c — bandingkan sampler C dengan angka pembanding sistem.
 *
 * Mengeluarkan data dalam format yang mudah dibandingkan:
 *   - CPU % per proses dari implementasi C
 *   - RSS/PSS tiap proses
 *   - total RSS, total PSS, jumlah proses
 *
 * Dipakai oleh tools/bandingkan.py untuk membandingkan dengan versi Python
 * dan dengan /proc langsung.
 */
#define _POSIX_C_SOURCE 200809L
#include "proc.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

int main(void)
{
    struct pk_system a, b;
    if (pk_read_system(&a) != 0) {
        fprintf(stderr, "gagal membaca /proc/stat\n");
        return 1;
    }

    struct pk_proc *p1 = calloc(PK_MAX_PROSES, sizeof *p1);
    struct pk_proc *p2 = calloc(PK_MAX_PROSES, sizeof *p2);
    if (!p1 || !p2) {
        fprintf(stderr, "calloc gagal\n");
        return 1;
    }

    int n1 = pk_scan(p1, PK_MAX_PROSES, &a);

    /* tunggu ~1 detik seperti tick bawaan KabaTask */
    struct timespec ts = {1, 0};
    nanosleep(&ts, NULL);

    pk_read_system(&b);
    int n2 = pk_scan(p2, PK_MAX_PROSES, &b);

    /* hitung CPU per proses dari selisih tick */
    double dt = 1.0;
    for (int i = 0; i < n2; i++) {
        for (int j = 0; j < n1; j++) {
            if (p1[j].pid == p2[i].pid && p1[j].start == p2[i].start) {
                unsigned long long d = (p2[i].utime + p2[i].stime)
                                     - (p1[j].utime + p1[j].stime);
                p2[i].cpu = pk_cpu_pct(d, dt, a.ncpu);
                break;
            }
        }
    }

    /* PSS untuk semua yang bisa dibaca */
    unsigned long long total_rss = 0, total_pss = 0;
    int pss_terbaca = 0;
    for (int i = 0; i < n2; i++) {
        p2[i].pss = pk_read_pss(p2[i].pid);
        if (p2[i].pss)
            pss_terbaca++;
        total_rss += p2[i].rss;
        total_pss += p2[i].pss ? p2[i].pss : p2[i].rss;
    }

    printf("proses_total %d\n", n2);
    printf("ncpu %d\n", a.ncpu);
    printf("pss_terbaca %d\n", pss_terbaca);
    printf("total_rss %llu\n", total_rss);
    printf("total_pss %llu\n", total_pss);
    printf("cpu_sistem %.2f\n",
           pk_system_cpu_pct(a.cpu_total, a.cpu_idle, b.cpu_total, b.cpu_idle));
    printf("mem_total_kb %ld\n", a.mem_total_kb);
    printf("mem_avail_kb %ld\n", b.mem_avail_kb);

    /* 10 proses teratas menurut CPU */
    printf("--- proses ---\n");
    for (int i = 0; i < n2 && i < 10; i++)
        printf("%d %s %.2f %llu %llu\n",
               (int)p2[i].pid, p2[i].name, p2[i].cpu, p2[i].rss, p2[i].pss);

    free(p1);
    free(p2);
    return 0;
}
