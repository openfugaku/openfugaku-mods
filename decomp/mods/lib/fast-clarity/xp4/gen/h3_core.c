/* h3_core.c: see h3_core.h.  h3_tables once; then per shot h3_begin, h3_chunk for tile rows 0..71 in any pieces (every piece by one core, with a lane of its own), h3_end. */
#include "h3_core.h"
#ifndef NOINL
#define NOINL __attribute__((noinline))
#endif
#ifdef SMALL                            /* camera: done once, may be slow */
#define ONCE SMALL
#else
#define ONCE
#endif

/* ---- what never changes */
ONCE static void cubic(u32 f, u16 *w) {      /* shrink_law.weights: outer two are never above 0, kept as their size */
    u32 f2 = f * f >> 12, f3 = f2 * f >> 12, a1 = 3u * f >> 2, a2 = 3u * f2 >> 2, a3 = 3u * f3 >> 2, b2 = 3u * f2 >> 1, b3 = 5u * f3 >> 2;
    w[0] = (u16)(a1 + a3 - 2u * a2); w[1] = (u16)(4096u + b3 - b2 - a2); w[2] = (u16)(b2 + a1 - b3); w[3] = (u16)(a2 - a3);
}
static u32 place(u32 i, u32 n, u32 step, u32 c8) {               /* shrink_law.positions, in 1/4096 of a group */
    u32 k = 2u * i;
    return k >= n - 1u ? c8 * 512u + ((k - (n - 1u)) * step >> 1) : c8 * 512u - (((n - 1u) - k) * step >> 1);
}
ONCE static void third(u32 n, u32 c8, u32 groups, u32 written, u16 (*w)[4], u8 (*g)[4]) {      /* step 4096; behind the last sample the way goes on, at most to the last group */
    u32 i, k;
    for (i = 0; i < written; i++) {
        i32 p = i < n ? (i32)place(i, n, 4096u, c8) : (i32)(place(n - 1u, n, 4096u, c8) + 4096u * (i - n + 1u));
        p = p < 0 ? 0 : p > (i32)(groups - 1u) * 4096 ? (i32)(groups - 1u) * 4096 : p;
        cubic((u32)p & 4095u, w[i]);
        for (k = 0; k < 4u; k++) { i32 q = (p >> 12) + (i32)k - 1; g[i][k] = (u8)(q < 0 ? 0 : q > (i32)groups - 1 ? (i32)groups - 1 : q); }
    }
}
static u32 spread(u32 b) { b &= 255u; b = (b | b << 12) & 0x000F000Fu; b = (b | b << 6) & 0x03030303u; return (b | b << 3) & 0x11111111u; }
static u32 d_at(const struct h3_tab *t, u32 q, u32 odd) {         /* the pattern's step q: low two bits for the even sample, high two for the odd one */
    return (u32)((const u8 *)t->d1)[q >> 1] >> (4u * (q & 1u) + 2u * odd) & 3u;
}
ONCE void h3_tables(struct h3_tab *t) {
    static const u32 seed[4] = {H3_SEEDS};                       /* the shift register at 474224 (low bit of even samples), 110788 (high), 636736 (low bit of odd ones), 0 (high) */
    static const u8 taps[5] = {34, 27, 14, 5, 1};
    u32 h[4][20], i, k, n, q, x;
    i32 j;
    for (i = 0; i < BW; i++) cubic(place(i, BW, 8196u, 6652u) & 4095u, t->wx1[i]);
    for (i = 0; i < BH; i++) cubic(place(i, BH, 8199u, 4604u) & 4095u, t->wy1[i]);
    for (i = 0; i < TW; i++) cubic(place(i, TW, 8231u, 828u) & 4095u, t->wx2[i]);
    for (i = 0; i < TH; i++) cubic(place(i, TH, 8249u, 572u) & 4095u, t->wy2[i]);
    third(26u, 95u, 26u, OW, t->wx3, t->gx3);
    third(18u, 63u, 18u, OH, t->wy3, t->gy3);
    for (k = 0; k < 8u; k++) {          /* linear between the nodes, then 9 taps: clst_b_model.weights(8) */
        for (i = 0; i < 4u; i++) t->vp[k][i] = 0;
        for (j = -4; j <= 4; j++) {
            i32 s = (i32)k + j, c = s < 0 ? 0 : s < 8 ? 1 : 2;
            u32 f = (u32)(s + 8) & 7u, w = taps[j < 0 ? -j : j];
            t->vp[k][c] = (u16)(t->vp[k][c] + w * (8u - f));
            if (f) t->vp[k][c + 1] = (u16)(t->vp[k][c + 1] + w * f);
        }
    }
    for (k = 0; k < 4u; k++) for (i = 0; i < 4u; i++) t->up[k][i] = (u32)t->vp[(k & 1u) + 4u * (k >> 1)][i] | (u32)t->vp[(k & 1u) + 4u * (k >> 1) + 2u][i] << 16;
    for (k = 0; k < 4u; k++) {          /* 640 bits one by one; from there on whole words: s(q + 640) = s(q + 544) ^ s(q + 480) ^ s(q + 352) ^ s(q) */
        u32 s = seed[k];
        for (n = 0; n < 20u; n++) {
            for (x = i = 0; i < 32u; i++) { x |= (s & 1u) << i; s = s >> 1 | ((s >> 17 ^ s >> 15 ^ s >> 11 ^ s) & 1u) << 19; }
            h[k][n] = x;
        }
    }
    for (n = 0; n < 13u * BH; n++) {
        u32 *d = (u32 *)((u8 *)t->d1 + 16u * n), i0 = n % 20u, w[4];
        for (k = 0; k < 4u; k++) {
            w[k] = h[k][i0];
            h[k][i0] = h[k][(i0 + 17u) % 20u] ^ h[k][(i0 + 15u) % 20u] ^ h[k][(i0 + 11u) % 20u] ^ h[k][i0];
        }
        for (i = 0; i < 4u; i++) d[i] = spread(w[0] >> 8u * i) | spread(w[1] >> 8u * i) << 1 | spread(w[2] >> 8u * i) << 2 | spread(w[3] >> 8u * i) << 3;
    }
    for (i = 0; i < TH; i++) for (k = 0; k < TW; k++) { q = k < 64u ? 32u * i + (k >> 1) : 32u * TH + 20u * i + ((k - 64u) >> 1); t->d2[i][k] = (u8)d_at(t, q, k & 1u); }
    for (i = 0; i < OH; i++) for (k = 0; k < OW; k++) t->d3[i][k] = (u8)d_at(t, 16u * i + (k >> 1), k & 1u);
    t->ready = 1;
}

