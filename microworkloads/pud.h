/* pud.h -- two's-complement bit-plane arithmetic built ONLY from the row ops that
 * this gem5 really computes: rowop_and / rowop_or / rowop_not / rowop_xor.
 *
 * A number vector ("pud_t") is W bit-planes; plane j holds bit j of 65,536 lanes
 * (one 8 KB DRAM row).  Shifts are free: they just re-point planes (views).
 *
 * RULE: never use a left-shift view of X as an operand when the destination is X itself.
 * All rows must come from pud_alloc_row() so operands share a rank/bank. */
#ifndef PUD_H
#define PUD_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define PUD_ROW_BYTES 8192
#define PUD_LANES (PUD_ROW_BYTES * 8)
#define PUD_MAXW 64
#define PUD_ROWW (PUD_ROW_BYTES / 4)   /* uint32 words per row */
static int PUD_R = 1;           /* rows per bit-plane: 1..32, one per bank (set BEFORE pud_init) */

extern void rowop_and(void *d, void *s1, void *s2);
extern void rowop_or (void *d, void *s1, void *s2);
extern void rowop_xor(void *d, void *s1, void *s2);
extern void rowop_not(void *d, void *s);

#ifdef HOST_SIM
static uint32_t *pud_alloc_row(void) {
    void *p; if (posix_memalign(&p, PUD_ROW_BYTES, PUD_ROW_BYTES * PUD_R)) exit(1);
    memset(p, 0, PUD_ROW_BYTES * PUD_R); return (uint32_t *)p; }
#else
#include "mimdram.h"
/* Every row comes from ONE arena obtained by a single allocation call.  gem5 SE mode hands out
 * physical pages at brk/mmap time from a counter shared by all processes, so many small
 * allocations would interleave with a second process and break the same-bank layout.
 * Slots are ALIGNMENT bytes (one row per bank/rank), so row r of any two slots shares a bank. */
#ifndef PUD_MAX_SLOTS
#define PUD_MAX_SLOTS 1024            /* 1024 x 256 KB = 256 MB of address space */
#endif
static char *pud_arena; static int pud_slots_used;
static uint32_t *pud_alloc_row(void) {
    if (!pud_arena) { void *a; if (posix_memalign(&a, ALIGNMENT, (size_t)ALIGNMENT * PUD_MAX_SLOTS)) exit(1); pud_arena = (char *)a; }
    if (pud_slots_used >= PUD_MAX_SLOTS) { printf("pud: out of arena slots\n"); exit(1); }
    void *p = pud_arena + (size_t)ALIGNMENT * pud_slots_used++;
    memset(p, 0, PUD_ROW_BYTES * PUD_R); return (uint32_t *)p; }
#endif

typedef struct { uint32_t *pl[PUD_MAXW]; int w; } pud_t;

static uint32_t *PZ, *PT, *PC, *PTMP, *PC2, *PNB;   /* zero row + scratch rows */
static void pud_init(void) {
    PZ = pud_alloc_row(); PT = pud_alloc_row(); PC = pud_alloc_row();
    PTMP = pud_alloc_row(); PC2 = pud_alloc_row(); PNB = pud_alloc_row(); }

static void pud_new(pud_t *v, int w) { v->w = w; for (int j = 0; j < w; j++) v->pl[j] = pud_alloc_row(); }
/* arithmetic shift right by s (value / 2^s, floor): plane i <- plane min(i+s, w-1) */
static void pud_view_asr(pud_t *o, const pud_t *a, int s) {
    o->w = a->w; for (int i = 0; i < a->w; i++) o->pl[i] = a->pl[i + s < a->w ? i + s : a->w - 1]; }
/* shift left by s: plane i <- plane i-s, zeros shifted in */
static void pud_view_shl(pud_t *o, const pud_t *a, int s) {
    o->w = a->w; for (int i = 0; i < a->w; i++) o->pl[i] = i < s ? PZ : a->pl[i - s]; }

