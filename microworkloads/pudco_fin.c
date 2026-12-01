/* pudco.c -- Test 2/3 co-runner.  Between cycle S and E it issues bursts of N row operations, then idles
 * for GAP cycles, repeatedly.
 *   mode 0 = PUD:  N in-DRAM row XORs (rows <bank_row> of three 256 KB slots -> one bank/rank).
 *   mode 1 = CPU:  the same work done conventionally: N x 8 KB of  D = A ^ B  streamed through 3 x 8 MB buffers.
 * usage: pudco_fin.exe <mode> <bank_row 0..31> <S> <E> <N> <GAP> [TOTAL]   (TOTAL>0: fixed work, run exactly TOTAL bursts, ignore E, and report completion time)     (N = 0 -> never issues work: the "idle neighbour" case)
 * Host self-test:  gcc -O2 -DHOST_SIM -std=c99 -w -o pudco_host pudco.c && ./pudco_host 0 3 0 2000000 4 1000 */
#define _POSIX_C_SOURCE 200112L
#include "pud.h"
#ifndef HOST_SIM
#include <m5op.h>
#else
void rowop_xor(void *d, void *a, void *b) { uint64_t *x = d, *y = a, *z = b; for (int i = 0; i < PUD_ROW_BYTES / 8; i++) x[i] = y[i] ^ z[i]; }
void rowop_and(void *d, void *a, void *b) { }
void rowop_or (void *d, void *a, void *b) { }
void rowop_not(void *d, void *a) { }
#endif
static inline uint64_t tsc_raw(void) { uint32_t lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return ((uint64_t)hi << 32) | lo; }
#ifdef HOST_SIM                         /* host self-test only: count from program start, like gem5 does */
static uint64_t tsc0; static inline uint64_t tsc(void) { if (!tsc0) tsc0 = tsc_raw(); return tsc_raw() - tsc0; }
#else
#define tsc tsc_raw
#endif
#define CPU_ROWS 1024                         /* 1024 rows x 8 KB = 8 MB per buffer */

int main(int argc, char **argv) {
    if (argc < 7) { printf("usage: pudco_fin mode bank_row S E N GAP [TOTAL]\n"); return 1; }
    uint64_t TOTAL = argc > 7 ? strtoull(argv[7], 0, 10) : 0;
    int mode = atoi(argv[1]), br = atoi(argv[2]); uint64_t S = strtoull(argv[3], 0, 10), E = strtoull(argv[4], 0, 10);
    int N = atoi(argv[5]); uint64_t GAP = strtoull(argv[6], 0, 10);
    uint32_t *A = 0, *B = 0, *D = 0; uint64_t *CA = 0, *CB = 0, *CD = 0;
    if (mode == 0) {
        PUD_R = 32; A = pud_alloc_row(); B = pud_alloc_row(); D = pud_alloc_row();     /* 3 slots from one arena */
        for (long i = 0; i < 32L * PUD_ROWW; i++) { A[i] = 0x9e3779b9u * (uint32_t)(i + 1); B[i] = 0x85ebca6bu * (uint32_t)(i + 7); }
    } else {
        size_t n = (size_t)CPU_ROWS * PUD_ROW_BYTES / 8; CA = malloc(n * 8); CB = malloc(n * 8); CD = malloc(n * 8);
        for (size_t i = 0; i < n; i++) { CA[i] = i * 0x9e3779b97f4a7c15ull; CB[i] = i * 0xbf58476d1ce4e5b9ull; CD[i] = 0; }
    }
    uint64_t bursts = 0, burst_cyc = 0, pos = 0;
    while (tsc() < S) ;
    uint64_t tstart = tsc();
    printf("pudco: mode=%d bank_row=%d N=%d GAP=%llu  started at cycle %llu\n", mode, br, N, (unsigned long long)GAP, (unsigned long long)tsc());
    while (N > 0) {
        uint64_t t0 = tsc(); if (TOTAL ? bursts >= TOTAL : t0 >= E) break;
        if (mode == 0) {
            for (int i = 0; i < N; i++) rowop_xor(D + br * PUD_ROWW, A + br * PUD_ROWW, B + br * PUD_ROWW);
        } else {
            for (int i = 0; i < N; i++) { size_t off = (size_t)(pos++ % CPU_ROWS) * (PUD_ROW_BYTES / 8);
                for (int w = 0; w < PUD_ROW_BYTES / 8; w++) CD[off + w] = CA[off + w] ^ CB[off + w]; }
        }
        uint64_t t1 = tsc(); bursts++; burst_cyc += t1 - t0;
        while (tsc() - t1 < GAP) ;
    }
    uint64_t fin = tsc();
    uint64_t done = fin;
    if (TOTAL) {      /* completion time: row ops are posted, so wait for the last result with a dependent load */
        volatile uint64_t sink;
        if (mode == 0) sink = D[br * PUD_ROWW]; else sink = CD[(pos ? (pos - 1) % CPU_ROWS : 0) * (PUD_ROW_BYTES / 8)];
        __asm__ volatile("lfence" ::: "memory");
        done = tsc() + (sink & 0);
        printf("pudco: FIXED WORK %llu bursts x %d ops: issue finished at cycle %llu, result visible at cycle %llu, completion time %llu cycles (from start %llu)\n",
               (unsigned long long)TOTAL, N, (unsigned long long)fin, (unsigned long long)done, (unsigned long long)(done - tstart), (unsigned long long)tstart);
    }
    printf("pudco: finished at cycle %llu, %llu bursts, mean burst %.0f cycles (%.0f per op)\n", (unsigned long long)fin,
           (unsigned long long)bursts, bursts ? (double)burst_cyc / bursts : 0.0, (bursts && N) ? (double)burst_cyc / bursts / N : 0.0);
    if (mode == 0 && N > 0) {                           /* did the row ops really compute? */
        long bad = 0; for (long i = 0; i < PUD_ROWW; i++) if (D[br * PUD_ROWW + i] != (A[br * PUD_ROWW + i] ^ B[br * PUD_ROWW + i])) bad++;
        printf("pudco: row-op result check: %s (%ld bad words)\n", bad ? "FAIL" : "OK", bad); }
    return 0; }