/* four groups, 10 bits each, x four weights: every product cut to 1/64 towards zero, the sum rounded, 0..1023 */
static inline u32 cut4(u32 a, u32 b, u32 c, u32 d, const u16 *w) {
    return usat10_6((i32)((b * w[1] >> 6) + (c * w[2] >> 6) + 32u - (a * w[0] >> 6) - (d * w[3] >> 6)));
}
static inline u32 mid(u32 a, u32 b) { return (a + b + 1u) >> 1; }
static inline u32 out8(u32 v, u32 r) { v = (v + r) >> 2; return v > 255u ? 255u : v; }
static inline u32 flags(u32 t) { return (t - (t >> 7)) | t; }     /* 0x80 -> 0xFF in every byte */

/* ---- range of E4 in every tile */
typedef u32 __attribute__((aligned(1))) u32u;
static void ends(u8 *lo, u8 *hi, const u8 *la, const u8 *lb, const u8 *ha, const u8 *hb) {      /* one row: smaller of la, lb; larger of ha, hb */
    u32 i;
    for (i = 0; i < TW; i += 4u) {
        u32 a = *(const u32u *)(la + i), b = *(const u32u *)(lb + i), m = flags(uhadd8(a, ~b) & TOP);
        *(u32 *)(void *)(lo + i) = a ^ ((a ^ b) & m);
        a = *(const u32u *)(ha + i); b = *(const u32u *)(hb + i); m = flags(uhadd8(a, ~b) & TOP);
        *(u32 *)(void *)(hi + i) = b ^ ((a ^ b) & m);
    }
}
NOINL void h3_begin(struct h3_job *j, struct h3_lane *l) {        /* the lane is only borrowed for its room */
    /* w: row r of nodes, six across (c - 2 .. c + 3) and rows r, r + 1 in one: ring of 6;  n: two across (c, c + 1), ring of 2 */
    u8 (*wl)[TW] = (u8 (*)[TW])l->r, (*wh)[TW] = wl + 6, (*nl)[TW] = wh + 6, (*nh)[TW] = nl + 2, *p = nh[2], *s = p + TW + 8u, *t = s + TW, *u = t + TW, *v = u + TW;
    u32 r, c, k;
    for (r = 0; r < TH; r++) {
        const u32 *m = (const u32 *)(const void *)(j->m + r * 208u);
        u16 *q = (u16 *)(void *)(p + 4);
        u8 *L, *H;
        for (c = 0; c < TW / 2u; c++) q[c] = (u16)m[c];
        for (c = 0; c < 4u; c++) { p[c] = p[4]; p[TW + 4u + c] = p[TW + 3u]; }
        ends(nl[r & 1u], nh[r & 1u], p + 4, p + 5, p + 4, p + 5); /* c, c+1 */
        ends(s, t, p + 2, p + 3, p + 2, p + 3);                   /* c-2, c-1 */
        ends(s, t, s, nl[r & 1u], t, nh[r & 1u]);
        ends(u, v, p + 6, p + 7, p + 6, p + 7);                   /* c+2, c+3 */
        L = wl[r % 6u]; H = wh[r % 6u];
        ends(L, H, s, u, t, v);
        if (r) {                        /* row r - 1 becomes r - 1 and r */
            u8 *a = wl[(r + 5u) % 6u], *b = wh[(r + 5u) % 6u];
            ends(a, b, a, L, b, H);
            ends(j->lo[r - 1u], j->hi[r - 1u], nl[0], nl[1], nh[0], nh[1]);
        }
        if (r == TH - 1u) ends(j->lo[r], j->hi[r], nl[r & 1u], nl[r & 1u], nh[r & 1u], nh[r & 1u]);
        for (c = r < 3u ? 0 : r - 3u; c < (r == TH - 1u ? TH : r < 3u ? 0 : r - 2u); c++) {        /* tile rows whose last row of nodes is this one: rows c - 2 .. c + 3 */
            u32 a = c < 2u ? 0 : c - 2u, e = c + 2u > TH - 2u ? TH - 2u : c + 2u;
            ends(s, t, wl[a % 6u], wl[c < TH - 1u ? c % 6u : e % 6u], wh[a % 6u], wh[c < TH - 1u ? c % 6u : e % 6u]);
            ends(s, t, s, wl[e % 6u], t, wh[e % 6u]);
            for (k = 0; k < TW; k++) {
                u32 x = j->lo[c][k], y = j->hi[c][k];
                x -= (148u * (x - s[k]) + 1023u) >> 10; y += (148u * (t[k] - y) + 1023u) >> 10;
                j->lo[c][k] = (u8)(x < 3u ? 0 : x - 3u); j->hi[c][k] = (u8)(y > 252u ? 255u : y + 3u);
            }
        }
    }
    j->bad1 = 0; j->first1 = ~0u;
}

