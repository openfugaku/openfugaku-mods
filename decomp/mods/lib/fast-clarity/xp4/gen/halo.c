/* h10.c: ../all7x/h7x.c for clst-all10.  One more switch; with it off the compiled code is card-7x's, byte for byte.
 * -DX_RWBM=1     a photo whose map is ours and stays below 128 makes B inside the Clarity job (own_b): the picture engine's 92 ms fall away.  Whether it may is the guard's decision (clst_guard10.c, g10_gate); the workers look through the finished map for the
 *                table of the bands that the DSP needs; anything unexpected: the blend as on card-7x
 *
 * h7x.c: ../all7h/h7.c for clst-all7x: the same text, and four small changes that save time, each behind a switch of its own.  With all four off the compiled code is that of card-7h-dsp, byte for byte.
 * -DX_BESIDE=1   the second pass of stage 0x7B starts first; the DSP's job, and once per boot the constants and the workers, are started beside it (beside)
 * -DX_FILL=1     the table's margins are made by all four cores (margins)
 * -DX_RANGES=1   the ranges of the tiles are worked out beside the pass of stage 0x82 that makes the small E4 (early)
 * -DX_ZERO=1     the zero map of stage 0x7F is written by all four cores (h7_zero); caches written back before and behind, and the task's priority, as Fujifilm's fill has it
 * What follows is h7.c's own head; where a switch changes something it says so.
 *
 * h7.c: Fujifilm's exact halo mask on the fast Clarity card, made by our own code (the code of the mask: h3_core.c).
 * Freestanding ARMv7-A, no libc, no VFP, no NEON.  RAM only; every loop has a bound.  Lies in low RAM at 0x811000 (the 19 KB behind merge3 are too few); five calls of the firmware and four words of data lead here or go with it.
 *
 * -DH7_DSP=0   variant "arm": the table of smallest / largest A per 8 x 8 block is made by the ARM (slow; no DSP code but the Clarity driver)
 * -DH7_DSP=1   variant "dsp": the DSP makes it (clst-mm/mm.c, used as it is).  Nothing else differs
 *
 * One photo that takes our way:
 *   stage 0x7B  h7_second   around its second resize pass.  Before it: is this photo one of ours (prep)?  Then the table is started, and beside the engine a worker looks whether our constants are still right.
 *                           Behind it: the table is waited for, HERE, in the same call: between two stages the camera may give a photo up, and then nobody would give the DSP back
 *   stage 0x82  h7_pass     (now the first of 82 80 81 83) in place of its third pass (small E4 -> full-size E4, 92 ms): ranges of all tiles, then the three workers start on the mask.  They work beside stages 0x80 and 0x81
 *   stage 0x83  h7_mask     in place of the CLMP job: waits for the workers (and helps), third shrink, the 32 x 20 numbers into B's buffer (53/15) and the record as stage 0x84 leaves it.  Can the map reach 128: the third pass of 0x82 is made up for here, with the blend engine taken and given back as a stage does it (e4)
 *   stage 0x84  h7_s84      left out
 *   0x85, 0x86              Fujifilm's
 *   stage 0x87  h7_blend    Fujifilm's blend, but the small E4 in slot 3 (x8) in the place of the full-size one in slot 0 (halo2: the same picture); with the full-size one there: Fujifilm's own call
 *
 * Every other photo, and every photo in which something is not as expected: ALL of Fujifilm's map stages, complete.  Up to the end of stage 0x83 that is always possible: small E4, zero map and the full-size buffer are still held (fuji).
 * Behind that only the picture engine can refuse our blend: then the map is left out, as on clst-all7 (zero map, H7_NOMAP).  s.way says which way a photo goes; it is ours only for the photo whose A lies at A_AT, and no two photos can have that at a time.
 *
 * Memory written:
 *   0x23CBA000 .. 0x23DA3FFF   the table, in the end of A's ten slots of 6 MB, which A does not need.  Only from the start of 0x7B's second pass on, and only when no buffer of the camera's two lists reaches into the place
 *   0x00811000 .. 0x0087C833   low RAM behind the window of the dev services: this code and its variables (up to 0x00819000, copied there at the handoff), work space of four cores, the job, what goes between the cores (struct cross), stacks of the three workers, our constants
 *   0x0288E500 .. 0x0288E6FF   the blend's table: FUN_021C236C fills all of it before every start, nobody else uses it
 *   53/15 (B's buffer), first 20 rows, 64 bytes each; context + 0x4C4 through the stage's own copy; slot 12 of the DSP programs (variant dsp, mm.c); this file's variables */
#define NOINL __attribute__((noinline))
#define SMALL __attribute__((noinline, minsize))       /* what is not in a hurry */
#define H3_APART                        /* no two pieces of the mask share a cache line (see LINE) */
#include "h3_core.c"
#ifndef X_BESIDE
#define X_BESIDE 0
#endif
#if defined X_LENS && X_LENS
#define S14 __attribute__((minsize))
#define MOVE14 0x15c0u
#else
#define S14
#define MOVE14 0u
#endif
#ifndef X_FILL
#define X_FILL 0
#endif
#ifndef X_RANGES
#define X_RANGES 0
#endif
#ifndef X_ZERO
#define X_ZERO 0
#endif
#define X_ANY (X_BESIDE | X_FILL | X_RANGES | X_ZERO)
#ifndef X_RWBM
#define X_RWBM 0
#endif
#if X_RWBM                              /* the guard's three functions, at the addresses that the card's builder gives */
#define GATE10 ((u32(*)(u32, const u32 *const *))G10_GATE)
#define BAND10 ((void (*)(u32, u32, u32 *, volatile u32 *))G10_BAND)
#define LEAVE10 ((u32(*)(u32, const volatile u32 *))G10_LEAVE)
#endif
#ifndef X_MAP
#define X_MAP 0
#endif
#ifndef X_HELP
#define X_HELP 0
#endif
#ifndef X_BACK
#define X_BACK 0
#endif
#define X_12 (X_MAP | X_HELP | X_BACK)
#ifndef X_LATE
#define X_LATE 0
#endif
#ifndef X_LENS
#define X_LENS 0
#endif
#define X_14 X_LENS
#if X_MAP
#define MAP12 ((void (*)(u32, const u8 *, u32, void *, volatile u32 *, const volatile u32 *))G12_MAP)      /* the guard's: a piece of the map and its bands */
#define STOCK_CLTY ((void (*)(u32, const u32 *, const u32 *))0x021A0544u)
#endif
#if X_HELP
#define MIX_START ((i32(*)(const u32 *, u32))0x020D4ED4u)      /* starts the picture engine; 0 = it runs.  Behind it the caller (FUN_021C92A4) waits for its end */
#endif
#define h3_coarse static __attribute__((unused)) h3_coarse                /* (the 72-row table is not worth its time here: O_TILE works without it) */
#if X_FILL
#define h3_fill static __attribute__((unused)) h3_fill                    /* (margins does its work, with the same two functions) */
#endif
#include "h3_fill.c"
#undef h3_coarse
#undef h3_fill
#define R32(a) (*(volatile u32 *)(a))
#define R8(a) (*(volatile u8 *)(a))
#define MM_FLAG_AT (FC_WORK + 0x3B780u + MOVE14)          /* mm.c's flag "the job is done": the DSP's interrupt writes it, on whatever core.  A line of its own behind struct cross (chk3) */
#if H7_DSP
#pragma clang attribute push(__attribute__((minsize)), apply_to = function)
#include "mm.c"
#pragma clang attribute pop
#if X_ANY                               /* mm_words.h names our words of slot 12 by runs here, 1.4 KB less: spelled out once per boot, in the photo's thread's own lane, which nobody uses then.  mm.c compares the checksum of the finished slot */
SMALL static void mm_at_make(void) {
    unsigned short *p = (unsigned short *)mm_at;
    unsigned int i, k;
    for (i = 0; i < MM_RUNS; i++) for (k = 0; k < mm_run[i][1]; k++) *p++ = (unsigned short)(mm_run[i][0] + k);
}
#endif
#endif
#define KTICK R32(0x0005BB64u)          /* kernel tick, 10 ms */
#define TIMER ((i32(*)(u32, u32 *))0x0005A21Cu)                /* (7, &v): the timer behind the tick, 54 MHz, counts down from 540000 (halo3.c) */
#define STOCK_PASS ((u32(*)(u32, const u32 *, u32 *, const u32 *, u32))0x021C2280u)
#define STOCK_RESIZE ((u32(*)(u32, u32 *, u32 *, u32 *, u32 *, u32, u32, u32))0x021AD16Cu)
#define STOCK_CLMP ((u32(*)(u32, const u32 *, const u32 *, u32 *))0x021A04F4u)
#define STOCK_NOT ((u32(*)(u32))0x021A1970u)                   /* not 0: this stage is not for this photo */
#define UNIT_TAKE ((void (*)(const u32 *, u32, u32))0x022053C0u)   /* an engine for this photo, as the stages take theirs (FUN_022057B0): waits until it is free.  First argument: a word with the context */
#define UNIT_GIVE ((void (*)(const u32 *, u32, u32))0x02205448u)
#define U_MIX 0x13u                     /* the picture engine's blend: held in stages 0x80 .. 0x82, 0x85, 0x87 (and HDR's), not in 0x83 */
#define STOCK_BLEND ((void (*)(u32, const u32 *, const u32 *, const u32 *, const u32 *, u32 *))0x021C236Cu)
#define ZERO_FILL ((void (*)(u32, const u32 *))0x021A0554u)    /* what stage 0x7F calls for the zero map */
#define MIX ((u32(*)(u32, const u32 *, const u32 *const *, u32, const u32 *))0x021C92A4u)
#define FLG_CLR ((i32(*)(u32))0x0127E190u)
#define GET ((void (*)(const void *, u32, u32, u32 *))0x02199B30u)                /* (list head: context + 0x3C, pool, index, record): what every stage asks for its buffers; all zero when it is not there.  Of the head it reads the photo's number only */
#define SETTING ((u32(*)(u32))0x01263BE4u)                     /* a byte of the camera's settings; 0x2103B is the mask's threshold, as FUN_021A04F4 reads it */
typedef void (*entry_fn)(u32);          /* ThreadX, as halo3.c and clst_cpu.c call it */
#define TX_THREAD_CREATE ((u32(*)(void *, const char *, entry_fn, u32, void *, u32, u32, u32, u32, u32))0x000441ACu)
#define TX_CORE_EXCLUDE ((u32(*)(void *, u32))0x00048BD8u)
#define TX_SEM_CREATE ((u32(*)(void *, const char *, u32))0x00043C6Cu)
#define TX_SEM_GET ((u32(*)(void *, u32))0x00043E18u)
#define TX_SEM_CEIL_PUT ((u32(*)(void *, u32))0x00043ACCu)
#define TX_IDENTIFY ((u8 *(*)(void))0x00048E14u)
#define RESZ_START ((i32(*)(const u32 *, u32))0x01254AA8u)     /* starts a pass of the resize engine; 0 = it runs.  Behind it the caller (FUN_021C815C) waits for its end */
#define CACHES ((void (*)(void))0x01280BE8u)                   /* writes back and empties the data caches of all cores: what Fujifilm calls in front of every engine, and before and behind its zero fill */
#define PRIORITY ((i32(*)(u32, u32))0x0127DAACu)               /* (task's number, 0 = who calls; priority) */
#define SEM_TAKE ((i32(*)(u32, u32))0x0127E350u)               /* (number, limit in ms); 0 = we have it */
#define DSP_LOCK 0x7Bu
#define dsb() __asm__ volatile("dsb" ::: "memory")
#define dmb() __asm__ volatile("dmb" ::: "memory")

#define A_AT 0x2023A000u
#define A_PITCH 0x3400u
#define A_ROWS 4608u
#define W_MM (A_AT + 0x3A80000u)        /* the table (clst-mm's place) */
#define W_END 0x23E3A000u               /* end of A's slots */
#define CODE 0x00811000u                /* low RAM.  0x810000 .. 0x857FFF and 0x86FF00 .. 0x88FFFF: code and work space of another mod on this camera; the constants, partly between the two, are checked before every use */
#define LANES (FC_WORK - 0x1000u + MOVE14)
#define LANE_B 0xA980u
#define JOB_AT (FC_WORK + 0x29600u + MOVE14)
#define CROSS_AT (FC_WORK + 0x3B6C0u + MOVE14)            /* struct cross, below */
#define STACKS (FC_WORK + 0x3B800u + MOVE14)
#define STACK_B (0x1800u - MOVE14 / 3u)                /* (used: about 500 bytes) */
#define TABS_AT (FC_WORK + 0x40000u)
#define LOW_TOP (FC_WORK + 0x62980u)             /* end of what was watched on the camera */
/* Before every start of an engine or of the DSP, by whomever, the firmware makes all four cores switch their data caches off, empty them and go on without for a moment (0x01280BE8), each at its own time.  Our workers run across that.  So that nothing can get lost:
   no line of 64 bytes is written by two cores (LINE, H3_APART, the lanes, whole rows of the table), but for next_piece, which goes to memory behind every step; and what one core writes for another lies in memory, not in a cache, when it is handed over */
