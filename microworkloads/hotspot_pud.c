/* hotspot_pud.c -- HotSpot on bit-plane PUD (rowop AND/OR/XOR/NOT only), 32-bit fixed point (20 frac bits).
 * Same math as hotspot_cpu.c, so results must match it bit-for-bit.
 *
 * Layout: grid cell (y,x) -> lane y*n+x.  One DRAM row = 65,536 lanes; a plane spans R = ceil(n*n/65536) rows.
 * Each iteration:
 *   phase A (CPU):  build the N,S,E,W neighbour planes from T with word-level lane shifts + edge replication
 *   phase B (PUD):  9 add/sub operations of 32-bit planes (all row ops)
 * stats.txt blocks come in pairs per iteration:  odd = phase A (CPU data movement), even = phase B (PUD compute).
 * Usage: hotspot_pud.exe <n> <iters> [v]      n<=1024; give 'v' to verify against a scalar CPU reference (slow in gem5).
 * Host test:  gcc -O2 -DHOST_SIM -std=c99 -w -o hotspot_pud_host hotspot_pud.c && ./hotspot_pud_host 64 10 v */
#define _POSIX_C_SOURCE 200112L
#include "pud.h"
#ifndef HOST_SIM
#include <m5op.h>
#else
static void rw(void *d, void *a, void *b, int op) {
    uint64_t *x = d, *y = a, *z = b;
    for (int i = 0; i < PUD_ROW_BYTES / 8; i++) x[i] = op == 0 ? y[i] & z[i] : op == 1 ? y[i] | z[i] : op == 2 ? y[i] ^ z[i] : ~y[i]; }
void rowop_and(void *d, void *a, void *b) { rw(d, a, b, 0); }
void rowop_or (void *d, void *a, void *b) { rw(d, a, b, 1); }
void rowop_xor(void *d, void *a, void *b) { rw(d, a, b, 2); }
void rowop_not(void *d, void *a)          { rw(d, a, a, 3); }
#define m5_reset_stats(a, b) ((void)0)
#define m5_dump_stats(a, b) ((void)0)
#endif

#define F 20
#define AMB 80.0
#define W 32
#define MAXN 1024
#define MAXL (MAXN * MAXN)
static const double SC = 1048576.0;
static int64_t X0[MAXL], QV[MAXL], OUT[MAXL];
static int32_t RA[MAXL], RB[MAXL];                 /* scalar reference buffers */
static uint64_t MASK[4][MAXL / 64 + 64];           /* E, W, S, N validity masks */
static uint32_t rs = 12345u;
static double rnd01(void) { rs = rs * 1664525u + 1013904223u; return (rs >> 8) / 16777216.0; }
static long long rnd_(double v) { return (long long)(v >= 0 ? v + 0.5 : v - 0.5); }
typedef struct { int n, sh[4], sg[4]; } terms;
static terms quant(double coef, int K) {
    terms t; t.n = 0; double r = coef;
    for (int k = 0; k < K && r != 0; k++) {
        double x = r < 0 ? -r : r; int e = 0;
        while (x < 1.0) { x *= 2.0; e--; }
        while (x >= 2.0) { x /= 2.0; e++; }
        if (x > 1.41421356237) e++;
        double p = 1.0; if (e < 0) for (int i = 0; i < -e; i++) p /= 2.0; else for (int i = 0; i < e; i++) p *= 2.0;
        t.sh[t.n] = -e; t.sg[t.n] = r > 0 ? 1 : -1; r -= t.sg[t.n] * p; t.n++; }
    return t; }

/* out[i] = in[i+k]  (k may be negative), then keep out where mask=1, else the original in[i] */
static void lane_shift_blend(uint64_t *restrict out, const uint64_t *restrict in, long k, const uint64_t *restrict m, int nw) {
    long ak = k < 0 ? -k : k; int ws = (int)(ak >> 6), bs = (int)(ak & 63);
    if (k >= 0) {
        int main_end = nw - ws - 1; if (main_end < 0) main_end = 0; if (main_end > nw) main_end = nw;
        if (bs) { for (int w = 0; w < main_end; w++) out[w] = (in[w + ws] >> bs) | (in[w + ws + 1] << (64 - bs)); }
        else    { for (int w = 0; w < main_end; w++) out[w] = in[w + ws]; }
        for (int w = main_end; w < nw; w++) { uint64_t v = 0;
            if (w + ws < nw) v = in[w + ws] >> bs; if (bs && w + ws + 1 < nw) v |= in[w + ws + 1] << (64 - bs); out[w] = v; }
    } else {
        int start = ws + 1; if (start > nw) start = nw;
        for (int w = 0; w < start; w++) { uint64_t v = 0;
            if (w - ws >= 0) v = in[w - ws] << bs; if (bs && w - ws - 1 >= 0) v |= in[w - ws - 1] >> (64 - bs); out[w] = v; }
        if (bs) { for (int w = start; w < nw; w++) out[w] = (in[w - ws] << bs) | (in[w - ws - 1] >> (64 - bs)); }
        else    { for (int w = start; w < nw; w++) out[w] = in[w - ws]; }
    }
    for (int w = 0; w < nw; w++) out[w] = (out[w] & m[w]) | (in[w] & ~m[w]); }

static void pud_apply(pud_t *acc, const pud_t *src, int sh, int sg) {   /* acc += sg * (src >> sh) */
    pud_t v; pud_view_asr(&v, src, sh); if (sg > 0) pud_add(acc, acc, &v); else pud_sub(acc, acc, &v); }