/* ---- blocks */
/* x >= n, for four bytes: the top bits of uhadd8(x, 256 - n), n = 1..255 */
static inline void clear_at(u32 *t, u32 lo, u32 hi, u32 thr) {    /* mask 0 for sure: smallest >= hi - thr (t[0], t[1]) and 255 - largest >= 255 - thr - lo (t[2], t[3]) */
    if (hi <= thr) { t[0] = 0; t[1] = TOP; } else { t[0] = (256u + thr - hi) * X4; t[1] = 0; }
    if (lo >= 255u - thr) { t[2] = 0; t[3] = TOP; } else { t[2] = (thr + 1u + lo) * X4; t[3] = 0; }
}
static inline void set_at(u32 *t, u32 lo, u32 hi, u32 thr) {      /* 255 for sure: smallest >= hi + thr + 1 (t[4]) or 255 - largest >= 256 + thr - lo (t[5]) */
    t[4] = hi <= 254u - thr ? (255u - thr - hi) * X4 : 0;
    t[5] = lo > thr ? (lo - thr) * X4 : 0;
}
static inline u32 all0(u32 mn, u32 mx, const u32 *t) { return (uhadd8(mn, t[0]) | t[1]) & (uhadd8(~mx, t[2]) | t[3]) & TOP; }
static inline u32 all1(u32 mn, u32 mx, const u32 *t) { return (uhadd8(mn, t[4]) | uhadd8(~mx, t[5])) & TOP; }

static inline u32 bits8(u32 a, u32 b) { return (a & TOP) * 0x00204081u >> 28 | (b & TOP) * 0x00204081u >> 28 << 4; }        /* the eight top bits, first byte lowest */
NOINL static void tile_row(struct h3_job *j, struct h3_lane *l, u32 r) {
    const u8 *row = j->mmt ? j->mmt + r * MM_PITCH : 0;
    struct tile *o = l->o_t;
    const u32 thr = THR_OF(j);
    u32 t;
    l->tile_row = r;
    for (t = 0; t < TW; t++) {
        u32 lo = j->lo[r][t], hi = j->hi[r][t];
        if (!OPT(j, O_TILE)) { lo = 0; hi = 255; }
        clear_at(o->th, lo, hi, thr);
        if (row && OPT(j, O_TILE)) {
            const u32 *mn = MM_WMIN(row, t), *mx = MM_WMAX(row, t);
            if ((all0(mn[0], mx[0], o->th) & all0(mn[1], mx[1], o->th)) == TOP) { l->gz[t] = 0; l->gf[t] = 255; continue; }
            set_at(o->th, lo, hi, thr);
            if ((all1(mn[0], mx[0], o->th) & all1(mn[1], mx[1], o->th)) == TOP) { l->gz[t] = 255; l->gf[t] = 0; continue; }
        } else set_at(o->th, lo, hi, thr);
        o->t = t;
        o++;
    }
    l->n_t = (u32)(o - l->o_t);
    l->c_tiles += l->n_t;
}

static inline u32 least(u32 v) {        /* smallest of four bytes */
    u32 a = v & 255u, b = v >> 8 & 255u, c = v >> 16 & 255u, d = v >> 24;
    if (b < a) a = b;
    if (c < a) a = c;
    return d < a ? d : a;
}
NOINL static void nodes(struct h3_job *j, struct h3_lane *l, const u8 *const *row, u32 *g) {      /* the blocks on the list against their own nodes; what stays open stays on it.  row: the small E4's rows y-1 .. y+2 */
    const struct open *o = l->o, *oe = o + l->n;
    struct open *d = l->o;
    const u8 *r0 = row[0], *r1 = row[1], *r2 = row[2], *r3 = row[3];
    const u32 thr = THR_OF(j);
    l->c_blocks += l->n;
    for (; o < oe; o++) {
        u32 x = o->x, mn = o->mn, mx = o->mx, p0, p1, p2, p3, lo, hi, a, b, c, m, n;
        /* p: nodes x-1 .. x+2 of the four rows, Y0 Y1 Cb Cr there; beyond the edge the last one again */
        if (x - 1u < BW - 3u) {
            if (x & 1u) {
#define GET(r) (*(const u16 *)(const void *)((r) + 2u * x - 2u) | (u32)*(const u16 *)(const void *)((r) + 2u * x + 2u) << 16)
                p0 = GET(r0); p1 = GET(r1); p2 = GET(r2); p3 = GET(r3);
#undef GET
            } else {
#define GET(r) ((u32)(r)[2u * x - 3u] | (u32)*(const u16 *)(const void *)((r) + 2u * x) << 8 | (u32)(r)[2u * x + 4u] << 24)
                p0 = GET(r0); p1 = GET(r1); p2 = GET(r2); p3 = GET(r3);
#undef GET
            }
        } else {
#define GET(r) (!x ? (u32)(r)[0] | (u32)(r)[0] << 8 | (u32)(r)[1] << 16 | (u32)(r)[4] << 24 : x == BW - 1u ? (u32)(r)[1660] | (u32)(r)[1661] * 0x01010100u : (u32)(r)[1657] | (u32)(r)[1660] << 8 | (u32)(r)[1661] * 0x01010000u)
            p0 = GET(r0); p1 = GET(r1); p2 = GET(r2); p3 = GET(r3);
#undef GET
        }
        m = flags(uhadd8(p1, ~p2) & TOP); c = (p1 ^ p2) & m; a = p1 ^ c; b = p2 ^ c;            /* a, b: smaller, larger of the two inner rows */
        m = flags(uhadd8(p0, ~p3) & TOP); c = (p0 ^ p3) & m; m = p0 ^ c; n = p3 ^ c;            /* m, n: of the outer rows */
        c = flags(uhadd8(a, ~m) & TOP); m = a ^ ((a ^ m) & c);
        c = flags(uhadd8(n, ~b) & TOP); n = b ^ ((b ^ n) & c);
        m = least(m); n = 255u - least(~n);                      /* all 16 nodes */
        lo = a >> 8 & 255u; c = a >> 16 & 255u; if (c < lo) lo = c;             /* the inner 2 x 2 */
        hi = b >> 8 & 255u; c = b >> 16 & 255u; if (c > hi) hi = c;
        if (OPT(j, O_NODES)) {
            if (lo - m > 6u) lo -= 2u * ((74u * (lo - m) + 512u) >> 10);
            if (n - hi > 6u) hi += 2u * ((74u * (n - hi) + 512u) >> 10);
            if (mx <= lo + thr && mn + thr >= hi) { l->gz[x >> 3] &= (u8)~(1u << (x & 7u)); continue; }       /* all zero, as block_row left it */
            if (mn > hi + thr || mx + thr < lo) { l->gf[x >> 3] &= (u8)~(1u << (x & 7u)); g[2u * x] = g[2u * x + 1u] = FOURS; continue; }
        } else { lo = m; hi = n; }
        d->x = (u16)x; d->mn = (u8)mn; d->mx = (u8)mx; d->lo = (u8)lo; d->hi = (u8)hi; d->all_lo = (u8)m; d->all_hi = (u8)n;
        d->p[0] = p0; d->p[1] = p1; d->p[2] = p2; d->p[3] = p3;
        d++;
    }
    l->n = (u32)(d - l->o);
    l->c_open += l->n;
}

