/* pud_bank_test.c -- does PUD time stay flat when a plane spans 1..32 banks?
 * One 32-bit add per row count R = 1,2,4,8,16,32  (R*65,536 lanes).
 * stats.txt blocks 1..6 correspond to R = 1,2,4,8,16,32.   Give any argument to also run a correctness check at R=2.
 * Host self-test:  gcc -O2 -DHOST_SIM -std=c99 -w -o bank_host pud_bank_test.c && ./bank_host check */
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

int main(int argc, char **argv) {
    int Rs[6] = {1, 2, 4, 8, 16, 32};
    for (int k = 0; k < 6; k++) {
        PUD_R = Rs[k]; pud_init();
        pud_t a, b, d; pud_new(&a, 32); pud_new(&b, 32); pud_new(&d, 32);
        m5_reset_stats(0, 0);
        pud_add(&d, &a, &b);
        m5_dump_stats(0, 0);
        printf("R=%2d done (%d lanes)\n", Rs[k], Rs[k] * PUD_LANES);
    }
    if (argc > 1) {                                   /* correctness at R=2 */
        PUD_R = 2; pud_init(); int n = 2 * PUD_LANES;
        pud_t a, b, d; pud_new(&a, 16); pud_new(&b, 16); pud_new(&d, 16);
        int64_t *x = malloc(8 * n), *y = malloc(8 * n), *o = malloc(8 * n);
        uint64_t s = 88172645463325252ull;
        for (int i = 0; i < n; i++) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; x[i] = (int16_t)s; s ^= s << 13; s ^= s >> 7; s ^= s << 17; y[i] = (int16_t)s; }
        pud_load(&a, x, n); pud_load(&b, y, n); pud_add(&d, &a, &b); pud_store(&d, o, n);
        int bad = 0; for (int i = 0; i < n; i++) if (o[i] != (int16_t)(x[i] + y[i])) bad++;
        printf("R=2 correctness: mismatches %d / %d\n", bad, n);
    }
    return 0;
}
