/* hotspot_ref.c  --  HotSpot reference + fixed-point precision study.
 * Native program (no gem5).  Build:  gcc -O2 -o hotspot_ref hotspot_ref.c -lm
 * Run:  ./hotspot_ref [grid_side=64] [iterations=100]
 * Same math as Rodinia hotspot_openmp.cpp (edges = replicate padding), square cells.
 * Input data is synthetic (deterministic): temp in [320,345] K, power in [0,0.1] W/cell. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <stdint.h>

#define AMB 80.0
static uint32_t rs = 12345u;
static double rnd01(void) { rs = rs * 1664525u + 1013904223u; return (rs >> 8) / 16777216.0; }

static void coeffs(int n, double *Cap_1, double *a, double *c) {
    double t_chip = 0.0005, chip = 0.016, g = chip / n;
    double Cap = 0.5 * 1.75e6 * t_chip * g * g;
    double Rx = g / (2.0 * 100 * t_chip * g), Rz = t_chip / (100 * g * g);
    double max_slope = 3.0e6 / (0.5 * t_chip * 1.75e6);
    double step = 0.001 / max_slope / 1000.0;
    *Cap_1 = step / Cap; *a = *Cap_1 / Rx; *c = *Cap_1 / Rz;
}
#define CL(v, hi) ((v) < 0 ? 0 : ((v) > (hi) ? (hi) : (v)))

/* ---- floating-point reference (T = float like Rodinia, or double) ---- */
#define DEF_REF(NAME, T) \
static void NAME(T *t, const T *p, int n, int iters) { \
    double Cap_1, a, c; coeffs(n, &Cap_1, &a, &c); \
    T *r = malloc(sizeof(T) * n * n); \
    for (int it = 0; it < iters; it++) { \
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) { \
            T T0 = t[y*n+x], N = t[CL(y-1,n-1)*n+x], S = t[CL(y+1,n-1)*n+x]; \
            T E = t[y*n+CL(x+1,n-1)], W = t[y*n+CL(x-1,n-1)]; \
            T d = (T)Cap_1 * (p[y*n+x] + (N+S-2*T0) * (T)(a/Cap_1) + (E+W-2*T0) * (T)(a/Cap_1) + ((T)AMB-T0) * (T)(c/Cap_1)); \
            r[y*n+x] = T0 + d; } \
        for (int i = 0; i < n*n; i++) t[i] = r[i]; } \
    free(r); }
DEF_REF(ref_double, double)
DEF_REF(ref_float, float)

/* ---- fixed-point model: delta = sum(+-(X>>s)) , X = N+S+E+W-4T ---- */
typedef struct { int n, sh[8], sg[8]; } terms;
static terms quant(double coef, int K) {
    terms t = {0}; double r = coef;
    for (int k = 0; k < K && r != 0; k++) {
        int e = (int)lround(log2(fabs(r)));
        t.sh[t.n] = -e; t.sg[t.n] = r > 0 ? 1 : -1;
        r -= t.sg[t.n] * ldexp(1.0, e); t.n++; }
    return t; }
static int64_t apply(const terms *t, int64_t x) {
    int64_t acc = 0;
    for (int k = 0; k < t->n; k++) { int64_t v = t->sh[k] >= 62 ? (x < 0 ? -1 : 0) : (x >> t->sh[k]); acc += t->sg[k] * v; }
    return acc; }

static double fixed_run(const double *t0, const double *p, int n, int iters, int F, int K, int *overflow, double *out) {
    double Cap_1, a, c; coeffs(n, &Cap_1, &a, &c);
    terms A = quant(a, K), Cn = quant(-c, K);
    int64_t *t = malloc(8*n*n), *q = malloc(8*n*n), *r = malloc(8*n*n);
    for (int i = 0; i < n*n; i++) { t[i] = llround(t0[i] * ldexp(1.0, F));
        q[i] = llround((Cap_1 * p[i] + c * AMB) * ldexp(1.0, F)); }
    int64_t lim = (int64_t)1 << (F + 11); *overflow = 0;   /* W = F+12 signed bits */
    for (int it = 0; it < iters; it++) {
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
            int64_t T0 = t[y*n+x];
            int64_t X = t[CL(y-1,n-1)*n+x] + t[CL(y+1,n-1)*n+x] + t[y*n+CL(x+1,n-1)] + t[y*n+CL(x-1,n-1)] - 4*T0;
            int64_t v = T0 + apply(&A, X) + apply(&Cn, T0) + q[y*n+x];
            if (llabs(X) >= lim || llabs(v) >= lim) *overflow = 1;
            r[y*n+x] = v; }
        for (int i = 0; i < n*n; i++) t[i] = r[i]; }
    double m = 0; for (int i = 0; i < n*n; i++) { out[i] = t[i] / ldexp(1.0, F); }
    free(t); free(q); free(r); return m; }

int main(int argc, char **argv) {
    int n = argc > 1 ? atoi(argv[1]) : 64, iters = argc > 2 ? atoi(argv[2]) : 100;
    int N2 = n * n;
    double *t0 = malloc(8*N2), *p = malloc(8*N2), *gd = malloc(8*N2), *out = malloc(8*N2);
    float *tf = malloc(4*N2), *pf = malloc(4*N2);
    for (int i = 0; i < N2; i++) { t0[i] = 320.0 + 25.0 * rnd01(); p[i] = 0.1 * rnd01(); tf[i] = (float)t0[i]; pf[i] = (float)p[i]; gd[i] = t0[i]; }
    ref_double(gd, p, n, iters); ref_float(tf, pf, n, iters);
    double c1, a, c; coeffs(n, &c1, &a, &c);
    double mx = 0, move = 0;
    for (int i = 0; i < N2; i++) { mx = fmax(mx, fabs(tf[i] - gd[i])); move = fmax(move, fabs(gd[i] - t0[i])); }
    printf("grid %dx%d, %d iterations.  coefficients: Cap_1=%.4g  a=%.4g  c=%.4g\n", n, n, iters, c1, a, c);
    printf("largest temperature change over the run (double golden): %.3e K\n", move);
    printf("Rodinia-style float32 vs double golden: max error %.3e K\n\n", mx);
    printf("fixed point: width W=F+12 bits; K = shift-add terms per coefficient\n");
    printf("  F   W  K | max err vs double (K) | overflow\n");
    for (int F = 16; F <= 28; F += 4) for (int K = 1; K <= 3; K++) {
        int ov; fixed_run(t0, p, n, iters, F, K, &ov, out);
        double e = 0; for (int i = 0; i < N2; i++) e = fmax(e, fabs(out[i] - gd[i]));
        printf(" %2d  %2d  %d | %.3e            | %s\n", F, F + 12, K, e, ov ? "YES" : "no"); }
    return 0; }