/* ---- pixels of an open block.  flip: A and E4 upside down (255 - x), so that "A below E4" is "above" too */
NOINL static void open_wide(const struct h3_job *j, const struct open *o, const u8 *a, u32 *g) {        /* plain, for steep places */
    const struct h3_tab *t = j->t;
    const i32 thr = (i32)THR_OF(j);
    u32 h[4][8], i, k, y;
    for (i = 0; i < 4u; i++) for (k = 0; k < 8u; k++) h[i][k] = ((o->p[i] & 255u) * t->vp[k][0] + (o->p[i] >> 8 & 255u) * t->vp[k][1] + (o->p[i] >> 16 & 255u) * t->vp[k][2] + (o->p[i] >> 24) * t->vp[k][3] + 512u) >> 10;
    g[0] = g[1] = 0;
    for (y = 0; y < 8u; y++, a += j->a_pitch)
        for (k = 0; k < 8u; k++) {
            i32 d = (i32)a[4u * (k >> 1) + (k & 1u)] - (i32)((h[0][k] * t->vp[y][0] + h[1][k] * t->vp[y][1] + h[2][k] * t->vp[y][2] + h[3][k] * t->vp[y][3] + 512u) >> 10);
            g[y >> 2] += (u32)(d > thr || d < -thr) << (8u * (y & 3u) + (k & 4u));
        }
}
/* two phases at once, relative to the lowest node (0..63): at most 63 x 1024 + 512 in each half */
#define BOTH(w, a, b, c, d) (((w)[0] * (a) + (w)[1] * (b) + (w)[2] * (c) + (w)[3] * (d) + rnd) >> 10 & 0x003F003Fu)
NOINL static void near_across(const u32 (*w)[4], const u32 *p, u32 base, u32 flip, u32 (*h)[2]) {       /* w: weights of four of the eight columns */
    u32 rnd = (512u - flip) * 0x10001u, i;
    for (i = 0; i < 4u; i++) {
        u32 d = flip ? base * X4 - p[i] : p[i] - base * X4, a = d & 255u, b = d >> 8 & 255u, c = d >> 16 & 255u;
        d >>= 24;
        h[i][0] = BOTH(w[0], a, b, c, d); h[i][1] = BOTH(w[1], a, b, c, d);
    }
}
/* eight rows of a block: counts of the pixels that are at least `sure` (two words, struct h3_lane g); and which groups have pixels between `may` and `sure`: bit = row, + 8 for the right group */
#ifdef __arm__
#define ROW_ASM(g, n, inv, s8) \
    "ldm %0, {r4, r5, r6, r7}\n add %0, %0, %4\n bfi r4, r5, #16, #16\n bfi r6, r7, #16, #16\n" inv \
    "uhadd8 r5, r4, %5\n uhadd8 r4, r4, %6\n uhadd8 r7, r6, %5\n uhadd8 r6, r6, %6\n eor r5, r5, r4\n eor r7, r7, r6\n" \
    "tst r5, %7\n orrne %3, %3, #1 << " #n "\n tst r7, %7\n orrne %3, %3, #256 << " #n "\n and r4, r4, %7\n and r6, r6, %7\n" \
    "lsr r4, r4, #7\n orr r4, r4, r6, lsr #3\n mul r4, r4, %8\n lsr r4, r4, #24\n orr " g ", " g ", r4" s8 "\n"
#define EIGHT_ASM(inv) __asm__(ROW_ASM("%1", 0, inv, "") ROW_ASM("%1", 1, inv, ", lsl #8") ROW_ASM("%1", 2, inv, ", lsl #16") ROW_ASM("%1", 3, inv, ", lsl #24") \
    ROW_ASM("%2", 4, inv, "") ROW_ASM("%2", 5, inv, ", lsl #8") ROW_ASM("%2", 6, inv, ", lsl #16") ROW_ASM("%2", 7, inv, ", lsl #24") \
    : "+&r"(a), "+&r"(g0), "+&r"(g1), "+&r"(m) : "r"(pitch), "r"(may), "r"(sure), "r"(TOP), "r"(X4) : "r4", "r5", "r6", "r7", "cc", "memory")
