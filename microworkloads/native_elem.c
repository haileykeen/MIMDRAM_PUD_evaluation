/* native_elem.c -- native-hardware baseline for the elementwise add of elem.c (c = a + b, unsigned W bits, N = R x 65536).
 * Two kernels: (1) plain loop left to the compiler, (2) explicit AVX2 intrinsics (only if built with -mavx2).
 * warm = best of many repeats with data resident in cache; cold = after streaming a 1 GB buffer (median of 5).
 * Prints, for sizes where gem5 PUD data exist (Section 3.5), the ratio  gem5-simulated PUD time / native CPU time.
 * Build: gcc -O3 -mavx2 -std=gnu99 -o native_elem native_elem.c   Run pinned: taskset -c 2 ./native_elem */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#ifdef __AVX2__
#include <immintrin.h>
#endif
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e6 + t.tv_nsec * 1e-3; }  /* microseconds */
#define DEF(T) static void add_##T(T *restrict c, const T *restrict a, const T *restrict b, long n) { for (long i = 0; i < n; i++) c[i] = (T)(a[i] + b[i]); }
DEF(uint8_t) DEF(uint16_t) DEF(uint32_t)
static void add_plain(int W, void *c, void *a, void *b, long n) { if (W == 8) add_uint8_t(c, a, b, n); else if (W == 16) add_uint16_t(c, a, b, n); else add_uint32_t(c, a, b, n); }
#ifdef __AVX2__
static void add_avx2(int W, void *c, void *a, void *b, long n) {
    long bytes = n * (W / 8), i = 0;
    for (; i + 32 <= bytes; i += 32) {
        __m256i x = _mm256_loadu_si256((const __m256i *)((char *)a + i)), y = _mm256_loadu_si256((const __m256i *)((char *)b + i)), z;
        z = W == 8 ? _mm256_add_epi8(x, y) : W == 16 ? _mm256_add_epi16(x, y) : _mm256_add_epi32(x, y);
        _mm256_storeu_si256((__m256i *)((char *)c + i), z); }
}
#endif
/* gem5 PUD times from Section 3.5 (microseconds), index by log2(R) at W=32; W=8,16 only at R=32 */
static double pud_us(int R, int W) {
    if (R == 32 && W == 8) return 266.7;
    if (R == 32 && W == 16) return 568.7;
    if (W != 32) return 0;
    switch (R) { case 1: return 43.4; case 2: return 77.6; case 4: return 152.0; case 8: return 300.0; case 16: return 601.1; case 32: return 1174.0; }
    return 0; }
static int cmp(const void *x, const void *y) { double a = *(double *)x, b = *(double *)y; return a < b ? -1 : a > b; }
static uint32_t rs = 2463534242u;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
int main(void) {
    size_t EV = 1ull << 30; uint64_t *ev = malloc(EV); memset(ev, 1, EV); volatile uint64_t sink = 0;
    printf("kernel  R    W        N | warm_us  ns/elem  GB/s | cold_us  ns/elem  GB/s | gem5 PUD us | PUD/native(warm) PUD/native(cold)   [ratio > 1 means the simulated PUD is SLOWER]\n");
    int Rs[] = {1, 2, 4, 8, 16, 32, 1024}, Ws[] = {32, 16, 8};
    for (int k = 0; k < 2; k++) {
#ifndef __AVX2__
        if (k == 1) break;
#endif
        for (int wi = 0; wi < 3; wi++) for (int ri = 0; ri < 7; ri++) {
            int W = Ws[wi], R = Rs[ri]; long N = (long)R * 65536; size_t bytes = (size_t)N * (W / 8);
            if (W != 32 && R != 32 && R != 1024) continue;
            void *A, *B, *C; if (posix_memalign(&A, 64, bytes) || posix_memalign(&B, 64, bytes) || posix_memalign(&C, 64, bytes)) return 1;
            for (size_t i = 0; i < bytes / 4; i++) { ((uint32_t *)A)[i] = rnd(); ((uint32_t *)B)[i] = rnd(); ((uint32_t *)C)[i] = 0; }
            void (*f)(int, void *, void *, void *, long) = add_plain;
#ifdef __AVX2__
            if (k == 1) f = add_avx2;
#endif
            f(W, C, A, B, N);
            int reps = R >= 1024 ? 5 : 200; double best = 1e18;
            for (int r = 0; r < reps; r++) { double t0 = now(); f(W, C, A, B, N); double t = now() - t0; if (t < best) best = t; }
            double cs[5];
            for (int r = 0; r < 5; r++) { uint64_t s = 0; for (size_t i = 0; i < EV / 8; i += 8) s += ev[i]; sink += s; double t0 = now(); f(W, C, A, B, N); cs[r] = now() - t0; }
            qsort(cs, 5, sizeof(double), cmp); double cold = cs[2];
            double gb = 3.0 * bytes / 1e3;   /* MB moved -> GB/s = bytes / (us*1e3) */
            double p = pud_us(R, W);
            printf("%-6s %4d %4d %8ld | %8.1f %8.3f %5.1f | %8.1f %8.3f %5.1f |", k ? "avx2" : "plain", R, W, N, best, best * 1e3 / N, gb / best, cold, cold * 1e3 / N, gb / cold);
            if (p > 0) printf(" %9.1f | %8.2fx %8.2fx\n", p, p / best, p / cold); else printf("         -- |       --       --\n");
            uint32_t chk = 0; for (size_t i = 0; i < bytes / 4; i += 4097) chk += ((uint32_t *)C)[i];
            if (chk == 0xdeadbeef) puts("!");
            free(A); free(B); free(C);
        }
    }
    return (int)(sink == 42);
}
