/* reader.c -- Test 3 reader.  A dependent pointer chase (every load needs the previous one),
 * timed with rdtsc (= simulated CPU cycles in gem5).  Reports load latency in three phases:
 *   0 idle (t < S), 1 active (S <= t < E, the co-runner is bursting), 2 after (t >= E).
 * usage: reader.exe <K slots> <bank_row -1..31> <S> <E> <T_END>      (S,E,T_END in CPU cycles)
 *   bank_row >= 0 : every node sits in row index <bank_row> of its 256 KB slot (one fixed bank/rank);
 *                   128 nodes per slot, K slots.   bank_row = -1: nodes spread over all banks, 4096 per slot.
 * Host self-test:  gcc -O2 -DHOST_SIM -std=c99 -w -o reader_host reader.c && ./reader_host 4 -1 0 0 0 */
#define _POSIX_C_SOURCE 200112L
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#ifndef HOST_SIM
#include <m5op.h>
#else
#define m5_reset_stats(a, b) ((void)0)
#define m5_dump_stats(a, b) ((void)0)
#endif
#ifndef BATCH
#define BATCH 1            /* loads per timing sample: 1 for in-order CPUs, 32 for out-of-order */
#endif
#ifndef CLK_GHZ
#define CLK_GHZ 2.0        /* gem5 default --cpu-clock; check config.ini */
#endif
#define SLOT (256 * 1024)
#define ROWB 8192
#define LINES_ROW 128
#define LINES_SLOT 4096

static inline uint64_t tsc_raw(void) { uint32_t lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return ((uint64_t)hi << 32) | lo; }
#ifdef HOST_SIM                         /* host self-test only: count from program start, like gem5 does */
static uint64_t tsc0; static inline uint64_t tsc(void) { if (!tsc0) tsc0 = tsc_raw(); return tsc_raw() - tsc0; }
#else
#define tsc tsc_raw
#endif

#define NB_EXACT 4096
#define NB (NB_EXACT + 40)
static unsigned hist[3][NB]; static uint64_t cnt[3], sum[3], mx[3];
static int binof(uint64_t v) { if (v < NB_EXACT) return (int)v; int l = 0; while (v >>= 1) l++; return NB_EXACT + (l - 12); }
static uint64_t pct(int ph, double q) {              /* value (cycles); log bins report their upper edge */
    uint64_t target = (uint64_t)(q * cnt[ph]); if (target < 1) target = 1; uint64_t c = 0;
    for (int b = 0; b < NB; b++) { c += hist[ph][b]; if (c >= target) return b < NB_EXACT ? (uint64_t)b : (2ull << (b - NB_EXACT + 12)) - 1; }
    return mx[ph]; }

static char *arena; static int BR;
static char *nodeaddr(long i) {
    if (BR >= 0) { long k = i / LINES_ROW, l = i % LINES_ROW; return arena + k * SLOT + (long)BR * ROWB + l * 64; }
    return arena + i * 64; }

int main(int argc, char **argv) {
    if (argc < 6) { printf("usage: reader K bank_row S E T_END\n"); return 1; }
    int K = atoi(argv[1]); BR = atoi(argv[2]);
    uint64_t S = strtoull(argv[3], 0, 10), E = strtoull(argv[4], 0, 10), TE = strtoull(argv[5], 0, 10);
    long N = (long)K * (BR >= 0 ? LINES_ROW : LINES_SLOT);
    void *a; if (posix_memalign(&a, SLOT, (size_t)K * SLOT)) { printf("alloc failed\n"); return 1; }   /* ONE call: contiguous */
    arena = (char *)a;
    uint32_t *perm = malloc(N * sizeof(uint32_t)); uint64_t x = 88172645463325252ull;
    for (long i = 0; i < N; i++) perm[i] = (uint32_t)i;
    for (long i = N - 1; i > 0; i--) {                         /* Sattolo: one cycle through all nodes */
        x ^= x << 13; x ^= x >> 7; x ^= x << 17; long j = (long)(x % (uint64_t)i);
        uint32_t t = perm[i]; perm[i] = perm[j]; perm[j] = t; }
    for (long i = 0; i < N; i++) *(void **)nodeaddr(i) = nodeaddr(perm[i]);
#ifdef HOST_SIM
    { long len = 0; void **q = (void **)nodeaddr(0); do { q = (void **)*q; len++; } while (q != (void **)nodeaddr(0) && len <= N);
      printf("host check: cycle length %ld of %ld nodes -> %s\n", len, N, len == N ? "OK" : "BAD"); }
#endif
    free(perm);

    void **p = (void **)nodeaddr(0);
    uint64_t m0 = tsc();
    printf("reader: K=%d bank_row=%d nodes=%ld (%ld KB) BATCH=%d  measuring from cycle %llu  S=%llu E=%llu T_END=%llu\n",
           K, BR, N, N * 64 / 1024, BATCH, (unsigned long long)m0, (unsigned long long)S, (unsigned long long)E, (unsigned long long)TE);
    if (m0 >= S && S) printf("WARNING: measurement started after S -- raise S/E/T_END\n");
    int cur = -1;
    m5_reset_stats(0, 0);
    for (;;) {
        uint64_t t0 = tsc(); if (t0 >= TE) break;
        for (int b = 0; b < BATCH; b++) p = (void **)*p;
        uint64_t t1 = tsc();
        int ph = t0 < S ? 0 : (t0 < E ? 1 : 2);
        if (ph != cur) { if (cur >= 0) { m5_dump_stats(0, 0); m5_reset_stats(0, 0); } cur = ph; }
        uint64_t d = (t1 - t0) / BATCH;
        hist[ph][binof(d)]++; cnt[ph]++; sum[ph] += d; if (d > mx[ph]) mx[ph] = d;
    }
    m5_dump_stats(0, 0);
    printf("final pointer %p\n", (void *)p);
    printf("phase    samples   mean_cyc  p50  p99  p99.9      max   | mean_ns   p99_ns     max_ns   (cycles per load; ns at %.1f GHz)\n", CLK_GHZ);
    const char *nm[3] = {"idle  ", "active", "after "};
    for (int ph = 0; ph < 3; ph++) {
        if (!cnt[ph]) { printf("%s  (no samples)\n", nm[ph]); continue; }
        double mean = (double)sum[ph] / cnt[ph];
        printf("%s %9llu %10.1f %4llu %4llu %6llu %9llu   | %7.1f %8.1f %10.1f\n", nm[ph], (unsigned long long)cnt[ph], mean,
               (unsigned long long)pct(ph, .5), (unsigned long long)pct(ph, .99), (unsigned long long)pct(ph, .999), (unsigned long long)mx[ph],
               mean / CLK_GHZ, pct(ph, .99) / CLK_GHZ, mx[ph] / CLK_GHZ); }
    return 0; }