#define LINE __attribute__((aligned(64)))
#define JOB ((struct h3_job *)JOB_AT)
#define TABS ((struct h3_tab *)TABS_AT)
#define TAB 0x0288E500u                 /* the blend's table */
#ifndef H7_LIMIT
#define H7_LIMIT 300u                   /* ticks for the workers to end what they have begun; the camera needs 5 to 50 ms for a mask, 0.2 s for the table */
#endif
#define THR_ID 0x2103Bu
#define FIRST_ 27u                      /* merge3's picture in A: rows of blocks 27 .. 548 */
#define ROWS_ 522u
#define CROP_ 78u                       /* the same in the 1.25x crop: rows 78 .. 497 */
#define PIECES 12u                      /* of the mask, of 6 tile rows each */
#define PIECE_ROWS 12u                  /* rows of q and qs in a piece */
typedef char chk1[(sizeof(struct h3_lane) <= LANE_B && LANES + 4u * LANE_B <= JOB_AT && JOB_AT + sizeof(struct h3_job) <= STACKS && STACKS + 3u * STACK_B <= TABS_AT && TABS_AT + sizeof(struct h3_tab) <= LOW_TOP && W_MM + MM_BYTES <= W_END) ? 1 : -1];
#if H7_DSP
typedef char chk2[(MM_A == A_AT && MM_M == W_MM && MM_ROWS == BH && MM_ROW == MM_PITCH) ? 1 : -1];
#endif

/* merge3's own flags and record */
#define M3(i) (((const volatile u32 *)M3_REC)[i])
enum { M3_MAGIC, M3_PASSES, M3_LENS, M3_BORDERS, M3_WINDOWS, M3_RESTS, M3_ODD, M3_WHY, M3_X0, M3_Y0, M3_W, M3_H, M3_A };

enum { H7_FUJI, H7_TABLE, H7_RUN, H7_OURS, H7_HIGH, H7_NOMAP };                 /* s.way: Fujifilm's stages; table ready; workers on the mask; our numbers, small E4 in the blend; our numbers, full-size E4; map left out */
enum { W_OK, W_MODE, W_RECORD, W_LIST, W_DEAD, W_MERGE3, W_SHAPE, W_THR, W_STACK, W_TABS, W_LATE, W_DSP, W_PASS, W_HIGH, W_MIX, W_NONE };
/* why not ours: 1 not a plain single still, 2 record of A, 3 a buffer of the camera's reaches into the table's place, 4 given up for this boot (h7.dead says why), 5 merge3 did not make its border / margin, 6 another picture in A than the one known,
   7 another threshold than 100, 8 the workers' stacks were not summed up behind the last photo (this photo is left to Fujifilm, the next is ours again) or have changed (dead), 9 our constants have changed (dead), 10 a worker did not answer (dead), 11 the DSP job (mm.why, mm.dead),
   12 the small E4, M or the full-size buffer of stage 0x82 is not as known, 13 (way 4) the map can reach 128, 14 the picture engine refused our blend, 15 no table for this photo */

#define RING 8u
/* read over USB behind the shot (shotcard.json, low_code symbols: h7) */
struct {
    u32 magic, version;                 /* 'HLO7'; 1 | variant << 8 */
    u32 seen;                           /* second passes of stage 0x7B that came by */
    u32 ways[6];                        /* photos by the way they took in the end (enum above; 1 and 2: given up on the way) */
    u32 why, which;                     /* of the last photo that was not ours, or not to the end */
    u32 dead;                           /* reason: nothing of ours any more until the next restart */
    u32 crew, codes;                    /* workers; create codes */
    u32 top_in, top_all;                /* largest number inside 26 x 18, and of all 32 x 20: from 128 on the full-size E4 is made */
    u32 cnt[4];                         /* tiles and blocks looked at, blocks whose pixels were read, groups of 4 pixels that needed E4 */
    u32 us_tabs;                        /* constants, once per boot */
    u32 us_prep, us_table, us_fill;     /* photo's thread, stage 0x7B: in front of the second pass; behind it, waiting for the table; the table's margins */
    u32 us_begin, us_mask, us_end, us_e4, us_blend;            /* 0x82: ranges, workers woken; 0x83: waiting for (helping) them; the rest; the full-size E4 made up for; 0x87 */
    u32 us_run;                         /* workers woken to mask complete, stages 0x80 / 0x81 inside */
    u32 share[4];                       /* pieces of the mask done by the photo's thread and each worker */
    u32 mix;                            /* what the engine said to our blend: 1 = done */
    u32 sum_stack;
    u32 first, rows;                    /* window of the table */
    u32 buf[6];                         /* A, small E4, M, full-size buffer, B, map */
    u32 rec[7];                         /* the record we gave stage 0x83 */
    u32 n;                              /* photos in the ring; the last is ring[(n - 1) % 8] */
    struct { u32 what, ctx, top, tick; } ring[RING];           /* way | why << 8 | number of the photo << 16 */
#if X_ANY
    u32 us_dsp, us_once;                /* X_BESIDE, beside the pass: until the DSP's job ran; constants and workers, once per boot */
    u32 busy;                           /* X_BESIDE: how often the DSP was at another job when ours should start (all photos) */
    u32 us_zero, us_early;              /* X_ZERO: stage 0x7F's zero map; X_RANGES: waiting for the ranges behind the pass that hides them */
#endif
#if X_RWBM
    u32 own, us_bands;                  /* photos whose blend was left out in stage 0x87; how long the map was looked through, table included */
#endif
#if X_12
    u32 maps, us_map;                   /* X_MAP: maps made by us; how long the last one took */
    u32 helps, us_help;                 /* X_HELP: pieces of the mask made beside the picture engine (all photos); how long the last one took */
    u32 backs, us_back;                 /* X_BACK: how often the DSP was given back inside the pass; when, from the start of the pass */
#endif
#if X_14
    u32 early, lens_ok, lens_no, lens_off;                  /* X_LENS: photos whose 7B was called early; pass proven; pass made again; how many of those until it is switched off (3) */
    u32 lens_why;                       /* the last one that was not proven or not begun: 2 no strips in 0.2 s, 3 A, 0x100 | strip, 0x200 | word of the record */
    u32 proofs, lens_bad;               /* passes compared with the old way; of those different: 0, or the switch is off */
    u32 lens_else, else_at;             /* photos of ours that were developed into a place where the ARM cannot see, or with another record: the old way; the last such place */
    u32 t_dev, t_7b, t_pass, t_end;     /* us: start of the development (kernel's clock); behind it: 7B is there, its pass runs, the pass is over */
    u32 strip[13];                      /* behind t_pass, 8 us: low half, strip of the development seen done (0: before the pass began); high half, the same strip of A seen done (0: not looked for any more) */
    u32 margin[8];                      /* 8 us, the last photos (early & 7): least time between strip j of the development seen done and strip j - 2 of A; 0xFFFF: none seen, the development was over */
    u32 skipped;                        /* photos of ours that were not called early, because the one before had not come to its 7B yet */
    u32 highs, node_bits;               /* photos of ours with a number of 128 or more whose map stays below; every bit that a sample of the first pass of the last photo with such a number had */
    u32 twopass;                        /* photos of ours that the RAW engine makes in two passes: the old way, no try of the three used up */
    u32 high2, high2_why, squares, us_fix, fix_why;                /* photos whose map reaches 128 and that are ours all the same; why the last one was not: 1 too many squares, 2 E2 is not kept, or not there; squares of the last one; us for them; why its squares were not made: 1 no whole job, 2 a picture is not where it was; 3: made, by one core; 4: stage 0x88 has not come to them */
#endif
} h7 = {.magic = 0x374F4C48u, .version = 1u | (H7_DSP << 8) | (X_BESIDE | X_FILL << 1 | X_RANGES << 2 | X_ZERO << 3 | X_RWBM << 4 | X_MAP << 5 | X_HELP << 6 | X_BACK << 7 | X_LENS << 8) << 16};

/* the photo that is on our way */
static struct { u32 ctx, no, way, why, first, odd, windows, rests, t_run; u32 s4[7], e4[7], zero[7], mode;
#if X_BESIDE
    u32 a[7], began, fed;               /* A's record as stage 0x7B had it; the DSP's job was started; the workers were sent */
#endif
#if X_RANGES
    u32 ranges;                         /* the ranges of all tiles are there, made from the M that JOB->m names */
#endif
#if X_MAP
    u32 map;                            /* where we made this photo's map in stage 0x85, 0 = we did not */
#endif
#if X_BACK
    u32 back, back_r;                   /* the DSP was given back beside the pass; what mm_finish said */
#endif
} s;
static u32 tabs_done, stack_sum;
#if X_BESIDE
#if X_HELP
static volatile u32 help;               /* the task that makes a piece of the mask beside the next pass of the picture engine it starts, 0 = nobody.  Written by that task only */
#endif
static volatile u32 due;                /* the task that has something to do beside the next pass of the resize engine it starts (its control block), 0 = nobody.  Written by that task only */
#endif

/* ---- time, caches, sums (halo3.c) */
SMALL static u32 now(void) {                  /* microseconds since the start of the kernel, modulo 2^32 */
    u32 k, v, n = 0;
    do { k = KTICK; TIMER(7, &v); } while (k != KTICK && ++n < 4u);
    if (v > 540000u) v = 540000u;
    v = 540000u - v;
    if (v < 540u && KTICK == k) {       /* just reloaded: has the tick's interrupt been served already? */
        u32 w = 540000u - v;
        for (n = 0; n < 2000u && KTICK == k; n++) { TIMER(7, &w); if (w < 540000u - 1080u) break; }
        k = KTICK; v = w > 540000u ? 0 : 540000u - w;
    }
    return k * 10000u + (u32)((unsigned long long)v * 79536432u >> 32);
}
SMALL static void dc_ci(u32 a, u32 n) {
    u32 e = a + n;
    for (a &= ~63u; a < e; a += 64u) __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" ::"r"(a) : "memory");       /* DCCIMVAC */
    dsb();
}
SMALL static u32 sum(u32 a, u32 n) {    /* one-to-one in every word; as it stands in memory, not in a cache */
    const u32 *p = (const u32 *)a, *e = (const u32 *)(a + n);
    u32 h = 0x811C9DC5u;
    dc_ci(a, n);
    while (p < e) { __asm__("eor %0, %1, %0, ror #27" : "+r"(h) : "r"(*p++)); h *= 0x9E3779B1u; }
    return h;
}
static u32 core_id(void) { u32 v; __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(v)); return v & 3u; }
NOINL static u32 no(u32 why, u32 which) { s.why = h7.why = why; h7.which = which; return 0; }              /* about the photo in `s`.  (h7.why can be overwritten by a second photo that is refused in between: prep) */
static u32 dead(u32 why, u32 which) { if (!h7.dead) h7.dead = why; return no(why, which); }
static u32 number(u32 ctx) { return *(const volatile u16 *)(ctx + 0x3Cu); }
static u32 mine(u32 ctx, u32 way) { return s.way == way && s.ctx == ctx && s.no == number(ctx); }
SMALL static void end(u32 way) {        /* this photo's way is decided: into the record */
    u32 i = h7.n++ % RING;
    s.way = way;
    h7.ways[way]++;
    h7.ring[i].what = way | (way == H7_OURS ? 0 : s.why) << 8 | s.no << 16;
    h7.ring[i].ctx = s.ctx;
    h7.ring[i].top = way >= H7_OURS ? h7.top_all : 0;
    h7.ring[i].tick = KTICK;
}