/* each plane op is applied to all PUD_R rows of the plane */
static void r_and(uint32_t *d, uint32_t *a, uint32_t *b) { for (int r = 0; r < PUD_R; r++) rowop_and(d + r*PUD_ROWW, a + r*PUD_ROWW, b + r*PUD_ROWW); }
static void r_or (uint32_t *d, uint32_t *a, uint32_t *b) { for (int r = 0; r < PUD_R; r++) rowop_or (d + r*PUD_ROWW, a + r*PUD_ROWW, b + r*PUD_ROWW); }
static void r_xor(uint32_t *d, uint32_t *a, uint32_t *b) { for (int r = 0; r < PUD_R; r++) rowop_xor(d + r*PUD_ROWW, a + r*PUD_ROWW, b + r*PUD_ROWW); }
static void r_not(uint32_t *d, uint32_t *a)              { for (int r = 0; r < PUD_R; r++) rowop_not(d + r*PUD_ROWW, a + r*PUD_ROWW); }
#define OP_AND(d,a,b) r_and(d,a,b)
#define OP_OR(d,a,b)  r_or(d,a,b)
#define OP_XOR(d,a,b) r_xor(d,a,b)
#define OP_NOT(d,a)   r_not(d,a)

/* d = a + b   (5 row ops per bit, fewer on the first and last bit) */
static void pud_add(pud_t *d, const pud_t *a, const pud_t *b) {
    int w = d->w;
    if (w == 1) { OP_XOR(d->pl[0], a->pl[0], b->pl[0]); return; }
    OP_AND(PC, a->pl[0], b->pl[0]);
    OP_XOR(d->pl[0], a->pl[0], b->pl[0]);
    for (int j = 1; j < w; j++) {
        OP_XOR(PT, a->pl[j], b->pl[j]);
        if (j < w - 1) { OP_AND(PTMP, a->pl[j], b->pl[j]); OP_AND(PC2, PT, PC); }
        OP_XOR(d->pl[j], PT, PC);
        if (j < w - 1) OP_OR(PC, PTMP, PC2);
    } }

/* d = a - b  (a + ~b + 1) */
static void pud_sub(pud_t *d, const pud_t *a, const pud_t *b) {
    int w = d->w;
    OP_NOT(PNB, b->pl[0]);
    OP_OR(PC, a->pl[0], PNB);          /* carry out of bit 0 with carry-in 1 */
    OP_XOR(PT, a->pl[0], PNB);
    OP_NOT(d->pl[0], PT);
    for (int j = 1; j < w; j++) {
        OP_NOT(PNB, b->pl[j]);
        OP_XOR(PT, a->pl[j], PNB);
        if (j < w - 1) { OP_AND(PTMP, a->pl[j], PNB); OP_AND(PC2, PT, PC); }
        OP_XOR(d->pl[j], PT, PC);
        if (j < w - 1) OP_OR(PC, PTMP, PC2);
    } }

static void pud_copy(pud_t *d, const pud_t *a) { for (int j = 0; j < d->w; j++) OP_OR(d->pl[j], a->pl[j], PZ); }

/* ---- CPU-side helpers (outside the region of interest) ---- */
static void pud_load(pud_t *v, const int64_t *x, int n) {
    for (int j = 0; j < v->w; j++) memset(v->pl[j], 0, PUD_ROW_BYTES * PUD_R);
    for (int i = 0; i < n; i++) for (int j = 0; j < v->w; j++)
        if (((uint64_t)x[i] >> j) & 1) v->pl[j][i >> 5] |= 1u << (i & 31); }
static void pud_store(const pud_t *v, int64_t *x, int n) {
    for (int i = 0; i < n; i++) { uint64_t u = 0;
        for (int j = 0; j < v->w; j++) u |= (uint64_t)((v->pl[j][i >> 5] >> (i & 31)) & 1u) << j;
        if (v->w < 64 && ((u >> (v->w - 1)) & 1)) u |= ~0ull << v->w;   /* sign-extend */
        x[i] = (int64_t)u; } }
#endif