int main(int argc, char **argv) {
    int n = argc > 1 ? atoi(argv[1]) : 64, iters = argc > 2 ? atoi(argv[2]) : 10, verify = argc > 3;
    if (n > MAXN || n < 3) return 1;
    long L = (long)n * n; PUD_R = (int)((L + PUD_LANES - 1) / PUD_LANES); if (PUD_R > 32) return 1;
    int NW = PUD_R * (PUD_ROW_BYTES / 8);                       /* 64-bit words per plane */
    /* ---- constants, initial data (identical to hotspot_cpu.c) ---- */
    double g = 0.016 / n, t_chip = 0.0005;
    double Cap = 0.5 * 1.75e6 * t_chip * g * g, Rx = g / (2.0 * 100 * t_chip * g), Rz = t_chip / (100 * g * g);
    double step = 0.001 / (3.0e6 / (0.5 * t_chip * 1.75e6)) / 1000.0, Cap_1 = step / Cap, a = Cap_1 / Rx, c = Cap_1 / Rz;
    terms TA = quant(a, 2), TC = quant(-c, 2);
    for (long i = 0; i < L; i++) { double t0 = 320.0 + 25.0 * rnd01(), p = 0.1 * rnd01();
        X0[i] = (int32_t)rnd_(t0 * SC); QV[i] = (int32_t)rnd_((Cap_1 * p + c * AMB) * SC); }
    for (long i = 0; i < L; i++) { int y = (int)(i / n), x = (int)(i % n);
        if (x < n - 1) MASK[0][i >> 6] |= 1ull << (i & 63);
        if (x > 0)     MASK[1][i >> 6] |= 1ull << (i & 63);
        if (y < n - 1) MASK[2][i >> 6] |= 1ull << (i & 63);
        if (y > 0)     MASK[3][i >> 6] |= 1ull << (i & 63); }
    long shiftk[4] = {1, -1, n, -n};                           /* E, W, S, N */
    /* ---- PUD state ---- */
    pud_init();
    pud_t T, Tn, Q, nb[4], s1, s2, s4;
    pud_new(&T, W); pud_new(&Tn, W); pud_new(&Q, W); for (int d = 0; d < 4; d++) pud_new(&nb[d], W);
    pud_new(&s1, W); pud_new(&s2, W); pud_new(&s4, W);
    pud_load(&T, X0, (int)L); pud_load(&Q, QV, (int)L);
    pud_t *Tc = &T, *Tx = &Tn;
    /* ---- iterations ---- */
    for (int it = 0; it < iters; it++) {
        m5_reset_stats(0, 0);
        for (int d = 0; d < 4; d++) for (int j = 0; j < W; j++)
            lane_shift_blend((uint64_t *)nb[d].pl[j], (const uint64_t *)Tc->pl[j], shiftk[d], MASK[d], NW);
        m5_dump_stats(0, 0);
        m5_reset_stats(0, 0);
        pud_add(&s1, &nb[2], &nb[3]);                          /* S + N */
        pud_add(&s2, &nb[0], &nb[1]);                          /* E + W */
        pud_add(&s1, &s1, &s2);
        { pud_t t4; pud_view_shl(&t4, Tc, 2); pud_sub(&s4, &s1, &t4); }   /* X = N+S+E+W - 4T */
        pud_add(Tx, Tc, &Q);
        for (int k = 0; k < TA.n; k++) pud_apply(Tx, &s4, TA.sh[k], TA.sg[k]);
        for (int k = 0; k < TC.n; k++) pud_apply(Tx, Tc, TC.sh[k], TC.sg[k]);
        m5_dump_stats(0, 0);
        pud_t *t = Tc; Tc = Tx; Tx = t;
    }
    pud_store(Tc, OUT, (int)L);
    uint32_t chk = 0; double mean = 0; for (long i = 0; i < L; i++) { chk += (uint32_t)OUT[i]; mean += OUT[i] / SC; }
    printf("n=%d iters=%d checksum=%u mean=%.6f K  (R=%d rows/plane)\n", n, iters, chk, mean / L, PUD_R);
    if (verify) {                                               /* scalar reference, same math as hotspot_cpu.c */
        int32_t *t = RA, *r = RB; for (long i = 0; i < L; i++) t[i] = (int32_t)X0[i];
        for (int it = 0; it < iters; it++) {
            for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
                const int32_t *row = t + (long)y * n; int32_t T0 = row[x];
                int32_t up = (y > 0 ? row - n : row)[x], dn = (y < n - 1 ? row + n : row)[x];
                int32_t E = row[x < n - 1 ? x + 1 : x], Wn = row[x > 0 ? x - 1 : x];
                int32_t X = up + dn + E + Wn - 4 * T0, v = T0 + (int32_t)QV[(long)y * n + x];
                for (int k = 0; k < TA.n; k++) v += TA.sg[k] * (X >> TA.sh[k]);
                for (int k = 0; k < TC.n; k++) v += TC.sg[k] * (T0 >> TC.sh[k]);
                r[(long)y * n + x] = v; }
            int32_t *tm = t; t = r; r = tm; }
        long bad = 0; for (long i = 0; i < L; i++) if ((int32_t)OUT[i] != t[i]) bad++;
        printf("verify vs scalar reference: mismatches %ld / %ld\n", bad, L); }
    return 0; }