/* ---- the three workers: halo3.c's (clst_cpu.c's pattern, camera-proven): one on each core but the caller's, the caller's priority but never more urgent than 6, slices of one tick */
#if X_ANY
enum { K_PREP, K_MASK, K_FILL, K_RANGES, K_ZERO, K_BANDS, K_MAP, K_FIX };
#else
enum { K_PREP, K_MASK };
#endif
static struct worker { u32 tcb[64], start[8], core; } LINE wk[3];
static u32 sems[16] LINE;                                      /* two semaphores: the kernel writes them, on any core */
#define ready_sem (&sems[0])
#define done_sem (&sems[8])
static u32 crew_out, crew_tried;                               /* crew_out: woken and not yet waited for */
/* all that goes between the photo's thread and the workers but for the pictures.  Filled in crew_go (tabs_bad: prep) before anybody is woken, so what lies there after a restart does not matter */
struct cross {
    u32 kind, pieces, first, end, s4;   /* read by the workers, written by the photo's thread only */
    volatile u32 stop;                  /* the same: no worker takes or stores another piece */
#if X_ZERO
    u32 at, bytes;                      /* the zero map */
    u32 room1[8];
#else
    u32 room1[10];
#endif
    u32 next_piece, room2[15];          /* the one line that all of them write */
    volatile u32 tabs_bad; u32 room3[15];                      /* written by the worker that found our constants changed */
};
#define run (*(struct cross *)CROSS_AT)
#define LANE(k) ((struct h3_lane *)(LANES + (k) * LANE_B))
#define OWN(k) ((volatile u32 *)(LANES + (k) * LANE_B + LANE_B - 64u))            /* the lane's last line, written by its own core: [0] pieces of the mask done */
typedef char chk3[(PIECE_ROWS * sizeof JOB->q[0] % 64u == 0 && PIECE_ROWS * sizeof JOB->qs[0] % 64u == 0 && __builtin_offsetof(struct h3_job, q) % 64u == 0 && __builtin_offsetof(struct h3_job, qs) % 64u == 0
                   && JOB_AT + sizeof(struct h3_job) <= CROSS_AT && CROSS_AT + sizeof(struct cross) <= MM_FLAG_AT && MM_FLAG_AT + 64u <= STACKS && !((MM_FLAG_AT | LANES | LANE_B | JOB_AT | CROSS_AT | sizeof(struct cross) | sizeof(struct worker) | STACKS | STACK_B | W_MM | MM_PITCH) & 63u) && sizeof(struct h3_lane) <= LANE_B - 64u && __builtin_offsetof(struct h3_lane, tile_row) >= LANE_B - 128u) ? 1 : -1];
SMALL static void lane_out(u32 k) { dc_ci((u32)OWN(k) - 64u, 128u); }             /* the lane's counts and OWN to memory */

#if !H7_DSP
#define T_PIECE 6u                      /* rows of the table in a piece */
static inline u32 over(u32 a, u32 b) { u32 r; __asm__("uqsub8 %0, %1, %2" : "=r"(r) : "r"(a), "r"(b)); return r; }                /* a - b in every byte, not below 0.  Same instruction group as uhadd8, which has run on the camera: a core has all of them or none */
static inline u32 more(u32 a, u32 b) { return a + over(b, a); }                /* larger / smaller of two, in every byte: no carry from byte to byte */
static inline u32 less(u32 a, u32 b) { return a - over(a, b); }
/* a block's share of one picture row, 4 words Y0 Y1 Cb Cr at q: hi, lo = largest and smallest so far, in four columns of two */
#define ROW8 "ldm %0, {r4, r5, r6, r8}\n add %0, %0, %3\n pkhbt r4, r4, r5, lsl #16\n pkhbt r6, r6, r8, lsl #16\n uqsub8 r5, r4, %1\n uqsub8 r8, %2, r4\n add %1, %1, r5\n sub %2, %2, r8\n uqsub8 r5, r6, %1\n uqsub8 r8, %2, r6\n add %1, %1, r5\n sub %2, %2, r8\n"
NOINL static void table_rows(u32 k, u32 y, u32 e) {            /* smallest / largest A of the blocks of rows y .. e - 1, by lane k's core */
    const u32 whole = !run.first;
    u8 *d = (u8 *)LANE(k);
    for (; y < e; y++) {
        const u32 a = A_AT + 8u * y * A_PITCH, x0 = whole ? 0 : 24u, x1 = whole ? BW : 808u;
        u32 x, n, i;
        for (n = 0; n < 8u; n++) dc_ci(a + n * A_PITCH + 16u * x0, 16u * (x1 - x0));             /* the engine writes past the caches */
        for (x = x0; x < x1; x++) {     /* a block: 8 rows of 4 words Y0 Y1 Cb Cr */
            const u32 *q = (const u32 *)(a + 16u * x);
            u32 lo = ~0u, hi = 0;
            if (!(x & 3u)) for (n = 0; n < 8u; n++) pld((const u8 *)q + n * A_PITCH + 192u);
            __asm__(ROW8 ROW8 ROW8 ROW8 ROW8 ROW8 ROW8 ROW8 : "+r"(q), "+r"(hi), "+r"(lo) : "r"(A_PITCH) : "r4", "r5", "r6", "r8", "memory");
            hi = more(hi, hi >> 16); hi = more(hi, hi >> 8);   /* what is in the low byte counts */
            lo = less(lo, lo >> 16 | 0xFFFF0000u); lo = less(lo, lo >> 8 | 0xFF000000u);
            i = 32u * (x >> 4) + (x & 15u);
            d[i] = (u8)lo;
            d[i + 16u] = (u8)hi;
        }
        if (run.stop) return;           /* given up: A, and with it this place, may be somebody else's soon */
        for (i = 0; i < MM_PITCH / 4u; i++) ((u32 *)(W_MM + y * MM_PITCH))[i] = ((const u32 *)(const void *)d)[i];
        dc_ci(W_MM + y * MM_PITCH, MM_PITCH);                  /* no line of ours stays in a cache: it could fall on somebody else's picture once A is given back */
    }
}
#endif
#if X_FILL
#define FILLS 8u                        /* 0: the rows above the picture, 1: below it, 2 .. 7: 87 of the DSP's rows each, their left and right ends */
#if X_14
/* clst-all18: the picture in A is 6252 x 4176 or, in the 1.25x crop, 5016 x 3352 (electronic shutter: 5004 x 3352), always in the middle.  All of it follows from its corner x0, y0 (merge3's, handed over in run.at, run.bytes) and the first row of blocks that is right
 * as the DSP made it (run.first).  Right are the blocks that lie wholly in the picture or in the border that merge3 makes in front of the second pass: from column (x0 & ~7) - 8 and row (y0 & ~3) - 4 of A on, and the same on the other side:
 *     x0, y0     first row of blocks   rows a piece   first column of blocks
 *     202, 216   27                    87             24
 *     820, 628   78                    70             101
 *     826, 628   78                    70             102 */
SMALL static void sides18(u8 *row) {    /* one row of the table: the columns outside = the outermost one that is right */
    u32 l = (run.at >> 3) - 1u, k, i;
    for (k = 0; k < 2u; k++, row += 16u) {                     /* smallest, largest */
        const u32 r = BW - 1u - l;
        const u32 a = row[2u * (l & ~15u) + (l & 15u)], b = row[2u * (r & ~15u) + (r & 15u)];
        for (i = 0; i < l; i++) { u32 x = BW - 1u - i; row[2u * (i & ~15u) + (i & 15u)] = (u8)a; row[2u * (x & ~15u) + (x & 15u)] = (u8)b; }
    }
}
SMALL static void margins(u32 c) {      /* in pieces: every piece writes whole rows of the table (26 lines) that no other one touches */
    const u32 f = run.first, q = f == FIRST ? 87u : 70u;
    u32 y = c < 2u ? c * (BH - f) : f + q * (c - 2u), n = c < 2u ? f : q, i, j;
#else
SMALL static void margins(u32 c) {      /* h3_fill's work in pieces: every piece writes whole rows of the table (26 lines) that no other one touches */
    u32 y = c < 2u ? c * (LAST + 1u) : FIRST + 87u * (c - 2u), n = c < 2u ? FIRST : 87u, i, j;
#endif
    u8 *d;
    __asm__("" : "+r"(y), "+r"(n));     /* (so that the compiler does not know them to be small: it would take smulbb, which no card of ours has run) */
    d = (u8 *)(W_MM + y * MM_PITCH);
    if (c < 2u) {                       /* one picture row stands for all: its table row, then copies */
#if X_14
        const u32 a = A_AT + (c ? A_ROWS - 1u - run.bytes : run.bytes) * A_PITCH;        /* the picture's first, last row */
#else
        const u32 a = A_AT + (c ? LOW_ROW : TOP_ROW) * A_PITCH;
#endif
        dc_ci(a, A_PITCH);              /* the engine wrote it */
        if (run.stop) return;           /* given up: A, and with it this place, may be somebody else's soon */
#if X_14
        one_row(d, (const u8 *)a);
        sides18(d);
#else
        one_row(d, (const u8 *)a);
#endif
        for (j = 1; j < n && !run.stop; j++) for (i = 0; i < MM_PITCH / 4u; i++) ((u32 *)(void *)(d + j * MM_PITCH))[i] = ((const u32 *)(const void *)d)[i];
#if X_14
    } else for (j = 0; j < n && !run.stop; j++) sides18(d + j * MM_PITCH);
#else
    } else for (j = 0; j < n && !run.stop; j++) sides(d + j * MM_PITCH);
#endif
    dc_ci((u32)d, n * MM_PITCH);        /* no line of ours stays in a cache */
}
typedef char chk18[(CROP_ + 70u * (FILLS - 2u) == BH - CROP_ && BW == 832u && BH == 576u && LOW_ROW == A_ROWS - 1u - TOP_ROW && !(BW & 15u)) ? 1 : -1];
typedef char chk4[(FIRST == FIRST_ && LAST + 1u == FIRST_ + ROWS_ && BH - LAST - 1u == FIRST && FIRST + 87u * (FILLS - 2u) == LAST + 1u) ? 1 : -1];
#endif
#if X_ZERO
#define ZEROS 0x10000u                  /* bytes in a piece */
SMALL static void zeros(u32 c) {
    u32 a = run.at + c * ZEROS, e = run.at + run.bytes, n;
    if (e - a > ZEROS) e = a + ZEROS;
    while (a < e && !run.stop) {        /* (4 KB at a time: a worker that was given up writes no further, the buffer may be somebody else's soon) */
        n = e - a > 4096u ? 4096u : e - a;
        __asm__ volatile("mov r4, #0\n mov r5, #0\n mov r6, #0\n mov r7, #0\n mov r8, #0\n mov r9, #0\n mov r10, #0\n mov ip, #0\n 1: stmia %0!, {r4-r10, ip}\n subs %1, %1, #32\n bne 1b"
            : "+r"(a), "+r"(n)::"r4", "r5", "r6", "r7", "r8", "r9", "r10", "ip", "cc", "memory");
    }
}
#endif
#if X_RWBM
#define BANDS 36u
#define LINES ((volatile u32 *)JOB->q)  /* one line of 64 bytes per band.  The mask is long done in stage 0x87, and nobody needs its rows any more */
typedef char chk5[(sizeof JOB->q >= 64u * BANDS && X_ZERO && RWBM_BANDS == BANDS && RWBM_PITCH_MAP <= LANE_B) ? 1 : -1];
#endif
#if X_14
/* ==== clst-all17: the squares of O whose halo our DSP words cannot make.
 * n = the first pass of the map, 208 x 144 nodes, one for 32 x 32 pixels.  The DSP gets the map that comes of min(n, 127).  A node of 128 or more changes the map's samples up to 11 to either side and no other, so the picture 48 pixels to either side:
 * the squares of 32 x 32 pixels around it and around its eight neighbours.  These squares (and only these) are made here, from the picture A, E3, small E4, E2, the numbers and the curve, and written into O when the DSP is through.
 * Square r, c: rows 32 r - 16 .. 32 r + 15, columns the same.  r 1 .. 143, c 1 .. 207: 16 rows and columns at the very edge of the buffer are left out; the photo lies 200 and more inside.
 * B = e3 + (((p - e3) w + 64) >> 7);  map m < 128: p = small E4 x8, w = m;  m >= 128: p = E2 x8, w = 256 - m [hw, m 128 .. 170] */
#define NODES ((u8 *)JOB->q + 64u * BANDS)      /* behind LINES, in the mask's rows, which nobody needs behind stage 0x83 */
#define M12_NODES 2496u                 /* struct m12, n: where g12_map leaves the nodes (the guard's text asserts it) */
#define E2_PLAN 0x025F493Cu             /* the buffer plan's word for E2, which must be kept to the end of stage 0x88 */
#define FLAT _Pragma("clang loop unroll(disable)")      /* room */
struct w17 { u8 on[212], m[9][12], h[11][32], g[12], e3[32][32], p[2][32][32]; u32 o[16]; };              /* a core's own room, in its lane */
static struct { u32 ctx, no, at[4], room[10]; } fx LINE;         /* the photo that has such squares; E3, small E4, E2, O */
typedef char chk17[(sizeof(struct w17) <= LANE_B - 128u && 64u * BANDS + 144u * 208u <= __builtin_offsetof(struct h3_job, m2) - __builtin_offsetof(struct h3_job, q) && sizeof(fx) == 64u && !(__builtin_offsetof(struct w17, on) & 3u)) ? 1 : -1];
static const u16 x4_17[4][4] = {{148, 728, 148, 0}, {54, 662, 306, 2}, {14, 498, 498, 14}, {2, 306, 662, 54}};
/* E2 x8: the wider low pass (30, 26, 15, 6, 2) / 128, one of 426 that fit */
static const u16 e2_17[8][4] = {{82, 860, 82, 0}, {33, 830, 161, 0}, {10, 748, 266, 0}, {2, 636, 386, 0}, {0, 512, 512, 0}, {0, 386, 636, 2}, {0, 266, 748, 10}, {0, 161, 830, 33}};
/* the map's own enlargement on the nodes r - 1, r, r + 1: samples 8 r - 4 .. 8 r + 4 */
static const u16 k17[9][3] = {{512, 512, 0}, {386, 636, 2}, {266, 748, 10}, {162, 828, 34}, {83, 858, 83}, {34, 828, 162}, {10, 748, 266}, {2, 636, 386}, {0, 512, 512}};

