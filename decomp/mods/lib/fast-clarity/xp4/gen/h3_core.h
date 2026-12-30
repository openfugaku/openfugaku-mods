/* h3_core.h: Fujifilm's halo mask at 26 x 18, bit for bit, without its full-size pictures.  Plain ARMv7-A C; the same text is compiled for the Mac (tests) and for the camera.
 *
 * Fujifilm: E4 (small, 832 x 576) enlarged x8 -> mask 255 where |A - E4| > 100, else 0, 6656 x 4608 -> shrunk to 832 x 576 -> 104 x 72 -> 26 x 18.
 * Here:     the same numbers, but only what is not clear beforehand is computed:
 *   tile   64 x 64 pixels (one node of the 104 x 72 picture M that the small E4 is enlarged from): smallest / largest A in it against the range that E4 can have there (h3_begin)
 *   block  8 x 8 pixels: smallest / largest A (table of clst-mm) against the range of the tile, then against the range that the 4 x 4 nodes of the small E4 around it leave (nodes)
 *   pixel  only in blocks that are still open: A against the range of the block, and E4 itself (exact) only in rows that this leaves open
 * Every shortcut is exact, because an enlargement has only positive weights with sum 1 and rounds to the nearest number:
 *   block  E4 lies between the 2 x 2 nodes around it but for the filter's tails, at most 74 / 1024 of the weight on each axis.  With d = smallest of the 2 x 2 - smallest of the 4 x 4 nodes, e = 74 d / 1024 rounded:
 *          across  >= smallest - e;  down  >= smallest - 2 e.  (d <= 6: E4 does not go below the 2 x 2 at all.)  The same upwards
 *   tile   the same with two enlargements in a row: tails at most 0.0747 on each axis, 0.144 together; four roundings of at most 1/2 each, and one level because M itself was never saved on the camera:
 *          E4 >= smallest of the 2 x 2 nodes of M - 0.1446 (that - smallest of the 6 x 6) - 3
 *   shrink a sample's two inner groups are its own block (tile), the two outer ones are only subtracted: own block all 0 -> 0, whatever lies around.  Own block all 255 -> 1020 of 1023 or more, that is 255, as long as the outer ones are not
 *          above 1020 themselves; across they are counts and never are; down they can be (the filter's overshoot beside an edge, up to 1023), and then 254 is possible: such a sample is computed.  So mixed blocks are filtered, and few others
 * The shrink's law: measured (0 wrong samples on the camera's own pictures).  Its fixed pattern of 0..3 comes from a table that is made once (h3_tables). */
#ifndef H3_CORE_H
#define H3_CORE_H
typedef unsigned int u32;
typedef unsigned short u16;
typedef int i32;
typedef unsigned char u8;

#define BW 832u                         /* blocks of 8 x 8 pixels = nodes of the small E4 = samples of the first shrink */
#define BH 576u
#define TW 104u                         /* tiles of 8 x 8 blocks = nodes of M = samples of the second shrink */
#define TH 72u
#define OW 32u                          /* what stage 0x84 writes in the end: 26 x 18 and what lies beyond its edges */
#define OH 20u
#define THR 100u                        /* the mask: |A - E4| > 100 (FUN_021A04F4's constant) */
#ifdef H3_THR_JOB                       /* only the measuring card (halo3.c) and the tests: another threshold (1 .. 150) for a busy mask out of any picture, struct h3_job thr */
#define THR_OF(j) ((j)->thr)
#else
#define THR_OF(j) THR
#endif

/* ---- the table of clst-mm, its layout only here: 576 rows of 52 groups; a group = the smallest A of 16 blocks, 16 bytes, then the largest */
#define MM_PITCH 1664u
#define MM_BYTES (MM_PITCH * BH)
#define MM_MIN(row, x) (*(const u8 *)((row) + 32u * ((x) >> 4) + ((x) & 15u)))
#define MM_MAX(row, x) (*(const u8 *)((row) + 32u * ((x) >> 4) + ((x) & 15u) + 16u))
#define MM_WMIN(row, t) ((const u32 *)((row) + 32u * ((t) >> 1) + 8u * ((t) & 1u)))        /* 2 words = the 8 blocks of tile t */
#define MM_WMAX(row, t) (MM_WMIN(row, t) + 4)

#ifdef H3_OPT                           /* camera: fixed at build time, but for the bits of H3_RUN */
#ifndef H3_RUN
#define H3_RUN 0u
#endif
#define OPT(j, o) ((((o) & H3_RUN ? (j)->opt : H3_OPT) & (o)) != 0)
#else
#define OPT(j, o) (((j)->opt & (o)) != 0)
#endif
#define O_TILE 1u                       /* decide whole tiles */
#define O_NODES 2u                      /* decide blocks from their own nodes */
#define O_SURE 4u                       /* decide rows of pixels from the range of the block */
#define O_SKIP 16u                      /* all 0 / all 255 around a sample */
#define O_PLD 32u                       /* fetch lines of A ahead */
#define O_ALL 55u