#define EIGHT(flip, inv) NOINL static u32 eight_##flip(const u8 *a, u32 pitch, u32 may, u32 sure, u32 *q) { u32 g0 = 0, g1 = 0, m = 0; EIGHT_ASM(inv); q[0] = g0; q[1] = g1; return m; }
EIGHT(0, "")
EIGHT(1, "mvn r4, r4\n mvn r6, r6\n")
#else
static u32 eight(const u8 *a, u32 pitch, u32 may, u32 sure, u32 *q, u32 flip) {
    u32 m = 0, n, k;
    q[0] = q[1] = 0;
    for (n = 0; n < 8u; n++, a += pitch)
        for (k = 0; k < 2u; k++) {
            const u32 *w = (const u32 *)(const void *)a + 2u * k;
            u32 y = pair16(w[0], w[1]) ^ (0u - flip), s = uhadd8(y, sure) & TOP;
            if ((uhadd8(y, may) ^ s) & TOP) m |= 1u << (n + 8u * k);
            q[n >> 2] |= ((s >> 7) * X4 >> 24) << (8u * (n & 3u) + 4u * k);
        }
    return m;
}
#define eight_0(a, p, m, s, q) eight(a, p, m, s, q, 0)
#define eight_1(a, p, m, s, q) eight(a, p, m, s, q, 1)
#endif
NOINL static void near_groups(const struct h3_tab *t, struct h3_lane *l, const struct open *o, const u8 *a, u32 pitch, u32 *q, u32 m, u32 flip, u32 thr) {       /* the groups in m: E4 exact, their counts in q put right */
    u32 h[2][4][2], have = 0, base = flip ? o->all_hi : o->all_lo, T4 = (flip ? 256u + thr - base : thr + 1u + base) * X4, rnd = (512u - flip) * 0x10001u;
    do {
        u32 n = 31u - (u32)__builtin_clz(m), k = n >> 3, s, e, y, z;
        const u16 *v;
        const u32 *w;
        u32 (*c)[2] = h[k];
        m &= ~(1u << n);
        n &= 7u;
        if (!(have >> k & 1u)) { have |= 1u << k; near_across(t->up + 2u * k, o->p, base, flip, c); }
        l->c_rows++;
        v = t->vp[n];
        w = (const u32 *)(const void *)(a + n * pitch) + 2u * k;
        y = pair16(w[0], w[1]) ^ (0u - flip);
        e = ((c[0][0] * v[0] + c[1][0] * v[1] + c[2][0] * v[2] + c[3][0] * v[3] + rnd) >> 10 & 0x003F003Fu) | ((c[0][1] * v[0] + c[1][1] * v[1] + c[2][1] * v[2] + c[3][1] * v[3] + rnd) >> 10 & 0x003F003Fu) << 8;
        z = uhadd8(e, T4) & TOP;        /* set where A >= E4 + T; E4 + T may be 256 and more: no A is that large */
        z |= uhadd8((e & ~flags(z)) + T4, ~y);
        s = 8u * (n & 3u) + 4u * k;
        q[n >> 2] = (q[n >> 2] & ~(15u << s)) | ((~z & TOP) >> 7) * X4 >> 24 << s;
    } while (m);
}
NOINL static void pixels(struct h3_job *j, struct h3_lane *l, const u8 *a, u32 *g) {      /* the open blocks of a block row; a: its first picture row */
    const struct open *o = l->o, *oe = o + l->n;
    const u32 pitch = j->a_pitch, thr = THR_OF(j);
    u32 last = ~0u;
    if (OPT(j, O_PLD)) { const struct open *f = o; for (; f < oe && f < o + 3; f++) if (f->x >> 2 != last) { u32 k; const u8 *n = a + 16u * f->x; last = f->x >> 2; for (k = 0; k < 8u; k++, n += pitch) pld(n); } }
    for (; o < oe; o++) {
        u32 lo = o->lo, hi = o->hi, q[2], m, *d = g + 2u * o->x;
        const u8 *p = a + 16u * o->x;
        if (OPT(j, O_PLD) && o + 3 < oe && o[3].x >> 2 != last) {       /* the lines of a block further on (four blocks share a line) */
            const u8 *n = a + 16u * o[3].x;
            last = o[3].x >> 2;
            pld(n); n += pitch; pld(n); n += pitch; pld(n); n += pitch; pld(n); n += pitch; pld(n); n += pitch; pld(n); n += pitch; pld(n); n += pitch; pld(n);
        }
        if ((u32)o->all_hi - o->all_lo > 63u) { open_wide(j, o, p, d); continue; }
        /* above: E4 + thr + 1 lies in [T, T + hi - lo], T = lo + thr + 1: below it no pixel is set, from there on all are (somewhere A >= T, so T <= 255) */
        if (o->mx > lo + thr) {
            m = eight_0(p, pitch, (255u - thr - lo) * X4, hi <= 254u - thr ? (255u - thr - hi) * X4 : 0, q);
            if (!OPT(j, O_SURE)) m = 0xFFFFu;
            if (m) near_groups(j->t, l, o, p, pitch, q, m, 0, thr);
            d[0] = q[0]; d[1] = q[1];
        }
        if (o->mn + thr < hi) {         /* below: the same upside down */
            u32 both = o->mx > lo + thr;
            m = eight_1(p, pitch, (hi - thr) * X4, lo > thr ? (lo - thr) * X4 : 0, q);
            if (!OPT(j, O_SURE)) m = 0xFFFFu;
            if (m) near_groups(j->t, l, o, p, pitch, q, m, 1, thr);
            if (both) { d[0] += q[0]; d[1] += q[1]; } else { d[0] = q[0]; d[1] = q[1]; }
        }
    }
}

