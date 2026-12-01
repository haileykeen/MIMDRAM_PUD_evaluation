/* hotspot_native.c -- hotspot_cpu.c with MAXN 1024 and wall-clock timing (build with -DNATIVE). Same arithmetic, same checksums. */
/* hotspot_cpu.c -- CPU HotSpot baseline, SAME fixed-point arithmetic the PUD version will use.
 * int32, 20 fractional bits, 2 shift-add terms per coefficient, replicate-padded edges.
 * Usage: hotspot_cpu.exe <grid_side> <iterations>        (grid_side <= 256).  Build with -O3 -msse2
 * stats.txt block 1 = the iteration loop only.  ns per cell-iteration = sim_ticks/1000/(n*n*iters).
 * Native check:  gcc -O2 -DNATIVE -std=c99 -o hotspot_cpu_native hotspot_cpu.c && ./hotspot_cpu_native 64 10 */
#define _POSIX_C_SOURCE 200112L
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#ifndef NATIVE
#include <m5op.h>
#else
#define m5_reset_stats(a, b) ((void)0)
#define m5_dump_stats(a, b) ((void)0)
#endif
#define F 20
#define AMB 80.0
#define MAXN 1024
static const double SC = 1048576.0;   /* 2^F */
static int32_t A[MAXN*MAXN], B[MAXN*MAXN], Q[MAXN*MAXN];
static uint32_t rs = 12345u;
static double rnd01(void) { rs = rs * 1664525u + 1013904223u; return (rs >> 8) / 16777216.0; }
typedef struct { int n, sh[4], sg[4]; } terms;
static long long rnd_(double v) { return (long long)(v >= 0 ? v + 0.5 : v - 0.5); }   /* no libm: old gem5 safety */
static terms quant(double coef, int K) {
    terms t; t.n = 0; double r = coef;
    for (int k = 0; k < K && r != 0; k++) {
        double x = r < 0 ? -r : r; int e = 0;
        while (x < 1.0) { x *= 2.0; e--; }
        while (x >= 2.0) { x /= 2.0; e++; }
        if (x > 1.41421356237) e++;                       /* nearest power of two in log domain */
        double p = 1.0; if (e < 0) for (int i = 0; i < -e; i++) p /= 2.0; else for (int i = 0; i < e; i++) p *= 2.0;
        t.sh[t.n] = -e; t.sg[t.n] = r > 0 ? 1 : -1; r -= t.sg[t.n] * p; t.n++; }
    return t; }
/* 2 shift-add terms, branch-free: en = -1 if the term exists else 0; sg = 0 (+) or -1 (-) */
typedef struct { int sh0, sh1, en0, en1, sg0, sg1; } t2;
static t2 mk(const terms *t) {
    t2 r; r.sh0 = t->n > 0 ? t->sh[0] : 0; r.sh1 = t->n > 1 ? t->sh[1] : 0;
    r.en0 = t->n > 0 ? -1 : 0; r.en1 = t->n > 1 ? -1 : 0;
    r.sg0 = (t->n > 0 && t->sg[0] < 0) ? -1 : 0; r.sg1 = (t->n > 1 && t->sg[1] < 0) ? -1 : 0; return r; }
#define APP(P, x) ( ((((x) >> (P).sh0) & (P).en0) ^ (P).sg0) - (P).sg0 + ((((x) >> (P).sh1) & (P).en1) ^ (P).sg1) - (P).sg1 )

int main(int argc, char **argv) {
    int n = argc > 1 ? atoi(argv[1]) : 64, iters = argc > 2 ? atoi(argv[2]) : 10;
    if (n > MAXN || n < 3) return 1;
    double g = 0.016 / n, t_chip = 0.0005;
    double Cap = 0.5 * 1.75e6 * t_chip * g * g, Rx = g / (2.0 * 100 * t_chip * g), Rz = t_chip / (100 * g * g);
    double step = 0.001 / (3.0e6 / (0.5 * t_chip * 1.75e6)) / 1000.0, Cap_1 = step / Cap, a = Cap_1 / Rx, c = Cap_1 / Rz;
    terms TAt = quant(a, 2), TCt = quant(-c, 2); const t2 TA = mk(&TAt), TC = mk(&TCt);
    for (int i = 0; i < n * n; i++) { double t0 = 320.0 + 25.0 * rnd01(), p = 0.1 * rnd01();
        A[i] = (int32_t)rnd_(t0 * SC); Q[i] = (int32_t)rnd_((Cap_1 * p + c * AMB) * SC); }
    int32_t *t = A, *r = B;
    struct timespec t0_, t1_; clock_gettime(CLOCK_MONOTONIC, &t0_);
    for (int it = 0; it < iters; it++) {
        for (int y = 0; y < n; y++) {
            const int32_t *row = t + y * n, *up = y > 0 ? row - n : row, *dn = y < n - 1 ? row + n : row;
            const int32_t *q = Q + y * n; int32_t *restrict out = r + y * n;
            { int32_t T0 = row[0]; int32_t X = up[0] + dn[0] + row[1] + row[0] - 4 * T0; out[0] = T0 + APP(TA, X) + APP(TC, T0) + q[0]; }
            for (int x = 1; x < n - 1; x++) {
                int32_t T0 = row[x]; int32_t X = up[x] + dn[x] + row[x+1] + row[x-1] - 4 * T0;
                out[x] = T0 + APP(TA, X) + APP(TC, T0) + q[x]; }
            { int x = n - 1; int32_t T0 = row[x]; int32_t X = up[x] + dn[x] + row[x] + row[x-1] - 4 * T0; out[x] = T0 + APP(TA, X) + APP(TC, T0) + q[x]; }
        }
        int32_t *tmp = t; t = r; r = tmp;
    }
    clock_gettime(CLOCK_MONOTONIC, &t1_);
    double secs_ = (t1_.tv_sec - t0_.tv_sec) + 1e-9 * (t1_.tv_nsec - t0_.tv_nsec);
    uint32_t chk = 0; double mean = 0; for (int i = 0; i < n * n; i++) { chk += (uint32_t)t[i]; mean += t[i] / SC; }
    printf("n=%d iters=%d checksum=%u mean=%.6f K\n", n, iters, chk, mean / (n * n));
    printf("NATIVE n=%d  ns per cell-iteration = %.3f\n", n, secs_ * 1e9 / ((double)n * n * iters));
    return 0; }