#ifdef __arm__
static inline u32 uhadd8(u32 a, u32 b) { u32 r; __asm__("uhadd8 %0, %1, %2" : "=r"(r) : "r"(a), "r"(b)); return r; }
static inline u32 usat10_6(i32 v) { u32 r; __asm__("usat %0, #10, %1, asr #6" : "=r"(r) : "r"(v)); return r; }
static inline u32 pair16(u32 lo, u32 hi) { __asm__("bfi %0, %1, #16, #16" : "+r"(lo) : "r"(hi)); return lo; }           /* (not pkhbt: neither the firmware nor a card of ours has run it) */
static inline void pld(const void *p) { __asm__ volatile("pld [%0]" ::"r"(p)); }
#else
static inline u32 uhadd8(u32 a, u32 b) { return (a & b) + (((a ^ b) >> 1) & 0x7F7F7F7Fu); }
static inline u32 usat10_6(i32 v) { v >>= 6; return v < 0 ? 0 : v > 1023 ? 1023 : (u32)v; }
static inline u32 pair16(u32 lo, u32 hi) { return (lo & 0xFFFFu) | hi << 16; }
static inline void pld(const void *p) { (void)p; }
#endif
#define X4 0x01010101u
#define H3_SEEDS 0x84B29u, 0x43AC7u, 0xF4B12u, 0xBA189u      /* h3_tables */
#define TOP 0x80808080u
/* set mask pixels are counted in groups of 4: a block of 8 x 8 = two words, its upper and its lower four rows; a byte per row (row n in byte n): left group in the low four bits, right group in the high four */
#define FOURS 0x44444444u               /* all set */
#define LEFT4 0x0F0F0F0Fu
#define FULL 1020u                      /* what a row of set pixels gives in the first shrink's 10 bits */
#define FULL2 (FULL | FULL << 16)

/* H3_APART (clst-all7h, not card-halo3): several cores write their rows of q and qs while the firmware makes all four cores empty their data caches and go on without them for a moment, each a little earlier or later than the others.
   Two cores that write into one cache line then could lose a write.  With it no two pieces of 6 tile rows share a line of 64 bytes: q and qs begin on a line, 12 rows of q are 39 lines, and 12 rows of qs, 112 bytes instead of 104, are 21.  Without it the layout is what it was */
#ifdef H3_APART
#define QS_W 112u
#define ON_LINE __attribute__((aligned(64)))
#else
#define QS_W TW
#define ON_LINE
#endif

/* what never changes; made once */
struct h3_tab {
    u16 wx1[BW][4], wy1[BH][4], wx2[TW][4], wy2[TH][4];          /* size of the four weights: outer ones are subtracted */
    u16 wx3[OW][4], wy3[OH][4];
    u8 gx3[OW][4], gy3[OH][4];                                  /* third shrink: which groups */
    u32 up[4][4];                       /* x8 enlargement: weights / 1024 of the nodes -1..2, two phases in one word: (0, 2) (1, 3) (4, 6) (5, 7) */
    u16 vp[8][4];
    u8 d1[13][BH][16];                  /* 0..3 for every sample of 832 x 576: strips of 64, two bits a sample */
    u8 d2[TH][TW], d3[OH][OW];
    u32 ready;
};

/* one shot */
struct h3_job {
    const u8 *a, *s4, *m, *mm;          /* A (pitch), the small E4 (pitch 1664) and M (208), all Y0 Y1 Cb Cr; the table of clst-mm */
    const u8 *mmt;                      /* the same with 64 picture rows to a row: 72 rows, same layout (range of 8 x 64 pixels); 0: not there, then every tile is looked at block by block */
    const struct h3_tab *t;
    u32 a_pitch, opt;
    const u8 *ref1;                     /* test: the 832 x 576 picture to compare with (Y0 Y1 Cb Cr, pitch 1664), or 0 */
    u32 bad1, first1;
    u8 *keep1;                          /* test: takes the 832 x 576 samples, or 0 */
    u8 lo[TH][TW], hi[TH][TW];          /* range of E4 in every tile */
    u16 q[2u * TH][TW] ON_LINE;         /* the second shrink's rows, four made one */
    u8 qs[2u * TH][QS_W] ON_LINE;       /* 0 all zero, 1 all FULL, 2 look */
    u8 m2[TH][TW], m3[OH][OW];
    u16 h[TH][OW];                      /* third shrink, across */
    u32 thr;                            /* only read with H3_THR_JOB */
};

/* one core's work space */
struct h3_lane {
    u32 g[2u * BW + 4u];                /* counts of the block row, two words a block, the first at g[2] (one more block at either end) */
    u32 r[3][BW];                       /* first shrink, across and four rows made one: upper | lower half << 16; of the last three block rows */
    u8 rz[3][TW], rf[3][TW], ro[3][TW]; /* per tile, a bit per block: mask not all zero (else r = 0); r not FULL; mask not all set (r = FULL or a little more) */
    u8 gz[TW], gf[TW];                  /* per tile of the block row, a bit per block: mask not all zero, not all set (open blocks: both) */
    struct tile { u32 th[6]; u32 t; } o_t[TW];                   /* the tile row's open tiles: thresholds, four equal bytes each; which tile */
    u32 n_t;
    u8 m1[BW], ms[TW];                  /* a row of the 832 x 576 picture; per tile: 0 all zero, 1 all 255, 2 look into m1 */
    u16 gs[2u * TW], h[4][TW];
    u8 hs[4][TW];
    struct open { u16 x; u8 mn, mx, lo, hi, all_lo, all_hi; u32 p[4]; } o[BW];       /* blocks to look at: range of A, of E4, of the 16 nodes; the nodes */
    u32 tile_row, n;
    u32 c_tiles, c_blocks, c_open, c_rows;                      /* counts: tiles looked at, blocks left by the tile's range, by their own (A is read), rows of pixels that needed E4 */
};
#endif