NOINL static void block_row(struct h3_job *j, struct h3_lane *l, u32 y) {      /* l->gz, l->gf, l->g for the eight picture rows of block row y */
    const u8 *mm = j->mm + y * MM_PITCH, *a = j->a + 8u * y * j->a_pitch, *row[4];
    u32 *g = l->g + 2, i, k;
    const struct tile *c, *ce;
    struct open *o = l->o;
    if (l->tile_row != y >> 3) tile_row(j, l, y >> 3);
    for (c = l->o_t, ce = c + l->n_t; c < ce; c++) {
        const u32 *th = c->th, *mn = MM_WMIN(mm, c->t), *mx = MM_WMAX(mm, c->t);
        u32 t = c->t, z0, z1, f0, f1, *q;
        if (OPT(j, O_PLD)) pld((const u8 *)mn + 4u * MM_PITCH);
        z0 = all0(mn[0], mx[0], th); z1 = all0(mn[1], mx[1], th);
        if ((z0 & z1) == TOP) { l->gz[t] = 0; l->gf[t] = 255; continue; }
        f0 = all1(mn[0], mx[0], th); f1 = all1(mn[1], mx[1], th);
        if ((f0 & f1) == TOP) { l->gz[t] = 255; l->gf[t] = 0; continue; }
        l->gz[t] = (u8)~bits8(z0, z1); l->gf[t] = (u8)~bits8(f0, f1);
        q = g + 16u * t;
#define PUT(i, f, s) { u32 v = (f) & 0x80u << (s) ? FOURS : 0; q[2 * (i)] = v; q[2 * (i) + 1] = v; }
        PUT(0, f0, 0) PUT(1, f0, 8) PUT(2, f0, 16) PUT(3, f0, 24) PUT(4, f1, 0) PUT(5, f1, 8) PUT(6, f1, 16) PUT(7, f1, 24)
#undef PUT
        z0 = (~(z0 | f0) & TOP) >> 7 | (~(z1 | f1) & TOP) >> 3;   /* blocks that the tile's range leaves: bit 8 i, right half + 4 */
        while (z0) {
            u32 b = 31u - (u32)__builtin_clz(z0 & (0u - z0));
            z0 &= z0 - 1u;
            i = (b >> 3) + (b & 4u);
            o->x = (u16)(8u * t + i); o->mn = ((const u8 *)mn)[i]; o->mx = ((const u8 *)mx)[i];
            o++;
        }
    }
    l->n = (u32)(o - l->o);
    if (!l->n) return;
    for (i = 0; i < 4u; i++) { k = y + i; k = k ? k - 1u : 0; row[i] = j->s4 + (k > BH - 1u ? BH - 1u : k) * 1664u; }
    nodes(j, l, row, g);
    if (l->n) pixels(j, l, a, g);
}