/* which squares of row r must be made; how many */
SMALL static u32 on17(u32 r, u8 *on) {
    const u32 *a = (const u32 *)(const void *)(NODES + 208u * (r - 1u)), *d = a + (r < 143u ? 104u : 52u);          /* (below the last row it stands again) */
    u32 i, n = 0, v = 0, w;
    FLAT for (i = 0; i < 52u; i++) ((u32 *)(void *)on)[i] = a[i] | a[i + 52u] | d[i];
    on[208] = 0;
    FLAT for (i = 0; i < 208u; i++) { w = on[i]; on[i] = (u8)((v | w | on[i + 1u]) >> 7); if (i) n += on[i]; v = w; }
    on[0] = 0;
    return n;
}
/* 32 x 32 samples of the luma of a small picture (Y0 Y1 Cb Cr), 1 << sh to a node: across, then down, each rounded */
NOINL static void grow17(struct w17 *w, u8 *o, u32 pic, u32 pitch, u32 r, u32 c, u32 sh, const u16 (*t)[4]) {
    const u32 n = (32u >> sh) + 3u, x0 = ((32u * c - 16u) >> sh) - 1u, ph = (1u << sh) - 1u;
    u32 i, j;
    pic += (((32u * r - 16u) >> sh) - 1u) * pitch;
    for (j = 0; j < n; j++, pic += pitch) {
        const u8 *q = (const u8 *)pic;
        dc_ci((pic + 2u * x0) & ~63u, 128u);                   /* the engine wrote it */
        for (i = 0; i < n; i++) w->g[i] = q[2u * (x0 + i) - ((x0 + i) & 1u)];
        for (i = 0; i < 32u; i++) { const u16 *v = t[i & ph]; q = w->g + (i >> sh); w->h[j][i] = (u8)((v[0] * q[0] + v[1] * q[1] + v[2] * q[2] + v[3] * q[3] + 512u) >> 10); }
    }
    for (j = 0; j < 32u; j++) {
        const u16 *v = t[j & ph];
        const u32 v0 = v[0], v1 = v[1], v2 = v[2], v3 = v[3];
        const u8 *q = w->h[j >> sh];
        for (i = 0; i < 32u; i++, q++) *o++ = (u8)((v0 * q[0] + v1 * q[32] + v2 * q[64] + v3 * q[96] + 512u) >> 10);
    }
}
/* B's luma of square r, c -> w->e3 */
NOINL static void b17(struct w17 *w, u32 r, u32 c) {
    const u8 *n = NODES + 208u * (r - 1u) + c - 1u;
    const u32 e = c < 207u ? 2u : 1u;
    u32 x, y, v, lo = 255u, hi = 0;
    FLAT for (y = 0; y < 3u; y++) {
        FLAT for (x = 0; x < 9u; x++) w->h[y][x] = (u8)((k17[x][0] * n[0] + k17[x][1] * n[1] + k17[x][2] * n[e] + 512u) >> 10);
        if (y == 0 || r < 143u) n += 208u;
    }
    FLAT for (y = 0; y < 9u; y++) FLAT for (x = 0; x < 9u; x++) {
        v = (k17[y][0] * w->h[0][x] + k17[y][1] * w->h[1][x] + k17[y][2] * w->h[2][x] + 512u) >> 10;
        w->m[y][x] = (u8)v;
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
    grow17(w, w->e3[0], fx.at[0], 3328u, r, c, 2u, x4_17);
    if (lo < 128u) grow17(w, w->p[0][0], fx.at[1], 1664u, r, c, 3u, (const u16 (*)[4])TABS->vp);
    if (hi >= 128u) grow17(w, w->p[1][0], fx.at[2], 1664u, r, c, 3u, e2_17);
    for (y = 0; y < 32u; y++) {
        const u8 *a = w->m[y >> 2];
        const u32 f = y & 3u;
        FLAT for (x = 0; x < 32u; x++) {                            /* the map x4: straight lines, across, then down, each cut */
            const u8 *q = a + (x >> 2);
            const u32 g = x & 3u;
            i32 s = w->e3[y][x], m = (i32)((((q[0] * (4u - g) + q[1] * g) >> 2) * (4u - f) + ((q[12] * (4u - g) + q[13] * g) >> 2) * f) >> 2);
            i32 p = m < 128 ? w->p[0][y][x] : w->p[1][y][x];
            if (m >= 128) m = 256 - m;
            w->e3[y][x] = (u8)(s + (((p - s) * m + 64) >> 7));
        }
    }
}
/* half a line's words into O, or nothing: 0 = given up.  No interrupt between the look at `stop` and the last store: a worker that was held up for seconds cannot be held up in here, so some microseconds behind `stop` no worker writes into O any more */
NOINL static u32 put17(u32 *o, const u32 *l, const volatile u32 *stop) {
    u32 i, psr, go;
    __asm__ volatile("mrs %0, cpsr\n cpsid i" : "=r"(psr)::"memory");
    go = !*stop;
    if (go) {
        dc_ci((u32)o, 64u);             /* half of either line stays as the DSP wrote it: it must come from memory */
        FLAT for (i = 0; i < 16u; i++) o[i] = l[i];
        dc_ci((u32)o, 64u);
    }
    __asm__ volatile("msr cpsr_c, %0" ::"r"(psr) : "memory");
    return go;
}
/* O of square r, c: what the CLST job makes of A, B and the curve; colour is A's */
NOINL static void o17(struct w17 *w, u32 r, u32 c, const volatile u32 *stop) {
    const u8 *cv = (const u8 *)0x02885590u, *b = w->e3[0];
    u32 a = A_AT + (32u * r - 17u) * A_PITCH + 64u * c - 32u, o = fx.at[3] + (32u * r - 16u) * A_PITCH + 64u * c - 32u, y, j, k;
    for (y = 0; y < 34u; y++) dc_ci(a + y * A_PITCH - 32u, 128u);                 /* the engine wrote it */
    for (y = 0; y < 32u; y++, a += A_PITCH, o += A_PITCH) {
        for (j = 0; j < 16u; j++) {
            const u8 *u = (const u8 *)a + 4u * j, *q = u + A_PITCH, *d = q + A_PITCH;
            const i32 cb = q[2] - 128, cr = q[3] - 128;
            i32 m = (1436 * cr + 512) >> 10, t = (-352 * cb - 731 * cr + 512) >> 10;
            u32 out = *(const u32 *)(const void *)q & 0xFFFF0000u;
            if (t > m) m = t;
            t = (1814 * cb + 512) >> 10;
            if (t > m) m = t;
            FLAT for (k = 0; k < 2u; k++) {  /* the samples lie at 4 j, 4 j + 1: two to the left of the first one is -4, one to the left -3; for the second one -3 and 0 */
                const i32 l2 = k ? -3 : -4, l1 = k ? 0 : -3, r1 = k ? 4 : 1, r2 = k ? 5 : 4, y0 = q[k];
                i32 s = 2 * (y0 + q[l1] + q[r1] + u[k] + d[k]) + q[l2] + q[r2] + u[l1] + u[r1] + d[l1] + d[r1], v = y0 + m;
                s = (s >> 4) - *b++;
                if (s > 20) s = (s + 20) >> 1; else if (s < -20) s = (s - 20) >> 1;
                v = cv[v < 0 ? 0 : v > 255 ? 255 : v];
                s = ((v - ((v & 128) << 1)) * s) >> 7;         /* the curve has signs */
                s = y0 + (s > 0 ? s - 1 : s < 0 ? s + 1 : 0);
                out |= (u32)(s < 0 ? 0 : s > 255 ? 255 : s) << 8u * k;
            }
            w->o[j] = out;
        }
        if (!put17((u32 *)o, w->o, stop)) return;
    }
}
/* one row of squares, by lane k's core: no two rows share a line of O */
SMALL static void row17(u32 k, u32 r, const volatile u32 *stop) {
    struct w17 *w = (struct w17 *)LANE(k);
    u32 c;
    if (!on17(r, w->on)) return;
    for (c = 1; c < 208u; c++) if (w->on[c]) {
        if (*stop) return;              /* given up: O may be somebody else's soon */
        b17(w, r, c);
        o17(w, r, c, stop);
    }
}
#endif
SMALL static void piece(u32 k, u32 c) {
#if X_14
    if (run.kind == K_FIX) { row17(k, 1u + c, &run.stop); return; }
#endif
#if X_RWBM
#if X_MAP
    if (run.kind == K_MAP) { MAP12(run.at, &JOB->m3[0][0], c, LANE(k), LINES, &run.stop); return; }
#endif
    if (run.kind == K_BANDS) { BAND10(run.at, c, (u32 *)LANE(k), LINES + 16u * c); return; }
#endif
#if X_FILL
    if (run.kind == K_FILL) { margins(c); return; }
#endif
#if X_ZERO
    if (run.kind == K_ZERO) { zeros(c); return; }
#endif
#if X_RANGES
    if (run.kind == K_RANGES) {
        dc_ci((u32)JOB->m, 208u * TH);  /* the engine wrote it */
        h3_begin(JOB, LANE(k));
        dc_ci(JOB_AT, __builtin_offsetof(struct h3_job, q));    /* handed over: the ranges of the tiles */
        lane_out(k);
        return;
    }
#endif
    if (run.kind == K_MASK) {
        u32 y = 48u * c, a = y < 2u ? 0 : y - 2u, e = y + 51u > BH ? BH : y + 51u;
        dc_ci(run.s4 + a * 1664u, (e - a) * 1664u);            /* the rows of the small E4 this piece reads: the engine wrote them */
        h3_chunk(JOB, LANE(k), 6u * c, 6u * c + 6u);
        OWN(k)[0]++;
        dc_ci((u32)JOB->q[PIECE_ROWS * c], PIECE_ROWS * sizeof JOB->q[0]);        /* handed over: h3_end reads them on another core */
        dc_ci((u32)JOB->qs[PIECE_ROWS * c], PIECE_ROWS * sizeof JOB->qs[0]);
        lane_out(k);
    } else if (!c) {
        if (sum((u32)TABS, sizeof *TABS & ~3u) != H7_TABS_SUM) { run.tabs_bad = 1; dc_ci((u32)&run.tabs_bad, 4u); }
    }
#if H7_DSP
    else dc_ci(A_AT + (c - 1u) * 192u * A_PITCH, 192u * A_PITCH);                 /* what the workers read of A later must come from memory, where the engine put it: lines of the photo before may still be in the caches */
#else
    else {
        u32 y = run.first + T_PIECE * (c - 1u), e = run.end;
        table_rows(k, y, y + T_PIECE < e ? y + T_PIECE : e);
    }
#endif
}
NOINL static void work(u32 k) {
    u32 c;
    while (!run.stop) {                 /* (at most `pieces` rounds) */
        c = __atomic_fetch_add(&run.next_piece, 1u, __ATOMIC_ACQ_REL);
        dc_ci((u32)&run.next_piece, 4u);                       /* a core without its cache counts on in memory.  Should it still find an old number, a piece is made twice: the same numbers once more */
        if (c >= run.pieces) return;
        piece(k, c);
    }
}
static void crew_main(u32 k) {
    struct worker *w = &wk[k];
    TX_CORE_EXCLUDE(w->tcb, 0xFu & ~(1u << w->core));
    TX_SEM_CEIL_PUT(ready_sem, 0xFFFFFFFFu);
    for (;;) {                          /* a thread's life: it sleeps on its semaphore until the next run */
        TX_SEM_GET(w->start, 0xFFFFFFFFu);
        dmb();
        work(1u + k);
        dmb();
        TX_SEM_CEIL_PUT(done_sem, 0xFFFFFFFFu);
    }
}
SMALL static void crew_make(void) {
    static const char name[3][8] = {"halo7_1", "halo7_2", "halo7_3"};
    u32 me = core_id(), prio = R32((u32)TX_IDENTIFY() + 0x2Cu), c, k = 0, n = 0, r;
    crew_tried = 1;
    if (prio > 31u || prio < 6u) prio = 6u;
    if (TX_SEM_CREATE(done_sem, name[0], 0) || TX_SEM_CREATE(ready_sem, name[1], 0)) { h7.codes = 0xEEu; return; }      /* no workers: the photo's thread does all of it, slowly */
    for (c = 0; c < 4u && k < 3u; c++) {
        if (c == me) continue;
        wk[k].core = c;
        dc_ci((u32)&wk[k].core, 4u);    /* handed over */
        if (TX_SEM_CREATE(wk[k].start, name[k], 0)) { h7.codes |= 0xE0u << 8u * k; break; }
        r = TX_THREAD_CREATE(wk[k].tcb, name[k], crew_main, k, (void *)(STACKS + k * STACK_B), STACK_B, prio, prio, 1u, 1u);
        h7.codes |= (r & 255u) << 8u * k;
        if (r) break;
        k++;
    }
    for (c = 0; c < k; c++) n += TX_SEM_GET(ready_sem, 100u) == 0;
    if (n == k && k == 3u) h7.crew = 3u; else if (k) dead(W_LATE, 0x100u | n);       /* one that came late could still start */
}
SMALL static void crew_go(u32 what, u32 n) {
    u32 i;
    run.kind = what; run.pieces = n; run.first = s.first; run.end = s.first + h7.rows; run.s4 = s.s4[1]; run.stop = 0; run.next_piece = 0;
    dc_ci((u32)&run, sizeof run);
    crew_out = h7.crew;
    for (i = 0; i < h7.crew; i++) TX_SEM_CEIL_PUT(wk[i].start, 0xFFFFFFFFu);
}
SMALL static u32 crew_wait(u32 help) {  /* 1 = every piece is done.  0: a worker did not answer: nothing of ours is touched again in this boot */
    u32 i, ok = 1, d, t0;
    if (help) work(0);
    for (t0 = KTICK, i = 0; i < crew_out; i++) { d = KTICK - t0; if (TX_SEM_GET(done_sem, d < H7_LIMIT - 1u ? H7_LIMIT - d : 1u)) ok = 0; }
    dmb();
    crew_out = 0;
    if (!ok) { run.stop = 1; dc_ci((u32)&run.stop, 4u); dead(W_LATE, run.kind); }
    return ok;
}
static u32 asleep(void) {               /* all workers wait on their semaphore (ThreadX: state 6): their stacks stand still */
    u32 i;
    for (i = 0; i < h7.crew; i++) if (*(volatile u32 *)&wk[i].tcb[0x30 / 4] != 6u) return 0;
    return 1;
}

static void give_up(void) {             /* the last photo on our way was given up between two stages (the camera's own error path): its workers may still be at it */
    if (crew_out) { run.stop = 1; dc_ci((u32)&run.stop, 4u); crew_wait(0); }
    if (s.way == H7_TABLE || s.way == H7_RUN) { s.why = h7.why = W_NONE; end(s.way); }
    s.way = H7_FUJI;
}

/* ---- stage 0x7B */
static u32 ours_place(u32 a, u32 n) { return a < W_END && W_MM < a + n; }
SMALL static u32 list_ok(u32 at, u32 count) {                  /* no buffer in a list of the camera's (36 bytes each, filled from the front) reaches into the table's place */
    u32 i, n;
    if (count > 0x200u) return 0;
    for (i = 0; i < count; i++, at += 36u) {
        n = R32(at) >> 16 & 255u;                               /* its kind.  FUN_0219B208 leaves the address unset (whatever its stack held) for a kind without a table of places: it only counts them, as in a burst (kind 7) */
        if (n < 0x19u && !R32(0x025D3CD8u + n * 0x14u + 8u)) continue;
        n = R32(at + 0x14u) * R32(at + 0x1Cu);                 /* pitch x rows, or, without them, the size: as FUN_0219A0xx takes it */
        if (!n) n = R32(at + 0x10u);
        if (ours_place(R32(at + 0xCu), n)) return 0;
    }
    return 1;
}
#if X_BESIDE
SMALL static u32 prep(u32 ctx, const u32 *a) {                 /* 1 = one of ours: the rest is done beside the pass (beside) */
#else
SMALL static u32 prep(u32 ctx, const u32 *a) {                 /* 1 = the table is on its way */
#endif
#if X_14
    const u32 mode = R8(ctx + 0x5B0u), plain = mode == 0x2Cu ? 0 : mode - 0x21u;         /* exposure mode: 0x21 P, 0x22 S, 0x23 A, 0x24 M; HDR 0x2C: its three exposures are one picture by now, at A's usual place since a word of our own; filters and the rest are not ordinary stills (halo2.c) */
#else
    const u32 plain = (u32)R8(ctx + 0x5B0u) - 0x21u;           /* exposure mode: 0x21 P, 0x22 S, 0x23 A, 0x24 M; HDR 0x2C, filters and the rest are not ordinary stills (halo2.c) */
#endif
#if X_14
    u32 lens, first;
#else
    u32 lens;
#endif
    if (s.ctx == ctx) {                 /* the same place in memory once more: the photo that had it was given up between two stages.  Whatever this one is, it is not that one */
        give_up();
        s.ctx = 0;
    }
    if (a[1] != A_AT || a[3] != A_PITCH || a[4] != A_PITCH || a[5] != A_ROWS) { h7.why = W_RECORD; h7.which = a[1]; return 0; }          /* nothing of `s` is touched: another photo may be on our way */
    /* from here on this photo is the only one with A at A_AT, so `s`, the table's place, the workers and the low RAM are its own */
    if (s.ctx) give_up();
    s.ctx = ctx; s.no = number(ctx); s.way = H7_FUJI;
    if (h7.dead) return no(W_DEAD, h7.dead);
    if (plain > 3u || R8(ctx + 0x5ACu) > 1u || R8(ctx + 0x3Bu) || R8(ctx + 0x617u)) return no(W_MODE, R8(ctx + 0x5B0u) | (u32)R8(ctx + 0x5ACu) << 8 | (u32)R8(ctx + 0x3Bu) << 16 | (u32)R8(ctx + 0x617u) << 24);
    if ((SETTING(THR_ID) & 255u) != THR) return no(W_THR, SETTING(THR_ID));
    if (!R32(M3_READY) || M3(M3_A) != A_AT) return no(W_MERGE3, M3(M3_WHY));
    lens = R32(M3_FILL);                /* 0: no lens to correct, the engine's own margin is right and complete */
#if X_14
    {   /* the three shapes that are known: the whole sensor, the 1.25x crop, the same with the electronic shutter */
        const u32 x = M3(M3_X0), y = M3(M3_Y0), w = M3(M3_W), h = M3(M3_H);
        first = lens ? FIRST_ : 0;
        if (lens && y == 628u && h == 3352u && (x == 820u || x == 826u) && w == 6656u - 2u * x) first = CROP_;
        else if (lens && (x != 202u || y != 8u * FIRST_ || w != 6252u || h != 8u * ROWS_)) return no(W_SHAPE, x | y << 16);
    }
#else
    if (lens && (M3(M3_X0) != 202u || M3(M3_Y0) != 8u * FIRST_ || M3(M3_W) != 6252u || M3(M3_H) != 8u * ROWS_)) return no(W_SHAPE, M3(M3_X0) | M3(M3_Y0) << 16);         /* the 1.25x crop */
#endif
    if (!list_ok(0x037311D8u, R32(0x03735B34u)) || !list_ok(0x0372FD08u, R32(0x03735B30u))) return no(W_LIST, 0);
#if !X_BESIDE
    if (!tabs_done) {
        u32 t = now();
        tabs_done = 1;
        h3_tables(TABS);
        dc_ci(TABS_AT, sizeof *TABS);   /* handed over */
        h7.us_tabs = now() - t;
        crew_make();
        if (h7.dead) return 0;
    } else
#endif
    if (h7.crew) {                      /* before a worker is woken again: has anybody written into their stacks since the last photo (playback, menu, another mode)? */
        u32 k = stack_sum;
        if (!asleep()) return k ? dead(W_STACK, 1) : no(W_STACK, 1);         /* right behind a photo that was given up a worker may still be on its way to sleep: this photo is Fujifilm's, the next one is asked again */
        stack_sum = sum(STACKS, 3u * STACK_B);
        h7.sum_stack = stack_sum;
        if (!k) return no(W_STACK, 0);
        if (k != stack_sum) return dead(W_STACK, 2);
    }
    stack_sum = 0;
    s.odd = M3(M3_ODD); s.windows = M3(M3_WINDOWS) + 1u; s.rests = M3(M3_RESTS) + (lens != 0);
#if X_14
    s.first = h7.first = first;
    h7.rows = BH - 2u * first;
#else
    s.first = h7.first = lens ? FIRST_ : 0;
    h7.rows = lens ? ROWS_ : BH;
#endif
    run.tabs_bad = 0;                   /* (to memory in crew_go) */
#if X_RANGES
    s.ranges = 0;
#endif
#if X_BESIDE
    { u32 i; for (i = 0; i < 7u; i++) s.a[i] = a[i]; }
    s.began = s.fed = 0;
#if X_BACK
    s.back = 0;
#endif
    due = (u32)TX_IDENTIFY();
#elif H7_DSP
#if X_ANY
    if (mm.kind == ~0u) mm_at_make();
#endif
    if (mm_start(a, s.first, h7.rows)) return mm.dead ? dead(W_DSP, mm.why) : no(W_DSP, mm.why);
    crew_go(K_PREP, 1u + A_ROWS / 192u);
#else
    crew_go(K_PREP, 1u + (h7.rows + T_PIECE - 1u) / T_PIECE);
#endif
    return 1;
}
#if X_BESIDE
/* the photo's thread, right behind the start of its second pass, in the place of sleeping (34 ms and more; merge3 writes the rest of A's margin behind this, 7 ms).  First the DSP: its job has to be over when the pass is */
SMALL static void beside(void) {
    u32 t = now(), t0 = KTICK, r, i;
#if X_BACK
    const u32 t1 = t;
#endif
    if (mm.kind == ~0u) mm_at_make();
    /* develop-first: the correction of the RAW, which runs beside us, has short jobs of its own on the DSP (0.5 to 3 ms, up to four in a row).  Is one there just now, we stand in line for the DSP as everybody does, give it back and ask again, 0.1 s at most */
    for (i = 0; (r = mm_start(s.a, s.first, h7.rows)) == MM_BUSY; ) {
        h7.busy++;
        if (++i > 8u || KTICK - t0 >= 10u) break;
        if (!SEM_TAKE(DSP_LOCK, 50u)) MM_SEM_GIVE(DSP_LOCK);
    }
    if (r) { if (mm.dead) dead(W_DSP, r); else no(W_DSP, r); return; }
    s.began = 1;
    h7.us_dsp = now() - t;
    if (!tabs_done) {
        t = now();
        tabs_done = 1;
        h3_tables(TABS);
        dc_ci(TABS_AT, sizeof *TABS);   /* handed over */
        h7.us_tabs = now() - t;
        crew_make();
        h7.us_once = now() - t;
        if (h7.dead) return;
    }
    crew_go(K_PREP, 1u + A_ROWS / 192u);
    s.fed = 1;
#if X_BACK
    /* the job lasts some 16 ms, the pass 34 and more: somebody else (the RAW's edges) may have the DSP in between.  A sleep ends within 10 ms, none begins later than 22 ms behind the start of the pass.  mm_finish touches no event flag: the end of the pass is not lost */
    for (i = 0; !mm_flag_now() && now() - t1 < 22000u && i < 4u; i++) MM_SLEEP(1u);
    if (mm_flag_now()) { s.back_r = mm_finish(); s.back = 1; h7.backs++; h7.us_back = now() - t1; }
#endif
}
/* in place of `bl FUN_01254AA8` at 0x021C8254: the start of every pass of the resize engine, by any task */
S14 __attribute__((used, noinline)) i32 h7_start(const u32 *p, u32 flush) {
    i32 r = RESZ_START(p, flush);
    if (!r && due && due == (u32)TX_IDENTIFY()) { due = 0; beside(); }
    return r;
}
#endif
SMALL static void table_done(u32 ctx) {
    u32 t = now(), ok;
#if X_BESIDE
    u32 r, n;
    if (due) { due = 0; no(W_DSP, 0x100u); }                   /* the pass was never started */
    if (!s.began) return;               /* (nothing was started: beside says why) */
#if X_BACK
    if (s.back) r = s.back_r;
    else
#endif
    {
    for (n = 0; !mm_flag_now() && now() - t < 12000u && ++n < 20000u;) {}       /* the job may end a little behind the pass: mm_finish would sleep to the next tick, 10 ms */
    r = mm_finish();                    /* always, on this thread: it gives the DSP back */
    }
    if (!s.fed) return;                 /* constants or workers: dead */
#elif H7_DSP
    u32 r = mm_finish();                /* always, on this thread: it gives the DSP back */
#endif
    ok = crew_wait(1);
    h7.us_table = now() - t;
#if H7_DSP
    if (r) { dead(W_DSP, r); return; }
#endif
    if (!ok) return;
    if (run.tabs_bad) { dead(W_TABS, 0); return; }
    if (M3(M3_ODD) != s.odd || M3(M3_WINDOWS) != s.windows || M3(M3_RESTS) != s.rests) { no(W_MERGE3, 0x100u | M3(M3_WHY)); return; }        /* the margin of A is not what the table's margin will say */
    t = now();
#if X_FILL
    if (s.first) {
#if X_14
        run.at = M3(M3_X0); run.bytes = M3(M3_Y0);              /* (to memory in crew_go; the count of windows above says that the record is still this photo's) */
#endif
        crew_go(K_FILL, FILLS);
        if (!crew_wait(1)) return;
    }
#else
    if (s.first) {
        dc_ci(A_AT + 8u * FIRST_ * A_PITCH, A_PITCH);          /* the two rows of A it reads */
        dc_ci(A_AT + (8u * (FIRST_ + ROWS_) - 1u) * A_PITCH, A_PITCH);
        h3_fill((u8 *)W_MM, (const u8 *)A_AT, A_PITCH);
        dc_ci(W_MM, MM_BYTES);
    }
#endif
    h7.us_fill = now() - t;
    if (mine(ctx, H7_FUJI)) s.way = H7_TABLE;
}
/* in place of `bl FUN_021AD16C` at 0x02217A28 (the second pass of stage 0x7B; its result is not used) */
S14 __attribute__((used, noinline)) u32 h7_second(u32 ctx, u32 *src, u32 *dst, u32 *p4, u32 *p5, u32 mode, u32 p7, u32 p8) {
    u32 r, t = now(), on;
    h7.seen++;
    on = prep(ctx, src);
    if (on) h7.us_prep = now() - t;
    r = STOCK_RESIZE(ctx, src, dst, p4, p5, mode, p7, p8);
    if (on) table_done(ctx);
    return r;
}

static u32 there(u32 a) { u32 w = R32(0x0011C000u + (a >> 20) * 4u) ^ a >> 24 << 24; return w == 0x56C12u || w == 0x56C16u || w == 0x56C06u; }       /* the kernel's page table, only read: a 16 MB block, address one to one, all may read and WRITE (we do), not cached, cached, or cached as movie mode leaves it: measured.  A memory chip's 1 GB is switched on and off as a whole (merge3.c) */
/* ---- stage 0x82 */
#define TOP_ 0xBD000000u                /* photos piled up in front of the coder: O (0x14) and B (0x15) may lie in memory bank 1 or 2, too.  No picture of ours above this */
static u32 get(u32 ctx, u32 index, u32 *r, u32 pitch, u32 rows) {                /* the camera's list: buffer 53/index of this photo, with its known shape */
    GET((const void *)(ctx + 0x3Cu), 0x53u, index, r);
    return r[3] == pitch && (pitch == A_PITCH || (r[4] == pitch && r[5] == rows)) && !(r[1] & 63u) && r[1] >= 0x10000000u && r[1] <= ((index | 1u) == 0x15u ? TOP_ : 0x40000000u) - pitch * rows && !ours_place(r[1], pitch * rows);
}
#if X_RANGES
SMALL static void early(u32 m, u32 s4) {                       /* the pass M -> small E4 starts now (1.8 ms): the ranges need M only, one worker makes them beside it */
    struct h3_job *j = JOB;
    u32 i;
    j->a = (const u8 *)A_AT; j->s4 = (const u8 *)s4; j->m = (const u8 *)m; j->mm = (const u8 *)W_MM; j->mmt = 0; j->t = TABS; j->a_pitch = A_PITCH; j->opt = O_ALL; j->ref1 = 0; j->keep1 = 0;
    dc_ci(JOB_AT, 64u);                 /* handed over */
    for (i = 0; i < 4u; i++) { struct h3_lane *l = LANE(i); l->c_tiles = l->c_blocks = l->c_open = l->c_rows = 0; OWN(i)[0] = 0; lane_out(i); }
    crew_go(K_RANGES, 1u);
}
#endif
SMALL static u32 begin(u32 ctx, const u32 *src, const u32 *zero, const u32 *dst, u32 mode) {
    struct h3_job *j = JOB;
    u32 a[7], m[7], i, t = now();
    if (!get(ctx, 0x0Au, a, A_PITCH, A_ROWS) || a[1] != A_AT) return no(W_PASS, 0x0A);
    if (!get(ctx, 0x13u, s.s4, 1664u, 576u) || src[1] != s.s4[1]) return no(W_PASS, 0x13);
    if (!get(ctx, 0x12u, m, 208u, 72u)) return no(W_PASS, 0x12);
    if (!get(ctx, 0x14u, s.e4, A_PITCH, A_ROWS) || dst[1] != s.e4[1]) return no(W_PASS, 0x14);
    if (mode != 2u) return no(W_PASS, 0x100u | mode);
    for (i = 0; i < 7u; i++) s.zero[i] = zero[i];
    s.mode = mode;
    h7.buf[0] = a[1]; h7.buf[1] = s.s4[1]; h7.buf[2] = m[1]; h7.buf[3] = s.e4[1];
#if X_RANGES
    if (!s.ranges || (u32)j->m != m[1] || (u32)j->s4 != s.s4[1]) return no(W_PASS, 0x200u);           /* the ranges are not those of this photo's M */
#else
    dc_ci(m[1], 208u * TH);
    j->a = (const u8 *)A_AT; j->s4 = (const u8 *)s.s4[1]; j->m = (const u8 *)m[1]; j->mm = (const u8 *)W_MM; j->mmt = 0; j->t = TABS; j->a_pitch = A_PITCH; j->opt = O_ALL; j->ref1 = 0; j->keep1 = 0;
    for (i = 0; i < 4u; i++) { struct h3_lane *l = LANE(i); l->c_tiles = l->c_blocks = l->c_open = l->c_rows = 0; OWN(i)[0] = 0; lane_out(i); }
    h3_begin(j, LANE(0));               /* reads M, which the camera takes back at the end of this stage */
    dc_ci((u32)j, __builtin_offsetof(struct h3_job, q));       /* handed over: the ranges of the tiles */
#endif
    s.t_run = now();
    crew_go(K_MASK, PIECES);
    h7.us_begin = now() - t;
    return 1;
}
#if X_HELP
/* in place of `bl FUN_020D4ED4` at 0x021C94E8: the start of every pass of the picture engine, by any task */
__attribute__((used, noinline)) i32 h12_mixed(const u32 *p, u32 flush) {
    i32 r = MIX_START(p, flush);
    if (help && help == (u32)TX_IDENTIFY()) {
        help = 0;
        if (!r) {                       /* one piece, as a worker takes it.  The engine's end is a flag of this task: it is still there when we come to wait for it */
            u32 t = now(), c = __atomic_fetch_add(&run.next_piece, 1u, __ATOMIC_ACQ_REL);
            dc_ci((u32)&run.next_piece, 4u);
            if (c < run.pieces && !run.stop) { piece(0, c); h7.helps++; h7.us_help = now() - t; }
        }
    }
    return r;
}
#endif
#if X_MAP
/* the map, in the buffer that holds the zeros since stage 0x7F: 1 = it is there, bands included */
SMALL static u32 map12(u32 ctx) {
    u32 m[7], t = now(), n;
    s.map = 0;
    if (!get(ctx, 0x1Bu, m, 1664u, 1152u) || m[1] != s.zero[1]) return 0;
    for (n = 0; n < BANDS; n++) LINES[16u * n + 3u] = 0;
    dc_ci((u32)LINES, 64u * BANDS);     /* handed over */
    dc_ci((u32)JOB->m3, sizeof JOB->m3);
    run.at = m[1];                      /* (to memory in crew_go) */
    crew_go(K_MAP, BANDS / 3u);
    if (!crew_wait(1)) return 0;        /* dead: both passes and 0x86 write the whole map */
    h7.us_map = now() - t;
    h7.maps++;
    s.map = m[1];
    return 1;
}
/* in place of `bl FUN_021A0544` at 0x022186A4 (stage 0x86; its result is not used) */
__attribute__((used, noinline)) void h12_clty(u32 ctx, const u32 *in, const u32 *out) {
    if (s.map && s.map == out[1] && mine(ctx, H7_OURS)) return;
    STOCK_CLTY(ctx, in, out);
}
#endif
/* in place of `bl FUN_021C2280` at 0x0221836C: every pass of stages 0x80, 0x81, 0x82, 0x85; its result is not used */
S14 __attribute__((used, noinline)) u32 h7_pass(u32 ctx, const u32 *src, u32 *zero, const u32 *dst, u32 mode) {
#if X_RANGES
    if (src[3] == 208u && src[5] == TH && dst[3] == 1664u && dst[5] == 576u && !((src[1] | dst[1]) & 63u) && mine(ctx, H7_TABLE)) {       /* M -> small E4 */
        u32 r, t;
        early(src[1], dst[1]);
        r = STOCK_PASS(ctx, src, zero, dst, mode);
        t = now();
        if (crew_wait(1)) s.ranges = 1; else s.way = H7_FUJI;                    /* (1: is no worker there, or none awake yet, this thread makes them.  0 = dead: Fujifilm's stages from here on) */
        h7.us_early = now() - t;
        return r;
    }
#endif
    if (src[3] == 1664u && src[5] == 576u && dst[3] == A_PITCH && dst[5] == A_ROWS && mine(ctx, H7_TABLE)) {         /* only the pass small E4 -> full-size E4 */
        if (begin(ctx, src, zero, dst, mode)) { s.way = H7_RUN; return 0; }
        s.way = H7_FUJI;
    }
#if X_MAP
    if (mine(ctx, H7_OURS)) {           /* stage 0x85: numbers -> 208 x 144 -> 1664 x 1152 */
        if (src[3] == A_PITCH && src[1] == h7.buf[4] && src[4] == 52u && src[5] == 18u && mode == 2u && map12(ctx)) return 0;
        if (s.map && dst[5] == 1152u) return 0;
    }
#endif
#if X_HELP
    /* (the probabilities here and in h14_note only keep the order of the code that ran on the camera: generate.py) */
    if (__builtin_expect_with_probability(mine(ctx, H7_RUN) && dst[5] != 288u, 1, 0.7)) help = (u32)TX_IDENTIFY();        /* 0x80 and the long pass of 0x81: the engine alone needs 2 and 6 ms, a piece about 6 */
#endif
    return STOCK_PASS(ctx, src, zero, dst, mode);
}
#if X_ZERO
/* in place of `bl FUN_021A0554` at 0x02218480 (stage 0x7F): the zero map */
S14 __attribute__((used, noinline)) void h7_zero(u32 ctx, const u32 *r) {
    if (mine(ctx, H7_TABLE) && !((r[1] | r[2]) & 63u) && r[2] - 64u < 0x400000u && r[1] >= 0x10000000u && r[1] < 0x40000000u - r[2]) {
        u32 t = now();
        run.at = r[1]; run.bytes = r[2];                       /* (to memory in crew_go) */
        CACHES();                       /* as Fujifilm's fill does it, in front and behind: an old line of this buffer in some core's cache must not fall on the zeros later .. */
        crew_go(K_ZERO, (r[2] + ZEROS - 1u) / ZEROS);
        if (crew_wait(1)) {
            CACHES();                   /* .. and no line of the zeros on somebody else's picture, should this photo be given up before the next engine starts */
            PRIORITY(0u, 6u);                                 /* what Fujifilm's fill leaves behind too */
            h7.us_zero = now() - t;
            return;
        }
        s.way = H7_FUJI;                /* (Fujifilm's own fill writes the caches back first) */
    }
    ZERO_FILL(ctx, r);
}
#endif
SMALL static void e4(u32 ctx) {         /* the pass that stage 0x82 left out, now: small E4, zero map and the full-size buffer are held until the end of stage 0x87 */
    u32 t = now(), z[7], i;
    for (i = 0; i < 7u; i++) z[i] = s.zero[i];                  /* (the call writes into this record) */
    UNIT_TAKE(&ctx, U_MIX, 0);          /* stage 0x83 holds the DSP only.  Whoever holds the blend engine waits for nothing but the engine (a stage takes its buffers first, then its one engine), so this ends */
    FLG_CLR(~0x10u);                    /* waiting for an engine and the engine's "done" are the same flag of this task: one that came too late would end the pass before it is done */
    STOCK_PASS(ctx, s.s4, z, s.e4, s.mode);
    UNIT_GIVE(&ctx, U_MIX, 0);
    h7.us_e4 = now() - t;
}

/* ---- stage 0x83 */
SMALL static u32 numbers(u32 ctx, const u32 *a, u32 *out) {    /* our 32 x 20 numbers and the record, as the third pass of stage 0x84 leaves them */
    const struct h3_job *j = JOB;
    u32 r, c, i, b[7];
    if (!get(ctx, 0x15u, b, A_PITCH, A_ROWS) || out[1] != b[1] || out[3] != A_PITCH || a[1] != A_AT || !there(b[1])) return no(W_PASS, 0x15);
    h7.buf[4] = b[1];
    h7.top_in = h7.top_all = 0;
    for (r = 0; r < OH; r++) {
        u32 *d = (u32 *)(b[1] + r * A_PITCH);
        for (c = 0; c < OW; c++) {
            u32 v = j->m3[r][c];
            if (v > h7.top_all) h7.top_all = v;
            if (r < 18u && c < 26u && v > h7.top_in) h7.top_in = v;
        }
        for (c = 0; c < OW / 2u; c++) d[c] = *(const u16 *)(const void *)(j->m3[r] + 2u * c) | 0x80800000u;            /* Y0 Y1 Cb Cr, colour 128 */
        dc_ci((u32)d, 2u * OW);
    }
    out[4] = 52u; out[5] = 18u; out[6] = a[6] | 0x05000000u;   /* address, size and pitch stay the buffer's */
    for (i = 0; i < 7u; i++) h7.rec[i] = out[i];
    return 1;
}
#if X_14
/* in stage 0x83, while Fujifilm's own way is still open: does this photo go ours?  The nodes stand at NODES */
SMALL static u32 may17(u32 ctx) {
    u32 r, n = 0, e[7];
    for (r = 1; r < 144u; r++) n += on17(r, (u8 *)LANE(0));
    h7.squares = n;
    h7.high2_why = n > 512u ? 1u : R32(E2_PLAN) != 0x0F530288u || !get(ctx, 0x0Fu, e, 1664u, 576u) ? 2u : 0;
    if (h7.high2_why) return 0;
    dc_ci((u32)NODES, 144u * 208u);     /* handed over */
    fx.ctx = ctx; fx.no = number(ctx);
    h7.high2++;
    h7.fix_why = 4u;                    /* not made yet: stage 0x88 says how it went */
    return 1;
}
#endif
/* in place of `bl FUN_021A04F4` at 0x022185A0 (the CLMP job; its result is not used).  out: the record of 53/15; the stage copies it to context + 0x4C4 behind this */
S14 __attribute__((used, noinline)) u32 h7_mask(u32 ctx, const u32 *a, const u32 *e4full, u32 *out) {
    u32 t, i, k, ok;
#if X_14
    fx.ctx = 0;
#endif
    if (!mine(ctx, H7_RUN)) return STOCK_CLMP(ctx, a, e4full, out);
    t = now();
    ok = crew_wait(1);
    h7.us_mask = now() - t;
    h7.us_run = now() - s.t_run;
    for (i = k = 0; i < 4u; i++) k += h7.share[i] = OWN(i)[0];
    if (ok && k < PIECES) ok = no(W_LATE, k);            /* a piece that nobody has made (or whose count was lost): no mask of ours */
    if (ok) {
        t = now();
        h3_end(JOB);
        for (i = 0; i < 4u; i++) h7.cnt[i] = 0;
        for (k = 0; k < 4u; k++) { const struct h3_lane *l = LANE(k); h7.cnt[0] += l->c_tiles; h7.cnt[1] += l->c_blocks; h7.cnt[2] += l->c_open; h7.cnt[3] += l->c_rows; }
        ok = numbers(ctx, a, out);
        h7.us_end = now() - t;
#if X_MAP
        s.map = 0;
#endif
#if X_14
        if (ok) {
            if (h7.top_all >= 128u) {   /* the map is these numbers smoothed: does it reach 128 itself?  Asked now, while Fujifilm's own way is still open */
                for (i = k = 0; i < BANDS / 3u; i++) {
                    u32 n;
                    k |= ((u32(*)(u32, const u8 *, u32, void *, u32, u32))G12_MAP)(0, &JOB->m3[0][0], i, LANE(0), 0, 0);
                    for (n = 0; n < 624u; n++) ((u32 *)(void *)NODES)[624u * i + n] = ((const u32 *)(const void *)((const u8 *)LANE(0) + M12_NODES + (i ? 208u : 0)))[n];         /* its twelve rows of nodes */
                }
                h7.node_bits = k;
                if (!(k & 0x80808080u)) h7.highs++;
                else if (!may17(ctx)) goto high;         /* it does: our job all the same, and the squares around these nodes in stage 0x88 (s88) */
            }
            s.way = H7_OURS;            /* no node of the map can be 128: positive weights, sum 1, rounded */
            return 1;
        }
high:
#else
        if (ok && h7.top_all < 128u) { s.way = H7_OURS; return 1; }              /* no node of the map can be 128: positive weights, sum 1, rounded */
#endif
        if (ok) { e4(ctx); no(W_HIGH, h7.top_all); s.way = H7_HIGH; return 1; }  /* from 128 on the blend needs slot 3 for E2 */
    }
    e4(ctx);
    s.way = H7_FUJI;                    /* stage 0x84 runs */
    return STOCK_CLMP(ctx, a, e4full, out);
}

/* ---- stage 0x84 */
__attribute__((used, noinline)) u32 h7_skip84(u32 ctx) { return mine(ctx, H7_OURS) || mine(ctx, H7_HIGH) ? 1u : STOCK_NOT(ctx); }
/* in place of `bl FUN_021A1970` at 0x02217A98 ("is this stage not for this photo?"), in the handler of stages 0x7C, 0x7D, 0x7E and 0x84; r5 = the stage */
__attribute__((naked, used)) void h7_s84(void) {
    __asm__ volatile("cmp r5, #0x84\n beq h7_skip84\n movw ip, #0x1970\n movt ip, #0x021A\n bx ip");
}

/* ---- stage 0x87 */
SMALL static u32 blend(u32 ctx, const u32 *e3, const u32 *map, const u32 *out) {               /* halo2.c's blend 2: small E4 in slot 3 (x8), E3 in slot 2 (x4), A as a full-size picture in slot 0, which gets no weight */
    const u32 *slot[5] = {(const u32 *)(ctx + 0x438u), map, e3, s.s4, map};
    u32 m, t[7], tp[2] = {TAB, 2u}, prm[5] = {1u, (u32)tp, 0u, 0u, 0u};
    if (!get(ctx, 0x13u, t, 1664u, 576u) || t[1] != s.s4[1] || slot[0][1] != A_AT) return 0;
    for (m = 0; m < 256u; m += 2u) R32(TAB + 2u * m) = m < 128u ? (2u * m | 3u << 8 | 2u << 12) | (2u * m + 2u | 3u << 8 | 2u << 12) << 16 : (2u << 8 | 2u << 12) * 0x10001u;       /* (no node is 128 or more) */
    dc_ci(TAB, 0x200u);
    FLG_CLR(~0x10u);                    /* the engine's completion flag */
    return h7.mix = MIX(ctx, prm, slot, 5u, out);
}
#if X_RWBM
/* 1 = the Clarity job will make this photo's B: no blend.  Asked for every photo (ours = 0: the guard only forgets what a given-up photo left there) */
SMALL static u32 own_b(u32 ctx, u32 ours, const u32 *e4full, const u32 *e3, const u32 *map, const u32 *out) {
    const u32 *r[6] = {(const u32 *)(ctx + 0x438u), e4full, e3, out, s.s4, map};      /* (Clarity writes its picture O into the full-size E4's buffer) */
    u32 t = now(), n;
    if (!GATE10(ctx, ours ? r : 0)) return 0;
#if X_MAP
    if (s.map == map[1]) {              /* the bands were made with the map */
        if (!LEAVE10(ctx, LINES)) return 0;
    } else
#endif
    {
#if X_MAP && X_LATE
    if (h7.dead) return 0;              /* a worker was late with the map in stage 0x85: crew_go would take back its `stop`, and it could write on into a buffer that is somebody else's by then */
#endif
    for (n = 0; n < BANDS; n++) LINES[16u * n + 3u] = 0;
    dc_ci((u32)LINES, 64u * BANDS);     /* handed over */
    run.at = map[1];                    /* (to memory in crew_go) */
    crew_go(K_BANDS, BANDS);
    if (!crew_wait(1) || !LEAVE10(ctx, LINES)) return 0;
    }
                            /* (0 of crew_wait = dead: this photo's mask is right all the same) */
    h7.us_bands = now() - t;
    h7.own++;
    for (n = 0; !asleep() && now() - t < 3000u && ++n < 20000u;) {}             /* their stacks are summed up right behind this, not behind a blend of 92 ms: they need some microseconds to fall asleep */
    return 1;
}
#endif
/* in place of `bl FUN_021C236C` at 0x02218844 (its result is not used) */
S14 __attribute__((used, noinline)) void h7_blend(u32 ctx, const u32 *e4full, const u32 *e3, const u32 *e2, const u32 *map, u32 *out) {
    u32 t = now(), on = s.ctx == ctx && s.no == number(ctx) && s.way != H7_NOMAP, ours = mine(ctx, H7_OURS);
#if X_RWBM
    if (own_b(ctx, ours, e4full, e3, map, out)) h7.buf[5] = map[1];
    else
#endif
    if (ours) {
        h7.buf[5] = map[1];
        if (blend(ctx, e3, map, out) != 1u) {                   /* the full-size E4 is not there, and the zero map that could make it is gone (0x86 wrote into it): without the map, as clst-all7 */
            no(W_MIX, h7.mix);
            ours = 0;
#if X_14
            fx.ctx = 0;                 /* no halo at all, then: not in the squares either */
#endif
            ZERO_FILL(ctx, map);
            STOCK_BLEND(ctx, e4full, e3, e2, map, out);
            s.way = H7_NOMAP;
        }
    } else STOCK_BLEND(ctx, e4full, e3, e2, map, out);
    h7.us_blend = now() - t;
    if (!on) return;                    /* (a photo that never was at the place we know: prep) */
    if (!stack_sum && h7.crew && !h7.dead && asleep()) stack_sum = sum(STACKS, 3u * STACK_B);        /* the workers have been asleep since stage 0x83.  A photo that did not wake them keeps the old sum: what was written into their stacks before it must still be seen */
    end(s.way);
    s.ctx = 0;
}

#if X_14
#pragma clang attribute push(__attribute__((minsize)), apply_to = function)
/* ==== clst-all14.  All of it runs in the photo's own still tasks: stage 0x0E and stage 0x7B, one after the other or, with X_LENS, side by side */
#define DEV_PITCH 12768u                /* the developed picture (buffer 22/0): 6,252 x 4,176 samples of 2 bytes in lines of 12,768.  Its place changes from photo to photo: 0x80000000 for single ones, in a series also 0x40000000 and 0xF8D10000 (camera, 12-25, w1-ser) */
#define DEV_LAST (4175u * DEV_PITCH + 12503u)           /* its last byte */
#ifndef PROOFS
#define PROOFS 1u                       /* so many proven passes of a boot are made a second time, the old way, and compared: 4 = the two single photos of queue x1 and two of its series, at two places of the developed picture.  For every day: 1 */
#endif
#define NS 13u                          /* strips of 512 samples */
/* a photo whose "over" was sent early, until its own 7B has seen the record that its own 0E writes at its end.  Stage 0x0E's task fills a place that is free (ctx 0), ctx last; the photo's own 7B alone empties it, and nobody else writes to it meanwhile.
 * One that was given up leaves its place taken until the camera uses that context again (h14_note); with four of those nobody is called early any more: right photos, slower */
struct owe {
    volatile u32 ctx;                   /* the photo's context, 0 = free */
    u32 rec[7], no, dev;                /* the record of the developed picture; its number among those called early; start of its development, us */
};
static struct owe owe14[4];
static struct {                         /* stage 0x0E's side */
    u32 job, ctx, tick, task;           /* stage 0x0E of a photo of ours: its job, context, when; the task it runs in, until its engine is started */
    u32 start;                          /* where the developed picture will begin in the record that 0E stores in the end */
    volatile u32 sent;                  /* the context of the last photo that was called early, until its 7B is there: whoever develops meanwhile waits for his own end.  Only that depends on it, never whether a photo is right */
    struct owe *to;                     /* the place for the photo whose engine is about to start */
} e14;
static struct {                         /* stage 0x7B's side.  One task does all Clarity stages, one photo after the other */
    volatile u32 pass;                  /* the task whose next pass is to be watched, 0 = nobody.  Written by that task only */
    u32 n, ok;                          /* strips that were there before the pass; proven */
    struct owe *of;                     /* the photo's place */
} w14;
static struct owe *owed(u32 ctx) { struct owe *o; for (o = owe14; o < owe14 + 4; o++) if (o->ctx == ctx) return o; return 0; }

/* from h14_dev, with stage 0x0E's job (its r4) and FUN_021A2BE8's own arguments: is this photo one of ours?  prep's questions as far as they have an answer here, and Clarity on */
__attribute__((used)) void h14_note(u32 job, u32 ctx, const u32 *raw, const u32 *dst) {
    struct owe *o = owed(ctx);
    e14.task = 0;
    if (o) o->ctx = 0;                  /* this context begins a new photo: the one that left it here is gone */
    if ((u32)R8(ctx + 0x5B0u) - 0x21u > 3u || R8(ctx + 0x5ACu) | R8(ctx + 0x3Bu) | R8(ctx + 0x617u) | R8(ctx + 0x3FD3u) || !R8(ctx + 0x9DAu) || STOCK_NOT(ctx) || h7.dead || !raw || !dst || raw[5] != 4176u) return;
    if ((__builtin_expect_with_probability(e14.sent != 0, 1, 0.999) && __builtin_expect_with_probability(e14.sent != ctx, 1, 0.999) && __builtin_expect_with_probability(KTICK - e14.tick < 300u, 1, 0.3)) || !(e14.to = owed(0))) { h7.skipped++; return; }      /* the photo before has not come to its 7B: this one goes the old way; nothing is lost, Clarity is busy.  (3 s: given up, or very late: it has its own place) */
    e14.job = job; e14.ctx = ctx; e14.start = dst[1];
    e14.task = (u32)TX_IDENTIFY();
}
__attribute__((naked, used)) void h14_dev(void) {              /* in place of `bl FUN_021A2BE8` at 0x02213E28: eight arguments, four of them on the stack, all as they came */
    __asm__("push {r0-r3, r12, lr}\n mov r2, r1\n mov r1, r0\n mov r0, r4\n bl h14_note\n pop {r0-r3, r12, lr}\n movw r12, #0x2BE8\n movt r12, #0x021A\n bx r12\n");
}
#if X_LENS
#define DYE 0xFFFF0000u                /* Y 0 0, Cb 255, Cr 255 */
/* the last 64 bytes of strip k in the last row but one: of A (pic 1), of the developed picture (pic: its address; its last strip is 216 bytes wide) */
static volatile u32 *spot(u32 pic, u32 k) { return (volatile u32 *)((pic == 1u ? A_AT + 4606u * A_PITCH + 960u : pic + 4174u * DEV_PITCH + (k < 12u ? 960u : 128u)) + k * 1024u); }
static void dye(u32 pic) {
    u32 k, i;
    for (k = 0; k < NS; k++) { volatile u32 *a = spot(pic, k); for (i = 0; i < 16u; i++) a[i] = DYE; dc_ci((u32)a, 64u); }
}
/* not 0: this strip is not known to be finished (the development: one word of dye is enough) or known not to be finished (A: all of it is dye).  Each on its safe side, should an engine's strip end inside the 64 bytes or a line arrive in two pieces.  As it stands in memory; the line is never written back */
static u32 wet(u32 pic, u32 k) {
    volatile u32 *a = spot(pic, k);
    u32 i, r = 0;
    __asm__ volatile("mcr p15, 0, %0, c7, c6, 1\n dsb" ::"r"(a) : "memory");
    for (i = 0; i < 16u; i++) r += a[i] == DYE;
    __asm__ volatile("mcr p15, 0, %0, c7, c6, 1\n dsb" ::"r"(a) : "memory");
    return pic == 1u ? r == 16u : r;
}
/* in place of `bl FUN_020DCBBC` at 0x021C7F34: the RAW engine starts.  0E's record of the picture is known now: the same words, the same function (0x021A32A4) */
__attribute__((used)) i32 h14_recc(const u32 *p, u32 on) {
    u32 i, ours = e14.task && e14.task == (u32)TX_IDENTIFY() && h7.lens_off < 3u, *c = (u32 *)e14.ctx, *q = e14.to->rec;
    i32 r;
    if (ours) {
        for (i = 0; i < 7u; i++) q[i] = R32(0x028861D0u + 4u * i);
        q[4] = 2u * ((u32(*)(u32, u32))0x012A0DF0u)(R32(0x02886204u), R32(0x028861FCu));
        q[5] = R32(0x02886200u);
        /* another start than the one that 0E stores: the first of two passes (0x021A2BE8: 64 rows and 256 bytes further; the second one, over itself, ends at the start).  A dye would be the second pass's raw material: nothing is written */
        if (q[1] != e14.start) { ours = 0; h7.twopass++; }
        else
        /* the three places: 0x40000000, 0x80000000, 0xECB00000 (Fujifilm's third one, 0xF8D10000, lies under the ARM's registers: on this card its table says another).  Where the ARM sees nothing: the old way, and counted */
        if ((q[1] & 63u) || q[1] - 0x40000000u > 0xACB00000u || q[3] != DEV_PITCH || q[4] != 12504u || q[5] != 4176u || *(const volatile u16 *)((c[0x182Cu / 4u] ? c[0x182Cu / 4u] : 0x03355900u) + 0x29ECu) || !there(q[1]) || !there(q[1] + DEV_LAST)) { ours = 0; h7.lens_else++; h7.else_at = q[1]; }
        else dye(q[1]);                 /* the engine stands still: nothing can come before the dye */
    }
    e14.task = 0;
    r = ((i32(*)(const u32 *, u32))0x020DCBBCu)(p, on);
    if (ours && !r) {
        e14.tick = KTICK; e14.to->dev = h7.t_dev = now();
        for (i = 0; i < 7u; i++) c[0xD4u / 4u + i] = q[i];
        c[0x124u / 4u] = 0;             /* the last word that 0E writes behind the development: not 0 = its record is there */
        e14.to->no = ++h7.early;
        dsb();
        e14.to->ctx = e14.sent = e14.ctx;
        dsb();                          /* it stands there before anybody can call this photo's 7B */
        ((u32(*)(u32, u32, u32))0x02205A44u)(e14.job, 0x1Du, 0);                 /* "stage 0x0E is over": the message that 0E's own end sends (FUN_022061C4) */
    }
    return r;
}
/* right behind the start of the pass, in the place of sleeping.  j: the next strip of the development that is not seen done; f: the next strip of A that still had its dye.  Strip k of A reads strips k and k + 1 */
static void watch14(void) {
    const struct owe *o = w14.of;
    u32 j = w14.n, f = 0, t0 = now(), t = 0, n, *least = &h7.margin[o->no & 7u];
    *least = 0xFFFFu;
    h7.t_pass = t0 - o->dev;
    for (n = 0; j < NS && t < 60000u && n < 60000u; n++) {
        t = now() - t0;
        if (!wet(1u, f)) {              /* (f < j: strip f of the development was there before) */
            h7.strip[f] |= (t >> 3 | 1u) << 16;
            f++;
            if (f + 1u < j && (h7.strip[f + 1u] & 0xFFFFu)) { u32 m = (t >> 3) - (h7.strip[f + 1u] & 0xFFFFu); if (m < *least) *least = m; }       /* (0: it was there before the pass, there is no time to measure from) */
        }
        if (f + 1u >= j) break;         /* A's strip j - 2 is finished: strip j - 1, which reads j, may have begun */
        if (!wet(o->rec[1], j)) {
            if (!wet(1u, j - 2u)) break;                       /* asked again BEHIND the look at the development: this is the proof */
            h7.strip[j++] = t >> 3 | 1u;
        }
    }
    w14.ok = j == NS;
    if (j < NS) h7.lens_why = 0x100u | j;
}
/* in place of `bl FUN_01254AA8` at 0x021C8254 */
__attribute__((used)) i32 h14_start(const u32 *p, u32 flush) {
    i32 r = h7_start(p, flush);
    if (!r && w14.pass && w14.pass == (u32)TX_IDENTIFY()) { w14.pass = 0; watch14(); }
    return r;
}
static u32 a_sum(void) {               /* every 16th row of A, all bytes */
    u32 y, h = 0;
    for (y = 7u; y < A_ROWS; y += 16u) h = (h << 1 | h >> 31) ^ sum(A_AT + y * A_PITCH, A_PITCH);
    return h | 1u;
}
/* in place of `bl FUN_021AD16C` at 0x022179B0: stage 0x7B's first pass, the developed picture -> A with the lens corrected */
__attribute__((used)) u32 h14_first(u32 ctx, u32 *src, u32 *dst, u32 *a, u32 *b, u32 mode, u32 c, u32 d) {
    const volatile u32 *rec = (const volatile u32 *)(ctx + 0xD4u);
    u32 keep[3], was = 0, i, n = 0, r = 0;
    struct owe *o = owed(ctx);
    if (R8(ctx + 0x5B0u) == 0x2Cu || !o) goto old;       /* never called early: its stage 0x0E is over.  HDR: its 0E never comes by h14_note, so a place found here is an older photo's (given up), and nobody would write the record */
    if (e14.sent == ctx) e14.sent = 0;  /* (a photo that writes its own context between the two halves of this line would only be followed by one more early one) */
    for (i = 0; i < 3u; i++) keep[i] = dst[4u + i];            /* (FUN_021AD16C changes these three) */
    h7.t_7b = now() - o->dev;
    w14.ok = 0;
    w14.of = o;
    if (dst[1] == A_AT && dst[3] == A_PITCH && dst[5] == A_ROWS && there(A_AT)) {
        dye(1u);
        while (now() - o->dev < 18000u && ++n < 4u) MM_SLEEP(1u);              /* the first band takes 28 ms, and no sleep is longer than a tick */
        for (n = i = 0; n < NS && i < 20000u; i++) {           /* the first three strips, and what else is there by now.  0.2 s at most */
            if (!wet(o->rec[1], n)) h7.strip[n++] = 0;
            else if (n > 2u) break;
            else { u32 t = now(); while (now() - t < 10u) {} }
        }
        if (n > 2u) {
            w14.n = n;
            w14.pass = (u32)TX_IDENTIFY();
            r = STOCK_RESIZE(ctx, src, dst, a, b, mode, c, d);
            w14.pass = 0;
            h7.t_end = now() - o->dev;
        } else h7.lens_why = 2u;
    }                                   /* (A elsewhere: never seen; no reason of its own, the bytes are needed) */
    while (!rec[0x50u / 4u]) MM_SLEEP(1u);      /* 0E: over, and its record stands (context + 0x124).  Without end, as Fujifilm's 0E waits for this engine without end (0x021C7F44): nothing goes on over a picture that is not there */
    dsb();
    for (i = 0; i < 7u; i++) {
        if (rec[i] != o->rec[i]) { w14.ok = 0; h7.lens_why = 0x200u | i; }
        src[i] = rec[i];
    }
    o->ctx = 0;
    if (w14.ok) {
        h7.lens_ok++;
        if (h7.proofs >= PROOFS) return r;
        was = a_sum();                  /* PROOFS times per boot: the same pass again, the old way, behind the whole development */
    } else { h7.lens_no++; h7.lens_off++; }
    for (i = 0; i < 3u; i++) dst[4u + i] = keep[i];
old:
    r = STOCK_RESIZE(ctx, src, dst, a, b, mode, c, d);
    if (was) { h7.proofs++; if (a_sum() != was) { h7.lens_bad++; h7.lens_off = 3u; } }
    return r;
}
#endif
#pragma clang attribute pop
#endif
#if X_14
/* in place of `bl FUN_021A80D4` at 0x02218964 (stage 0x88: the curve, then the DSP job; its result is not used).  Behind it the DSP is through, or the guard has made the photo another way, and has said so in its record.  O goes to the next stages by the message
 * at the end of this very handler (0x022189CC), so nobody can have read O before we are done, and nobody writes it behind us */
SMALL static void s88(u32 ctx, const u32 *o, u32 jobs) {
    static const struct { u16 index, rows; } what[5] = {{0x11, 1152}, {0x13, 576}, {0x0F, 576}, {0x14, 4608}, {0x0A, 4608}};
    static const u32 never = 0;
    const volatile u32 *g = (const volatile u32 *)FC_GUARD;         /* the guard's record */
    u32 t = now(), i, r[7], ok = 0;
    h7.fix_why = 1u;                    /* the guard noted no job since, or it did not end whole: O is a copy of A; or Fujifilm's program made the photo again (two jobs since): whole, its brightest spots with the held map's halo */
    if (g[24] != jobs + 1u || (g[25u + 6u * ((g[24] - 1u) & 15u)] >> 8 & 255u) != 1u) return;
    h7.fix_why = 2u;                    /* a picture is not where it was */
    for (i = 0; i < 5u; i++) {
        if (!get(ctx, what[i].index, r, i > 2u ? A_PITCH : i ? 1664u : 3328u, what[i].rows)) return;
        if (i < 4u) fx.at[i] = r[1];
    }
    if (r[1] != A_AT || fx.at[3] != o[1] || !there(o[1]) || !there(o[1] + A_ROWS * A_PITCH - 1u)) return;
    dc_ci((u32)&fx, sizeof fx);         /* handed over */
    dc_ci(0x02885590u, 256u);
    stack_sum = 0;
    if (!h7.dead) { crew_go(K_FIX, 143u); ok = crew_wait(1); }
    h7.fix_why = ok ? 0 : 3u;           /* a worker did not answer: this core makes them all (again).  The same bytes, whoever writes them */
    if (!ok) for (i = 1; i < 144u; i++) row17(0, i, &never);
    h7.us_fix = now() - t;
    for (i = 0; !asleep() && ++i < 20000u;) {}
    if (h7.crew && !h7.dead && asleep()) stack_sum = sum(STACKS, 3u * STACK_B);
}
__attribute__((used, noinline)) void h17_s88(u32 ctx, const u32 *a, const u32 *b, const u32 *o) {
    const u32 on = fx.ctx == ctx && fx.no == number(ctx), jobs = ((const volatile u32 *)FC_GUARD)[24];
    fx.ctx = 0;
    ((void (*)(u32, const u32 *, const u32 *, const u32 *))0x021A80D4u)(ctx, a, b, o);
    if (on) s88(ctx, o, jobs);
}
#endif
