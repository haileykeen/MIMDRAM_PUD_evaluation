/* elem.c -- positive control for Test 1: elementwise  c = a + b  on N = R x 65,536 elements, W-bit unsigned.
 * Each run measures, in separate stats blocks (1-based order in stats.txt):
 *   1  PUD add          data already in bit-plane layout, caches cold (operands written back before the region)
 *   2  CPU add, cold    plain arrays, SSE2-vectorized loop, caches evicted first
 *   3  CPU add, warm    the same loop run again immediately
 *   4  (flag x only) end-to-end PUD: transpose a and b in, add, transpose c out, then CHECK the result
 * usage: elem.exe <R 1..32> <W 8|16|32> [x]
 * Host self-test: gcc -O2 -DHOST_SIM -std=c99 -w -o elem_host elem.c && ./elem_host 1 32 x */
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

#define DEF_ADD(T) static void cpu_add_##T(T *restrict c, const T *restrict a, const T *restrict b, long n) { for (long i = 0; i < n; i++) c[i] = (T)(a[i] + b[i]); }
DEF_ADD(uint8_t) DEF_ADD(uint16_t) DEF_ADD(uint32_t)
static void cpu_add(int W, void *c, void *a, void *b, long n) {
    if (W == 8) cpu_add_uint8_t(c, a, b, n); else if (W == 16) cpu_add_uint16_t(c, a, b, n); else cpu_add_uint32_t(c, a, b, n); }

static uint32_t rs = 2463534242u;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }

int main(int argc, char **argv) {
    int R = argc > 1 ? atoi(argv[1]) : 1, W = argc > 2 ? atoi(argv[2]) : 32;
    int xpose = argc > 3 && strchr(argv[3], 'x');
    if (R < 1 || R > 32 || (W != 8 && W != 16 && W != 32)) { printf("usage: elem R(1..32) W(8|16|32) [x]\n"); return 1; }
    long N = (long)R * PUD_LANES;
    PUD_R = R; pud_init();
    pud_t a, b, c; pud_new(&a, W); pud_new(&b, W); pud_new(&c, W);
    long pw = (long)R * PUD_ROWW;                                 /* 32-bit words per bit-plane */
    for (int j = 0; j < W; j++) for (long k = 0; k < pw; k++) { a.pl[j][k] = rnd(); b.pl[j][k] = rnd(); }
    size_t bytes = (size_t)N * (W / 8);
    void *A, *B, *C;
    if (posix_memalign(&A, 64, bytes) || posix_memalign(&B, 64, bytes) || posix_memalign(&C, 64, bytes)) return 1;
    for (size_t k = 0; k < bytes / 4; k++) { ((uint32_t *)A)[k] = rnd(); ((uint32_t *)B)[k] = rnd(); ((uint32_t *)C)[k] = 0; }
    size_t EV = 8u << 20; uint64_t *ev = malloc(EV); memset(ev, 1, EV); uint64_t sink = 0;
#define EVICT() do { for (size_t i = 0; i < EV / 8; i++) sink += ev[i]; } while (0)

    EVICT(); m5_reset_stats(0, 0); pud_add(&c, &a, &b);                 m5_dump_stats(0, 0);   /* block 1 */
    EVICT(); m5_reset_stats(0, 0); cpu_add(W, C, A, B, N);              m5_dump_stats(0, 0);   /* block 2 */
             m5_reset_stats(0, 0); cpu_add(W, C, A, B, N);              m5_dump_stats(0, 0);   /* block 3 */

    long bad = -1;
    if (xpose) {
        int64_t *xa = malloc(8 * N), *xb = malloc(8 * N), *xc = malloc(8 * N);
        uint64_t mask = W == 32 ? 0xFFFFFFFFull : (1ull << W) - 1;
        for (long i = 0; i < N; i++) { xa[i] = (int64_t)(rnd() & mask); xb[i] = (int64_t)(rnd() & mask); xc[i] = 0; }
        EVICT(); m5_reset_stats(0, 0);
        pud_load(&a, xa, (int)N); pud_load(&b, xb, (int)N); pud_add(&c, &a, &b); pud_store(&c, xc, (int)N);
        m5_dump_stats(0, 0);                                                                    /* block 4 */
        bad = 0; for (long i = 0; i < N; i++) if ((((uint64_t)xc[i] ^ (uint64_t)(xa[i] + xb[i])) & mask) != 0) bad++;
    }
    uint64_t cs = 0; for (size_t k = 0; k < bytes / 4; k++) cs += ((uint32_t *)C)[k];
    uint32_t ps = 0; for (int j = 0; j < W; j++) for (long k = 0; k < pw; k++) ps ^= c.pl[j][k];
    printf("elem: R=%d W=%d N=%ld  (stats blocks: 1=PUD add, 2=CPU cold, 3=CPU warm%s)\n", R, W, N, xpose ? ", 4=end-to-end incl. transposition" : "");
    printf("checksums: cpu %llu pud %u sink %llu\n", (unsigned long long)cs, ps, (unsigned long long)sink);
    if (xpose) printf("end-to-end check: mismatches %ld / %ld\n", bad, N);
    return 0; }