/* ---- first shrink */
static inline u32 w4(const u8 *p) { return *(const u32 *)(const void *)p; }
/* a bit per block: is it, the one before or the one behind marked in m (bits 8 up: rubbish) */
static inline u32 wider(const u8 *m, u32 t) { u32 v = m[t]; return v | v << 1 | v >> 1 | (t ? m[t - 1u] >> 7 : 0) | (t < TW - 1u ? (u32)m[t + 1u] << 7 : 0); }
/* four rows of a sample: p, c, n = words of the block before, this one, the next; groups p right, c left, c right, n left -> filter -> four rows made one */
#define ROW(r) usat10_6((i32)(((c >> (8 * (r)) & 15u) * w1 >> 6) + ((c >> (8 * (r) + 4) & 15u) * w2 >> 6) + 32u - ((p >> (8 * (r) + 4) & 15u) * w0 >> 6) - ((n >> (8 * (r)) & 15u) * w3 >> 6)))
NOINL static u32 half(u32 p, u32 c, u32 n, const u16 *w) {
    u32 v, x, a, b, w0 = w[0] * 255u, w1 = w[1] * 255u, w2 = w[2] * 255u, w3 = w[3] * 255u;
    p &= ~LEFT4; n &= LEFT4;
    x = (p ^ p << 8) | (c ^ c << 8) | (n ^ n << 8);              /* byte r: does row r differ from row r - 1 */
    a = v = ROW(0);
    if (x & 0xFF00u) { v = ROW(1); a = mid(a, v); }
    if (x & 0xFF0000u) v = ROW(2);
    b = v;
    if (x & 0xFF000000u) { v = ROW(3); b = mid(b, v); }
    return mid(a, b);
}
#undef ROW
static inline u32 clear_half(u32 p, u32 c, u32 n, const u16 *w) {
    if (!c) return 0;
    if (c == FOURS && !(((p ^ FOURS) & ~LEFT4) | ((n ^ FOURS) & LEFT4))) return FULL;
    return half(p, c, n, w);
}
NOINL static void across(const struct h3_job *j, struct h3_lane *l, u32 y) {
    u32 *g = l->g + 2, *r = l->r[y % 3u], t, u, i;
    u8 *rz = l->rz[y % 3u], *rf = l->rf[y % 3u], *ro = l->ro[y % 3u];
    const u8 *gz = l->gz, *gf = l->gf;
    for (t = 0; t < TW; t += 4u) {      /* clear tiles: their outer blocks, which the neighbours (and, of a set tile, its own outer samples) read */
        u32 z = w4(gz + t), f = w4(gf + t);
        *(u32 *)(void *)(rz + t) = z;
        *(u32 *)(void *)(ro + t) = f;
        if (OPT(j, O_SKIP) && (!z || !f)) {
            u32 v = z ? FOURS : 0, *q = g + 16u * t;
            q[0] = v; q[1] = v; q[2] = v; q[3] = v; q[60] = v; q[61] = v; q[62] = v; q[63] = v;
            continue;
        }
        for (u = t; u < t + 4u; u++) {
            u32 v = gz[u] ? FOURS : 0, *q = g + 16u * u;
            if (gz[u] && gf[u]) continue;
            q[0] = v; q[1] = v; q[2] = v; q[3] = v; q[12] = v; q[13] = v; q[14] = v; q[15] = v;
            if (!OPT(j, O_SKIP)) for (i = 4; i < 12u; i++) q[i] = v;
        }
    }
    g[-2] = (g[0] & LEFT4) << 4; g[-1] = (g[1] & LEFT4) << 4;             /* beyond the edge the outermost group again */
    g[2u * BW] = g[2u * BW - 2u] >> 4 & LEFT4; g[2u * BW + 1u] = g[2u * BW - 1u] >> 4 & LEFT4;
    for (t = 0; t < TW; t++) {
        u32 z, f, *d = r + 8u * t;
        if (OPT(j, O_SKIP)) {
            if (!(t & 3u) && !w4(rz + t)) { t += 3u; continue; }        /* (rf is not read where rz is 0) */
            z = rz[t];
            if (!z) continue;
            rf[t] = (u8)(f = wider(gf, t) & 255u);
            if (!f) continue;
        } else rz[t] = rf[t] = ro[t] = (u8)(z = f = 255u);
        i = f == 255u ? 0 : FULL2;
        d[0] = i; d[1] = i; d[2] = i; d[3] = i; d[4] = i; d[5] = i; d[6] = i; d[7] = i;
        if (i) for (u = 0; u < 8u; u++) if (!(z >> u & 1u)) d[u] = 0;
        for (z &= f; z; z &= z - 1u) {
            const u32 *q;
            const u16 *w;
            u = 31u - (u32)__builtin_clz(z & (0u - z));
            q = g + 16u * t + 2u * u; w = j->t->wx1[8u * t + u];
            d[u] = OPT(j, O_SKIP) ? clear_half(q[-2], q[0], q[2], w) | clear_half(q[-1], q[1], q[3], w) << 16 : half(q[-2], q[0], q[2], w) | half(q[-1], q[1], q[3], w) << 16;
        }
    }
}
static const u32 k0[8] = {0}, k1[8] = {FULL2, FULL2, FULL2, FULL2, FULL2, FULL2, FULL2, FULL2};
NOINL static void samples8(u8 *m, const u32 *ra, const u32 *rb, const u32 *rd, const u16 *w, u32 rnd, u32 todo) {        /* the samples marked in todo: ra lower half, rb both, rd upper half */
    u32 w0 = w[0], w1 = w[1], w2 = w[2], w3 = w[3];
    do {
        u32 i = 31u - (u32)__builtin_clz(todo), A = ra[i], B = rb[i], D = rd[i];
        todo &= ~(1u << i);
        A = usat10_6((i32)(((B & 0xFFFFu) * w1 >> 6) + ((B >> 16) * w2 >> 6) + 32u - ((A >> 16) * w0 >> 6) - ((D & 0xFFFFu) * w3 >> 6)));
        m[i] = (u8)out8(A, rnd >> 2u * i & 3u);
    } while (todo);
}
NOINL static void samples(struct h3_job *j, struct h3_lane *l, u32 y) {      /* row y of 832 x 576 from block rows y-1, y, y+1 */
    const u16 *w = j->t->wy1[y];
    u32 ku = (y ? y - 1u : y) % 3u, kc = y % 3u, kd = (y < BH - 1u ? y + 1u : y) % 3u, e[8], t, i;           /* beyond the edge the outermost group again: see e */
    const u8 *zu = l->rz[ku], *zc = l->rz[kc], *zd = l->rz[kd], *fu = l->rf[ku], *fc = l->rf[kc], *fd = l->rf[kd], *oc = l->ro[kc];
    for (t = 0; t < TW; t++) {
        const u32 *a, *b, *d;
        u32 z, f, *m;
        if (!(t & 3u)) {
            if (!w4(zc + t)) { *(u32 *)(void *)(l->ms + t) = 0; t += 3u; continue; }
            if (!(w4(oc + t) | (w4(zu + t) & w4(fu + t)) | (w4(zd + t) & w4(fd + t)))) { *(u32 *)(void *)(l->ms + t) = X4; t += 3u; continue; }
        }
        z = zc[t];
        if (!z) { l->ms[t] = 0; continue; }
        f = oc[t] | (z & ((zu[t] & fu[t]) | (zd[t] & fd[t])));     /* not 255 beforehand: mixed, or the row above or below may be over FULL */
        if (!f) { l->ms[t] = 1; continue; }
        l->ms[t] = 2;
        m = (u32 *)(void *)(l->m1 + 8u * t);
        if (f == 255u) m[0] = m[1] = 0; else for (i = 0; i < 8u; i++) l->m1[8u * t + i] = f >> i & 1u ? 0 : 255u;
        z &= f;
        if (!z) continue;
        b = !fc[t] ? k1 : l->r[kc] + 8u * t;
        a = !zu[t] ? k0 : !fu[t] ? k1 : l->r[ku] + 8u * t;
        d = !zd[t] ? k0 : !fd[t] ? k1 : l->r[kd] + 8u * t;
        if (kc == ku || kc == kd) {     /* row 0: its own upper half stands in for the one above it; last row: its lower half for the one below */
            for (i = 0; i < 8u; i++) e[i] = b[i] >> 16 | b[i] << 16;
            if (kc == ku) a = e; else d = e;
        }
        samples8(l->m1 + 8u * t, a, b, d, w, ((const u16 *)(const void *)j->t->d1[t >> 3][y])[t & 7u], z);
    }
}
static u32 m1_at(const struct h3_lane *l, u32 x) { return l->ms[x >> 3] == 2u ? l->m1[x] : l->ms[x >> 3] ? 255u : 0; }
NOINL static void check1(struct h3_job *j, const struct h3_lane *l, u32 y) {      /* tests: this row against the picture of stage 0x84 */
    u32 x;
    if (j->keep1) for (x = 0; x < BW; x++) j->keep1[y * BW + x] = (u8)m1_at(l, x);
    if (j->ref1) {
        const u32 *p = (const u32 *)(const void *)(j->ref1 + y * 1664u);
        for (x = 0; x < BW; x += 2u) {
            u32 v = p[x >> 1] & 0xFFFFu, o = m1_at(l, x) | m1_at(l, x + 1u) << 8;
            if (v == o) continue;
            j->bad1 += ((v ^ o) & 255u ? 1u : 0) + ((v ^ o) >> 8 ? 1u : 0);
            if (j->first1 == ~0u) j->first1 = y << 16 | x;
        }
    }
}

