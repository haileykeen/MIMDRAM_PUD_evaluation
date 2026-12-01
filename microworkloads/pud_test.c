/* pud_test.c -- tests pud.h, and times one 32-bit PUD add against a CPU add.
 * Host self-test (no gem5):  gcc -O2 -DHOST_SIM -std=c99 -o pud_host pud_test.c && ./pud_host
 * gem5 build: see instructions (needs mimdram.h, m5op_x86.S, rowop.S, rowop2.S).
 * Stats blocks in stats.txt:  1 = PUD 32-bit add,  2 = CPU 32-bit add. */
#define _POSIX_C_SOURCE 200112L
#include "pud.h"
#ifndef HOST_SIM
#include <m5op.h>
#else
#include <inttypes.h>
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

static uint64_t s = 88172645463325252ull;
static uint64_t xr(void) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
static int64_t wrap(int64_t v, int w) { uint64_t m = (w == 64) ? ~0ull : ((1ull << w) - 1); uint64_t u = (uint64_t)v & m;
    if (w < 64 && ((u >> (w - 1)) & 1)) u |= ~m; return (int64_t)u; }

static int bad_total = 0;
static void check(const char *name, const int64_t *got, const int64_t *exp) {
    int bad = 0; for (int i = 0; i < PUD_LANES; i++) if (got[i] != exp[i]) { if (bad < 3) printf("  %s lane %d got %lld exp %lld\n", name, i, (long long)got[i], (long long)exp[i]); bad++; }
    printf("%-22s mismatches %d / %d\n", name, bad, PUD_LANES); bad_total += bad; }

static int64_t xa[PUD_LANES], xb[PUD_LANES], xo[PUD_LANES], ex[PUD_LANES];
static uint32_t ca[PUD_LANES], cb[PUD_LANES], cc[PUD_LANES];

static void run_tests(int w) {
    pud_t a, b, d, bv; pud_new(&a, w); pud_new(&b, w); pud_new(&d, w);
    for (int i = 0; i < PUD_LANES; i++) { xa[i] = wrap((int64_t)xr(), w); xb[i] = wrap((int64_t)xr(), w); }
    pud_load(&a, xa, PUD_LANES); pud_load(&b, xb, PUD_LANES);
    printf("--- width %d ---\n", w);
    pud_add(&d, &a, &b); pud_store(&d, xo, PUD_LANES);
    for (int i = 0; i < PUD_LANES; i++) ex[i] = wrap(xa[i] + xb[i], w); check("add", xo, ex);
    pud_sub(&d, &a, &b); pud_store(&d, xo, PUD_LANES);
    for (int i = 0; i < PUD_LANES; i++) ex[i] = wrap(xa[i] - xb[i], w); check("sub", xo, ex);
    pud_view_asr(&bv, &b, 5); pud_add(&d, &a, &bv); pud_store(&d, xo, PUD_LANES);
    for (int i = 0; i < PUD_LANES; i++) ex[i] = wrap(xa[i] + (xb[i] >> 5), w); check("a + (b>>5)", xo, ex);
    pud_view_asr(&bv, &b, 3); pud_sub(&d, &a, &bv); pud_store(&d, xo, PUD_LANES);
    for (int i = 0; i < PUD_LANES; i++) ex[i] = wrap(xa[i] - (xb[i] >> 3), w); check("a - (b>>3)", xo, ex);
    pud_view_shl(&bv, &b, 2); pud_add(&d, &a, &bv); pud_store(&d, xo, PUD_LANES);
    for (int i = 0; i < PUD_LANES; i++) ex[i] = wrap(xa[i] + (xb[i] * 4), w); check("a + (b<<2)", xo, ex);
    pud_add(&a, &a, &b); pud_store(&a, xo, PUD_LANES);                       /* in-place */
    for (int i = 0; i < PUD_LANES; i++) ex[i] = wrap(xa[i] + xb[i], w); check("a += b (in place)", xo, ex);
}

int main(void) {
    pud_init();
    /* ---- timing: one 32-bit add, PUD vs CPU, 65,536 lanes ---- */
    pud_t a, b, d; pud_new(&a, 32); pud_new(&b, 32); pud_new(&d, 32);
    for (int i = 0; i < PUD_LANES; i++) { xa[i] = (int32_t)xr(); xb[i] = (int32_t)xr(); ca[i] = (uint32_t)xa[i]; cb[i] = (uint32_t)xb[i]; }
    pud_load(&a, xa, PUD_LANES); pud_load(&b, xb, PUD_LANES);
    m5_reset_stats(0, 0);
    pud_add(&d, &a, &b);
    m5_dump_stats(0, 0);
    m5_reset_stats(0, 0);
    for (int i = 0; i < PUD_LANES; i++) cc[i] = ca[i] + cb[i];
    m5_dump_stats(0, 0);
    uint32_t chk = 0; for (int i = 0; i < PUD_LANES; i++) chk += cc[i];
    printf("cpu checksum %u\n", chk);
    /* ---- correctness ---- */
    run_tests(16); run_tests(32);
    printf(bad_total ? "FAIL\n" : "ALL PASS\n");
    return bad_total != 0;
}