/* ---- second shrink, across, and four rows made one */
static inline u32 four(u32 v) { v = (v & 0x00FF00FFu) + (v >> 8 & 0x00FF00FFu); return (v + (v >> 16)) & 0xFFFFu; }          /* sum of the four bytes */
NOINL static void second(struct h3_job *j, struct h3_lane *l, u32 y) {
    u32 n = y & 3u, t, k;
    u16 *gs = l->gs, *h = l->h[n];
    u8 *hs = l->hs[n], *ms = l->ms;
    for (t = 0; t < TW; t++) {
        const u32 *v = (const u32 *)(const void *)(l->m1 + 8u * t);
        if (!(t & 3u) && !w4(ms + t)) { gs[2u * t] = gs[2u * t + 7u] = 0; t += 3u; continue; }
        k = ms[t];
        if (k == 2u) { gs[2u * t] = (u16)four(v[0]); gs[2u * t + 1u] = (u16)four(v[1]); } else gs[2u * t] = gs[2u * t + 1u] = k ? FULL : 0;
    }
    for (t = 0; t < TW; t++) {
        if (!(t & 3u) && OPT(j, O_SKIP) && !w4(ms + t)) {
            *(u32 *)(void *)(hs + t) = 0;
            *(u32 *)(void *)(h + t) = 0; *(u32 *)(void *)(h + t + 2u) = 0;
            t += 3u;
            continue;
        }
        k = ms[t];
        if (OPT(j, O_SKIP) && (!k || (k == 1u && (!t || ms[t - 1u] == 1u) && (t == TW - 1u || ms[t + 1u] == 1u)))) { hs[t] = (u8)k; h[t] = k ? FULL : 0; continue; }
        hs[t] = 2;
        h[t] = (u16)cut4(gs[t ? 2u * t - 1u : 0], gs[2u * t], gs[2u * t + 1u], gs[t < TW - 1u ? 2u * t + 2u : 2u * TW - 1u], j->t->wx2[t]);
    }
    if (n == 3u) {
        u16 *q = j->q[y >> 2];
        u8 *qs = j->qs[y >> 2];
        for (t = 0; t < TW; t++) {
            if (!(t & 3u)) {
                u32 v = *(const u32 *)(const void *)(l->hs[0] + t);
                if ((v == 0 || v == X4) && v == *(const u32 *)(const void *)(l->hs[1] + t) && v == *(const u32 *)(const void *)(l->hs[2] + t) && v == *(const u32 *)(const void *)(l->hs[3] + t)) {
                    *(u32 *)(void *)(qs + t) = v;
                    v = v ? FULL2 : 0;
                    *(u32 *)(void *)(q + t) = v; *(u32 *)(void *)(q + t + 2u) = v;
                    t += 3u;
                    continue;
                }
            }
            k = l->hs[0][t];
            qs[t] = (u8)(k == l->hs[1][t] && k == l->hs[2][t] && k == l->hs[3][t] ? k : 2u);
            q[t] = (u16)mid(mid(l->h[0][t], l->h[1][t]), mid(l->h[2][t], l->h[3][t]));
        }
    }
}

/* tile rows r0 .. r1-1: writes only j->q, j->qs of these rows (and the test's counts) */
NOINL void h3_chunk(struct h3_job *j, struct h3_lane *l, u32 r0, u32 r1) {
    u32 y, first = 8u * r0, last = 8u * r1 - 1u;
    l->tile_row = ~0u;
    for (y = first ? first - 1u : 0; y <= (last < BH - 1u ? last + 1u : last); y++) {
        block_row(j, l, y);
        across(j, l, y);
        if (y > first) { samples(j, l, y - 1u); if (j->ref1 || j->keep1) check1(j, l, y - 1u); second(j, l, y - 1u); }
    }
    if (last == BH - 1u) { samples(j, l, last); if (j->ref1 || j->keep1) check1(j, l, last); second(j, l, last); }
}

/* second shrink, down; third shrink */
NOINL void h3_end(struct h3_job *j) {
    const struct h3_tab *t = j->t;
    u16 (*h)[OW] = j->h;
    u32 r, c, k;
    for (r = 0; r < TH; r++) {
        const u32 u = r ? 2u * r - 1u : 0, d = r < TH - 1u ? 2u * r + 2u : 2u * TH - 1u;
        for (c = 0; c < TW; c++) {
            if (!(c & 3u) && OPT(j, O_SKIP) && !(w4(j->qs[2u * r] + c) | w4(j->qs[2u * r + 1u] + c))) {
                *(u32 *)(void *)(j->m2[r] + c) = 0;
                c += 3u;
                continue;
            }
            k = j->qs[2u * r][c];
            if (OPT(j, O_SKIP) && k != 2u && k == j->qs[2u * r + 1u][c] && (!k || (j->q[u][c] <= FULL && j->q[d][c] <= FULL))) { j->m2[r][c] = k ? 255 : 0; continue; }
            j->m2[r][c] = (u8)out8(cut4(j->q[u][c], j->q[2u * r][c], j->q[2u * r + 1u][c], j->q[d][c], t->wy2[r]), t->d2[r][c]);
        }
    }
    for (r = 0; r < TH; r++) {
        u32 s[TW / 4u], o = 0;
        for (c = 0; c < TW / 4u; c++) {
            s[c] = four(((const u32 *)(const void *)j->m2[r])[c]);
            o |= s[c];
        }
        for (c = 0; c < OW; c++) h[r][c] = o ? (u16)cut4(s[t->gx3[c][0]], s[t->gx3[c][1]], s[t->gx3[c][2]], s[t->gx3[c][3]], t->wx3[c]) : 0;
    }
    for (r = 0; r < TH / 4u; r++) for (c = 0; c < OW; c++) h[r][c] = (u16)mid(mid(h[4u * r][c], h[4u * r + 1u][c]), mid(h[4u * r + 2u][c], h[4u * r + 3u][c]));
    for (r = 0; r < OH; r++) for (c = 0; c < OW; c++) {
        const u8 *g = t->gy3[r];
        j->m3[r][c] = (u8)out8(cut4(h[g[0]][c], h[g[1]][c], h[g[2]][c], h[g[3]][c], t->wy3[r]), t->d3[r][c]);
    }
}
