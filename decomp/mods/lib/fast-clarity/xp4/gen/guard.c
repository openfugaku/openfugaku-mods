#include "guard_words.h"
#define C12_SUM 1
#define C12_MAP 1
#define C12_SHORT 1
#define C13_PACK 1
#define C13_BOX 1
#define C13_LOOK 0
#if C12_MAP
__attribute__((used)) const unsigned int mm_new[731] = {
#include "mm_new.words"           /* mm_new.bin, as numbers (generate.py) */
};
#endif
/* clst_guard10.c: clst_guard8b.c for a card that makes Fujifilm's halo map.  Our second DSP program is not rwb but rwbm: it makes B itself out of E3, the small E4 and the map.
 *   g10_gate     stage 0x87, for every photo: may this one's blend be left out?  Asked by h10.c, which owns the word at 0x02218844
 *   g10_band     looks through 33 rows of the finished map: which blocks of 64 samples the DSP has to blend.  Runs on all four cores (h10.c's workers)
 *   g10_leave    puts the 72 words together, writes them behind the map, and only then notes the photo in `owed`
 *   blend3       the redo in stage 0x88: clst-all7x's blend of three pictures (E3 x4, small E4 x8, map x4), not Fujifilm's of the full-size E4, which this photo never had
 * RWBM_..: the same numbers that the DSP words were made from.  E2 plays no part any more; the small E4 (53/13) takes its place among the kept records.
 *
 * What clst_guard8b.c says about itself:
 * clst_guard8b.c: clst_guard8.c with a safer redo.  Everything but dead(), make_b() and three words of the record is clst_guard8.c, letter for letter:
 *   dead         the records kept in stage 0x87 are compared with the camera's own list, and B with the B of the job, right in front of the engine (review of all8, F1)
 *   make_b       the engine is asked only when its own state byte says that nobody has it open, and only once: a refused call puts ERR_SYSTEM_HALT on the screen (review of all8, F2)
 *
 * What clst_guard8.c says about itself:
 * clst_guard5.c for a card whose ordinary photos make B inside the Clarity job.
 * Freestanding ARMv7-A, no libc, no NEON.  RAM only; every loop has a bound.  Everything clst_guard5.c says about cg_clst and cg_wait holds here too (the switch of the words, the checksum before every job, the three words behind a whole job, the stop);
 * new are a fourth version of program 7, the hook that leaves stage 0x87's blend out, and the redo.
 *
 *   RWB   our DMA driver that loads rows of E3 (1664 x 1152) and makes B itself, with our kernel (RWB-two-fix-rw2): the words that ran on the camera as rwb4.  Only for a photo whose blend was left out
 *   NEW, OLD, STOCK   as in clst_guard5.c: B from memory, made by stage 0x87
 *
 * g8_blend  in place of `bl FUN_021C236C` at 0x02218844 (stage 0x87: the picture engine enlarges E3 to B, 93 ms).  THE decision, made once per photo, before the engine is started: gate8() says yes = no blend, and the photo is written into `owed` ("nobody
 *           has made this photo's B yet") with copies of the call's five records.  Anything else: the blend as always, and the photo goes clst-all7's way.
 * cg_clst   finds the photo in `owed`.  Yes, and everything still as it was: the RWB job, with E3's address where the others have B's.  In every other case make_b() comes first, then the job that reads B.  There is ONE place where a job that reads B can
 *           start (cg_job), and it does not start one while B is owed.
 * make_b    the blend of stage 0x87, made up for: the same call with the same records, from the same task, one stage later.  E3, E2 and the zero map are still this photo's (three words of the buffer plan give them back at the end of stage 0x88 instead of
 *           0x87).  The engine belongs to resource 0x13 of the camera's own list; stage 0x87 held it, stage 0x88 holds 4 (the DSP) instead, so it is taken here with the camera's own two functions and given back behind the call.  No stage takes 4, or the DSP
 *           lock, while it holds 0x13 [bin], so this cannot lock up.  The engine says whether it did its work.
 * plain     the last resort, when there is no B to be had, or no program that is right: O = A, copied by this core.  The photo is then the one without Clarity's step, never one from an unmade B or an older picture.
 * g8_pass, g8_small   in place of two calls of the engines in the stages 0x80 / 0x82 and 0x7E (E2, small E4 and E4, the picture they are made from).  Without a map nobody uses these pictures, on the way of clst-all7 as little as on this one: the engine
 *           call is left out for every shot but HDR; the stages themselves, their buffers and records stay.
 *
 * Who runs when: g8_blend only inside stage 0x87 (resource 0x13: one at a time), cg_clst only inside 0x88 (resource 4: one at a time).  An entry of `owed` is written by the first and taken out by the second.
 *
 * Built like clst_guard5.c; the generated header has besides: G8_SUM (checksum of RWB), G8_MSGS, G8_RUNS, g8_run[], g8_old[], g8_new[] (RWB against OLD). */
typedef unsigned int u32;
typedef unsigned short u16;
typedef int i32;
typedef unsigned char u8;
#define R32(a) (*(volatile u32 *)(a))
#define R8(a) (*(volatile u8 *)(a))
#define P7 0x016C4040u
#define P7_OBJ2 0x026BB200u
#define P7_WORDS (0x60C0u / 4u)
#define KTICK R32(0x0005BB64u)          /* kernel tick, 10 ms */
#define CTRL 0xFA000000u                /* host-port control: bit 0 = go */
#define IDM_MSGS 0xFA000448u            /* data memory: number of the last message of the DMA queue */
#define IDM_LAST 0xFA000410u            /* DMA ring, cell 14: picture address of the last store of a whole job (the copied last row) */
#define IDM_LAST1 0xFA000400u           /* cell 13: of the one before */
#define IDM_RWB (0xFA000000u + RWBM_IDM_LAST)      /* the last store of a whole rwbm job, and the one before: its 9,225 messages end in cells 14 and 13 */
#define IDM_RWB1 (0xFA000000u + RWBM_IDM_LAST1)
#define AA10 0xFFF4AA10u                /* bit 1 core reset, bit 3 stop */
#define STATE 0x01788E38u               /* the DSP driver's state byte */
#define HANDLE 0x01788E3Cu
#define CB_SLOT 0x01788E4Cu
#define TASK_BYTE 0x03735BA4u
#define STOCK_CLST ((u32(*)(u32, const u32 *, const u32 *, const u32 *, const void *))0x021CB468u)
#define FLG_WAIT ((i32(*)(u32, u32 *, u32))0x0127DFD8u)
#define FLG_CLR ((i32(*)(u32))0x0127E190u)
#define SEM_GIVE ((i32(*)(u32))0x0127E3A0u)
#define IRQ_UNREG ((i32(*)(u32))0x011B0FB0u)
#define H_AB03C ((void (*)(u32))0x011AB03Cu)
#define H_AB16C ((void (*)(void))0x011AB16Cu)
#define STOCK_BLEND ((u32(*)(u32, const u32 *, const u32 *, const u32 *, const u32 *, const u32 *))0x021C236Cu)      /* ends with the engine call FUN_021C92A4: 1 done, 0 refused */
#define GET ((void (*)(u32, u32, u32, u32 *))0x02199B30u)      /* (context + 0x3C, pool, index, record): what every stage asks for its buffers; all zero when the photo does not have it */
#define RES_TAKE ((void (*)(const u32 *, u32, u32))0x022053C0u)      /* (job, resource, 0): what a stage does at its start (FUN_022057B0); of the job only its first word is read, the context */
#define RES_GIVE ((void (*)(const u32 *, u32, u32))0x02205448u)
#define R_MIX 0x13u                     /* the resource of the stages 0x80, 0x81, 0x82, 0x85, 0x87 (table 0x025F51B4) */
#define K_SLEEP ((void (*)(u32))0x0127DC28u)
#define MIX_STATE 0x027A8790u           /* the picture engine's own state byte: 0 closed; open (FUN_020D4834) refuses everything else, close (FUN_020D4528) makes it 0 again.  Three callers elsewhere (FUN_0229DA48) open it without resource 0x13 */
#define MIX_WAITS 30u                   /* times 10 ms */
#define L1 ((const volatile u32 *)0x0011C000u)      /* the kernel's page table, only read: one word for each MB (merge3.c) */
#define L1_NOCACHE 0x56C12u                             /* the three words that picture memory has when photos are made, 16 MB blocks, all may read and write: not cached (playback, RAW conversion), */
#define L1_CACHED 0x56C16u                              /* cached (photos), */
#define L1_MOVIE 0x56C06u                               /* cached, without "no code runs from here" (photos once the camera was in movie mode).  For reading, writing and cache work the same as the one before.  Any other word: no */
#define E_TMOUT ((i32)-50)
#define MIX ((u32(*)(u32, const u32 *, const u32 *const *, u32, const u32 *))0x021C92A4u)      /* the picture engine's blend itself (h7x.c) */
#define TAB 0x0288E500u                 /* its table, filled before every start by whoever starts it */
#define dsb() __asm__ volatile("dsb" ::: "memory")

/* the one proven geometry (cl_geo of dsp_harness.c, plus the curve) */
#define PITCH 0x3400u
#define ROWS 4608u
#define BYTES (ROWS * PITCH)
#define CURVE 0x02885590u
#define LAST_ROW ((ROWS - 1u) * PITCH + 0x1A00u)             /* where in O the last two stores of a whole job go */
#define LAST_BUT_ONE ((ROWS - 2u) * PITCH + 0x1A04u)

enum { STOCK, OLD, NEW, RWB };
enum { J_RUNNING, J_DONE, J_LATE, J_SHORT, J_NOT_STARTED };
#define G5_RING 16u
struct job {                /* one DSP job, or a frame for which none was started */
    u32 what;               /* version | gate << 4 | result << 8 | number of the call << 16.  gate: 0 the proven geometry; 1..3 record A, B, O; 4..6 A/B, A/O, B/O overlap; 7 the curve; 8 not asked (stock for the rest of the boot) */
    u32 start, ticks;       /* KTICK when it started; how long */
    u32 msgs;               /* NEW, RWB: the message counter read behind it, else ~0 */
    u32 shape;              /* A's stride | rows << 16, as the DSP gets them */
    u32 o;                  /* address of O */
};

/* what happened since the boot; read over USB behind every shot (camloop: shotcard.json, clst_guard).  The first 13 words are those of clst_guard.c */
struct {
    u32 magic;              /* 'CGRD' */
    u32 state;              /* 0 our kernel (either driver), 1 the stock program is back for the rest of the boot, 2 neither copy is right: no CLST job any more */
    u32 calls;              /* CLST jobs asked for */
    u32 bad_sum;            /* program 7 was not as expected before a job */
    u32 late;               /* jobs stopped at the time limit */
    u32 why;                /* why the kernel went: 1 checksum, 2 time limit, 3 rows missing */
    u32 sum;                /* the last checksum of program 7 */
    u32 ticks;              /* the last job, 10 ms */
    u32 go_clr;             /* at the last stop: the go bit cleared within the bound */
    u32 stop_ctrl;          /* host-port control before it */
    u32 stop_state;         /* the driver's state byte before it */
    i32 stop_unreg, stop_give;
    u32 guard;              /* 8: the words from here on are there, those of clst_guard5.c first */
    u32 rows_missing;       /* jobs of our driver that ended with rows missing */
    u32 by[3];              /* jobs started with STOCK, OLD, NEW in RAM (RWB: by_rwb) */
    u32 switches;           /* how often the words were changed */
    u32 last_msgs, last_store1, last_store;         /* the three words behind the last job of our driver */
    u32 stop_at, stop_pause;                        /* the last stop: KTICK at the stop bit, ticks from there to the core reset */
    u32 n;                  /* entries written to the ring; the last one is ring[(n - 1) % 16] */
    struct job ring[G5_RING];
    /* new here */
    u32 by_rwb;             /* jobs started with RWB */
    u32 blends;             /* calls of stage 0x87 */
    u32 left_out;           /* of them: blend left out */
    u32 why8, which8;       /* the last time it was not: 1 stock for the rest of the boot, 2 not an ordinary single photo, 3 not size L, M, S or the 1.25x crop (size byte 3) in 3:2, 16:9 or 1:1, 4 record `which8` has another shape or place, 5 it is not in the camera's own list, 6 two buffers overlap, 7 the
                             * buffer plan is not ours, 8 no room in `owed`, 9 no map of ours below 128, 10 the page table, 11 a band is missing or impossible (`which8`), 12 a number of the map is 128 or more, 13 the table does not stand in memory, 14 the ARM does not see record `which8`'s memory */
    u32 made;               /* blends made up for in stage 0x88 */
    u32 made_why;           /* the last one: 1 the photo was not as g8_blend had seen it, 2 program 7 was not as expected, 3 our job was stopped at the limit, 4 rows missing, 5 stock for the rest of the boot since the blend was left out */
    u32 made_tries, made_ret, made_ticks;      /* 1: the engine was asked, 0: it was not; 0 it refused, 1 done, 2 not asked: the kept records are no longer this photo's, 3 not asked: never free; how long it all took */
    u32 plain;              /* photos without Clarity's step: O = A, copied by this core */
    u32 plain_why;          /* the last one: 1 the engine did not make B, 2 neither copy of the program is right; + 16: not copied, because a record or the page table was not as known (O then holds what lay there, as on clst-all7) */
    u32 e3;                 /* E3 of the last RWB job */
    u32 made_waits;         /* the last blend that was made up for: how many times 10 ms until the engine was free */
    u32 made_dead;          /* which kept record was not the photo's any more: 1 + its number (P_..), 7 = the job reads another B; 0 all as kept */
    u32 bands, x_blocks;    /* the last table of the bands: words that are not 0 (of 72), blocks that the DSP blends (of 3,780) */
    u32 map_bits;           /* every bit that any number of that map has, in each of the four bytes: 0x80 in one of them = not our job */
    u32 tab_at;             /* where it lies */
#if C13_BOX
    u32 shorts, full_why;   /* jobs of RWBM_FEW rows; why the last job of ours with all rows had them: 1 multiple exposure, 2 the photo is not made from the known rows, 3 the photo goes past stage 0x16, 4 what lies behind O is not this photo's own B, or not all of O's ten pieces are its own, 5 another size or shape than L 3:2 and the 1.25x crop 3:2 */
    u32 box_bad;            /* jobs of ours that were not started, because the mailbox in the DSP's memory was not the one asked for */
    u32 box_at, box_got;    /* the last such one: which of its seven words, and what stood there */
    u32 looks;              /* C13_LOOK: how often the DSP's data memory was copied to LOOK_AT; else 0 */
#endif
} cg = {.magic = 0x44524743u, .guard = 12u};

/* the pictures of an ordinary photo, L 3:2.  `at` = where they lay in rwb1..rwb4 on the camera and lie in every ordinary photo; the DSP is given the first three.  0: anywhere that fits */
enum { P_A, P_O, P_E3, P_B, P_S4, P_MAP, NP };
static const struct { u32 at; u16 pitch, rows; u8 index; } shape[NP] = {      /* pool 0x53 (FUN_021ACB10); pitch = width in all of them */
    {RWBM_A_AT, 0x3400, 4608, 0x0A}, {0u, 0x3400, 4608, 0x14}, {RWBM_E3_AT, RWBM_PITCH_E3, RWBM_ROWS_E3, 0x11}, {0u, 0x3400, 4608, 0x15},
    {RWBM_E3_AT + RWBM_E4_FROM_E3, RWBM_PITCH_E4, RWBM_ROWS_E4, 0x13}, {RWBM_E3_AT - RWBM_MAP_BELOW_E3, RWBM_PITCH_MAP, RWBM_ROWS_MAP, 0x1B}};      /* small E4 and the map: the DSP counts their places from E3, so they may lie nowhere else */
#define O_PIECES 0x03C00000u              /* O's own ten pieces of 6 MB */
typedef char chk16[(BYTES <= O_PIECES && 192u * PITCH + BYTES == 0x03CF0000u) ? 1 : -1];
typedef char chk10[(RWBM_ROWS == ROWS && RWBM_PITCH_MAP * RWBM_ROWS_MAP == RWBM_TABLE_BEHIND_MAP && RWBM_BANDS * RWBM_BAND_ROWS == ROWS && RWBM_TABLE_WORDS == 2u * RWBM_BANDS && RWBM_LAST_FROM_O == LAST_ROW && RWBM_LAST1_FROM_O == LAST_BUT_ONE && G8_MSGS == RWBM_MESSAGES) ? 1 : -1];
#define PLAN ((const volatile u32 *)0x025F48E4u)      /* the plan of ordinary photos: small E4 (stock gives it back at the end of stage 0x82), E3 and the map (0x87).  All three are kept to the end of 0x88 */
#define PLAN_OK (PLAN[0] == 0x13530288u && PLAN[24] == 0x11530288u && PLAN[26] == 0x1B530288u)

#define N_OWED 4u
static struct owed {
    volatile u32 ctx;       /* 0: free */
    u32 r[NP][7];           /* our copies of the records */
    u32 tab;                /* checksum of the table of the bands behind the map */
} owed[N_OWED];             /* photos whose B nobody has made yet */

static volatile u32 cg_owe;                      /* the hook has stopped a job and still holds the DSP lock */
static u32 cg_in = OLD;                          /* the version whose words lie in RAM */
static u32 cg_run, cg_o, cg_short;               /* for cg_wait: the version of the job that runs, its O; from cg_wait: rows missing */

#if C12_SUM
static u32 sum7(u32 at) {                        /* the same number, eight words a load */
    u32 p = at, i, h = 0x811C9DC5u;
    for (i = 0; i < P7_WORDS / 8u; i++) {
        register u32 a __asm__("r4"), b __asm__("r5"), c __asm__("r6"), d __asm__("r7"), e __asm__("r8"), f __asm__("r9"), g __asm__("r10"), k __asm__("ip");
        __asm__ volatile("ldmia %0!, {r4, r5, r6, r7, r8, r9, r10, ip}" : "+r"(p), "=r"(a), "=r"(b), "=r"(c), "=r"(d), "=r"(e), "=r"(f), "=r"(g), "=r"(k)::"memory");
        h = (h ^ a) * 0x01000193u; h = (h ^ b) * 0x01000193u; h = (h ^ c) * 0x01000193u; h = (h ^ d) * 0x01000193u;
        h = (h ^ e) * 0x01000193u; h = (h ^ f) * 0x01000193u; h = (h ^ g) * 0x01000193u; h = (h ^ k) * 0x01000193u;
    }
    return h;
}
typedef char chk12s[P7_WORDS % 8u ? -1 : 1];
#else
static u32 sum7(u32 at) {
    const volatile u32 *p = (const volatile u32 *)at;
    u32 i, h = 0x811C9DC5u;
    for (i = 0; i < P7_WORDS; i++) h = (h ^ p[i]) * 0x01000193u;      /* every step is one to one: one changed word always changes the result */
    return h;
}
#endif

static void sync(void) {                         /* everything written to program 7 is in memory when this returns */
    u32 a;
    dsb();
    for (a = P7 & ~31u; a < P7 + 4u * P7_WORDS; a += 32u) __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" ::"r"(a) : "memory");      /* DCCMVAC */
    dsb();
}

#if !C13_PACK
static void words(const u16 (*run)[2], u32 n, const u32 *w) {
    u32 i, k;
    for (i = 0; i < n; i++)
        for (k = 0; k < run[i][1]; k++) R32(P7 + run[i][0] + 4u * k) = *w++;
}
#endif

#if C13_PACK
/* ---- the tables, packed.  Units of 16 bits; a copy counts back in program 7 itself, where every place below the one being written is final already.  What comes out is not believed: the checksum of the whole program stands in front of every job.
 * Bounds: one unit is written per round, as many as the runs have; a copy never reads below the program */
struct bits { const u32 *s; u32 at; };
static u32 take(struct bits *b, u32 n) {
    u32 v = 0;
    for (; n; n--, b->at++) v = v << 1 | (b->s[b->at >> 5] >> (31u - (b->at & 31u)) & 1u);
    return v;
}
static void lz(const u16 (*run)[2], u32 n, const u32 *s) {
    struct bits b = {s, 0};
    u32 i, k, o, d = 0, left = 0;
    for (i = 0; i < n; i++)
        for (k = 0; k < 2u * run[i][1]; k++) {
            o = run[i][0] + 2u * k;
            if (!left) {
                if (!take(&b, 1u)) { *(volatile u16 *)(P7 + o) = (u16)take(&b, 16u); continue; }
                d = 2u * take(&b, take(&b, 1u) ? 14u : 7u) + 2u;
                while (left < 14u && !take(&b, 1u)) left++;
                left = 1u << left | take(&b, left);
            }
            left--;
            *(volatile u16 *)(P7 + o) = o < d ? 0 : *(volatile u16 *)(P7 + o - d);
        }
}
static void back(const u16 (*run)[2], u32 n) {   /* NEW or RWB -> OLD: Fujifilm's words out of the camera's own second copy, then all words that are our kernel's */
    u32 i, k;
    for (i = 0; i < n; i++)
        for (k = 0; k < run[i][1]; k++) R32(P7 + run[i][0] + 4u * k) = R32(P7_OBJ2 + run[i][0] + 4u * k);
    lz(gk_run, GK_RUNS, gk_lz);
}
#else
static void back(void) {                         /* RWB -> OLD.  Is the backup damaged, the checksum in front of the next job says so, as with any other wrong word */
    u32 i, k;
    for (i = 0; i < G8_RUNS; i++)
        for (k = 0; k < g8_run[i][1]; k++) R32(P7 + g8_run[i][0] + 4u * k) = R32(P7_OBJ2 + g8_run[i][0] + 4u * k);
    words(g8k_run, G8K_RUNS, g8k_old);           /* and those that are our kernel's */
}
#endif

static void put(u32 v) {                         /* the words in which the version in RAM and OLD differ go back, then those in which v and OLD differ */
#if C13_PACK
    if (cg_in == NEW) back(g5_run, G5_RUNS);
    if (cg_in == RWB) back(g8_run, G8_RUNS);
    if (v == NEW) lz(g5_run, G5_RUNS, g5_lz);
    if (v == RWB) lz(g8_run, G8_RUNS, g8_lz);
#else
    if (cg_in == NEW) words(g5_run, G5_RUNS, g5_old);
    if (cg_in == RWB) back();
    if (v == NEW) words(g5_run, G5_RUNS, g5_new);
    if (v == RWB) words(g8_run, G8_RUNS, g8_new);
#endif
    sync();
    cg_in = v;
    cg.switches++;
}

static void to_stock(u32 why) {
    volatile u32 *p = (volatile u32 *)P7;
    const volatile u32 *q = (const volatile u32 *)P7_OBJ2;
    u32 i;
    if (!cg.why) cg.why = why;
    cg.state = 2;
    if (sum7(P7_OBJ2) != CG_STOCK) return;
    for (i = 0; i < P7_WORDS; i++) p[i] = q[i];
    sync();
    if (sum7(P7) == CG_STOCK) cg.state = 1;
}

/* 0 = the one geometry our driver is proven for: its row pitch and tile layout are constants, so with another one its stores would go to wrong places */
#define LOW_TOP 0x40000000u
#define HIGH_TOP 0xBD000000u            /* photos piled up in front of the coder: O and B may lie in memory bank 1 or 2, too.  Only RWB may store there (its ceiling, 0xBCFFE600); no picture of ours above this */
static u32 geo(const u32 *const *D, u32 curve, u32 top) {
    u32 i, j, b[3];
    for (i = 0; i < 3u; i++) {
        const u32 *d = D[i];
        if ((u32)d - 0x1000u >= 0x7FFFF000u || (u32)d & 3u) return 1u + i;
        b[i] = d[1];
        if (d[3] != PITCH || d[4] != PITCH || d[5] != ROWS || (b[i] & 63u) || b[i] < 0x10000000u || b[i] > (i ? top : LOW_TOP) - BYTES) return 1u + i;      /* so all of it lies below `top` */
        for (j = 0; j < i; j++) if ((b[i] > b[j] ? b[i] - b[j] : b[j] - b[i]) < BYTES) return 3u + i + j;
    }
    return curve == CURVE ? 0 : 7u;
}

/* ---- B: left out in stage 0x87, made up for in 0x88 */
static struct owed *owed_of(u32 ctx) {
    u32 i;
    for (i = 0; i < N_OWED; i++) if (owed[i].ctx == ctx) return &owed[i];
    return 0;
}

static u32 no8(u32 why, u32 which) { cg.why8 = why; cg.which8 = which; return 0; }

static u32 mapped_n(u32 a, u32 size);
/* may this photo's blend be left out?  r: the records as the stage has them */
static u32 gate8(u32 ctx, const u32 *const *r, struct owed *w) {
    u32 i, k, t[7], a[NP], n[NP];
    if (cg.state) return no8(1u, cg.state);
    /* exposure mode 0x21..0x24 = P, S, A, M, or HDR 0x2C, whose merged picture goes through the same stages (filters 0x20 and the rest are not ordinary photos); drive single or CL / CH (1); a shot, not a conversion; the byte that halo2 asks for too */
    if ((R8(ctx + 0x5B0u) - 0x21u > 3u && R8(ctx + 0x5B0u) != 0x2Cu) || R8(ctx + 0x5ACu) > 1u || R8(ctx + 0x3Bu) || R8(ctx + 0x617u)) return no8(2u, R8(ctx + 0x5B0u) | (u32)R8(ctx + 0x5ACu) << 8 | (u32)R8(ctx + 0x3Bu) << 16 | (u32)R8(ctx + 0x617u) << 24);
    if (R8(ctx + 0xA2Au) > 3u || (u32)R8(ctx + 0x5BEu) - 1u > 2u) return no8(3u, R8(ctx + 0xA2Au) | (u32)R8(ctx + 0x5BEu) << 8);
    if (!PLAN_OK) return no8(7u, 0);
    for (i = 0; i < NP; i++) {
        const volatile u32 *d = r[i];
        if ((u32)d - 0x1000u >= 0x7FFFF000u || (u32)d & 3u) return no8(4u, i);
        for (k = 0; k < 7u; k++) w->r[i][k] = d[k];                   /* one look; from here on only the copy */
        d = w->r[i];
        a[i] = d[1];
        n[i] = (u32)shape[i].pitch * shape[i].rows + (i == P_MAP ? RWBM_TABLE_BYTES : i == P_O ? O_PIECES - BYTES : 0u);      /* (the table lies right behind the map, in the same block of 6 MB.  O: with the rest of its tenth piece) */
        if ((d[0] & 0xFFu) != a[i] >> 30 || d[3] != shape[i].pitch || d[4] != shape[i].pitch || d[5] != shape[i].rows || (a[i] & 63u) || a[i] < 0x10000000u || a[i] > (i == P_O || i == P_B ? HIGH_TOP : LOW_TOP) - n[i] || (shape[i].at && a[i] != shape[i].at)) return no8(4u, i);
        if (a[i] >= LOW_TOP && !mapped_n(a[i], n[i])) return no8(14u, i);      /* bank 1, 2: only while the memory chip is on */
        GET(ctx + 0x3Cu, 0x53u, shape[i].index, t);
        if (t[1] != a[i]) return no8(5u, i);
        for (k = 0; k < i; k++) if (a[i] < a[k] + n[k] && a[k] < a[i] + n[i]) return no8(6u, i | k << 8);
    }
    return 1u;
}

/* do the kept records still describe this photo's pictures?  Asked right in front of the engine, which stores 61 MB where the record of B points: the camera's own list must name the same six addresses, and the job that will read B
 * must have been given that very B.  0 = yes, else which one is not */
static u32 dead(const struct owed *w, const u32 *b) {
    u32 i, t[7];
    if ((u32)b - 0x1000u >= 0x7FFFF000u || (u32)b & 3u || b[1] != w->r[P_B][1]) return 7u;
    for (i = 0; i < NP; i++) {
        GET(w->ctx + 0x3Cu, 0x53u, shape[i].index, t);
        if (t[1] != w->r[i][1]) return 1u + i;
    }
    return 0;
}

static void dc_ci(u32 a, u32 n);
/* clst-all7x's blend (h7x.c, blend): small E4 in slot 3 (x8), E3 in slot 2 (x4), A in slot 0 without any weight; no number of this map is 128 or more */
static u32 blend3(const struct owed *w) {
    const u32 *slot[5] = {w->r[P_A], w->r[P_MAP], w->r[P_E3], w->r[P_S4], w->r[P_MAP]};
    u32 m, tp[2] = {TAB, 2u}, prm[5] = {1u, (u32)tp, 0u, 0u, 0u};
    for (m = 0; m < 256u; m += 2u) R32(TAB + 2u * m) = m < 128u ? (2u * m | 3u << 8 | 2u << 12) | (2u * m + 2u | 3u << 8 | 2u << 12) << 16 : (2u << 8 | 2u << 12) * 0x10001u;
    dc_ci(TAB, 0x200u);
    return MIX(w->ctx, prm, slot, 5u, w->r[P_B]);
}

static u32 make_b(struct owed *w, const u32 *b, u32 why) {      /* 1: B is there.  b: the record of B that the job will get */
    u32 job[1] = {w->ctx}, t = KTICK, i = 0, r = 2u, asked = 0;
    RES_TAKE(job, R_MIX, 0);
    if (!(cg.made_dead = dead(w, b))) {
        while (R8(MIX_STATE) && i < MIX_WAITS) { K_SLEEP(10u); i++; }      /* somebody without the resource has it open: a call now would be refused, close the engine under him and raise ERR_SYSTEM_HALT */
        r = 3u;
        if (!R8(MIX_STATE)) {
            asked = 1u;
            FLG_CLR(~0x10u);                      /* DSP, picture engine and the wait for a resource (RES_TAKE) use the same flag: nothing of what was before may end the engine's wait, so this comes behind the take */
            r = blend3(w);
        }
    }
    RES_GIVE(job, R_MIX, 0);
    w->ctx = 0;
    cg.made++;
    cg.made_why = why;
    cg.made_tries = asked;
    cg.made_waits = i;
    cg.made_ret = r;
    cg.made_ticks = KTICK - t;
    return r == 1u;
}

static void dc_ci(u32 a, u32 n) {
    u32 e = a + n;
    for (; a < e; a += 32u) __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" ::"r"(a) : "memory");      /* DCCIMVAC */
    dsb();
}

#define mapped(a) mapped_n((a), BYTES)
static u32 mapped_n(u32 a, u32 size) {           /* may this core read and write all of the picture at a?  (at most 60 words of the page table; merge3.c asks the same way before it writes into A) */
    u32 i, e = (a + size - 1u) >> 20;
    for (i = a >> 20; i <= e; i++) { u32 w = L1[i] ^ i >> 4 << 24; if (w != L1_NOCACHE && w != L1_CACHED && w != L1_MOVIE) return 0; }
    return 1;
}

/* O = A: the photo without Clarity's step.  Only for whole records of the known shape in memory that is mapped for this core; else O stays as it is, as on clst-all7 */
__attribute__((minsize)) static void plain(const u32 *const *D, u32 why) {
    u32 y, k, a, o;
    cg.plain_why = why | 16u;
    if ((u32)D[0] - 0x1000u >= 0x7FFFF000u || (u32)D[0] & 3u || (u32)D[2] - 0x1000u >= 0x7FFFF000u || (u32)D[2] & 3u) return;
    a = D[0][1]; o = D[2][1];
    if (D[0][3] != PITCH || D[2][3] != PITCH || D[0][5] != ROWS || D[2][5] != ROWS || ((a | o) & 63u) || a < 0x10000000u || a > LOW_TOP - BYTES || o < 0x10000000u || o > HIGH_TOP - BYTES || (a < o ? o - a : a - o) < BYTES || !mapped(a) || !mapped(o)) return;
    for (y = 0; y < ROWS; y++, a += PITCH, o += PITCH) {
        const u32 *s = (const u32 *)a;
        volatile u32 *d = (volatile u32 *)o;
        dc_ci(a, PITCH);
        for (k = 0; k < PITCH / 4u; k += 4u) { d[k] = s[k]; d[k + 1u] = s[k + 1u]; d[k + 2u] = s[k + 2u]; d[k + 3u] = s[k + 3u]; }
        dc_ci(o, PITCH);
    }
    cg.plain++;
    cg.plain_why = why;
}


/* ---- stage 0x87 (h10.c's h7_blend asks; resource 0x13: one photo at a time) */
#define TAB_AT(w) ((w)->r[P_MAP][1] + RWBM_TABLE_BEHIND_MAP)
#define MARK 0x4D415030u                /* 'MAP0' + the band: this line was written for this photo */
static struct owed *g10_w;                       /* between g10_gate and g10_leave: the entry that is being filled */

static u32 tab_sum(u32 a) {                      /* of the table as it lies in memory, not in a cache */
    const volatile u32 *p = (const volatile u32 *)a;
    u32 i, h = 0x811C9DC5u;
    dc_ci(a, RWBM_TABLE_BYTES);
    for (i = 0; i < RWBM_TABLE_WORDS; i++) h = (h ^ p[i]) * 0x01000193u;
    return h;
}

/* r: the six records in the order of shape[], or 0: this photo has no map of ours below 128.  1 = its blend may be left out, now the bands.  Called for EVERY photo in stage 0x87: an entry that a given-up photo left under the same context must go */
__attribute__((used, noinline, minsize)) u32 g10_gate(u32 ctx, const u32 *const *r) {
    struct owed *w = owed_of(ctx);
    cg.blends++;
    g10_w = 0;
    if (w) w->ctx = 0;
    else w = owed_of(0);
    if (!r) return no8(9u, 0);
    if (!w) return no8(8u, 0);
    if (!gate8(ctx, r, w)) return 0;
    if (!mapped_n(w->r[P_MAP][1], RWBM_TABLE_BEHIND_MAP + RWBM_TABLE_BYTES)) return no8(10u, 0);
    g10_w = w;
    return 1u;
}

/* band b (128 rows of the photo = 32 of the map, and the one behind them): acc = 1,664 bytes of this core's own.  line: 64 bytes, [0], [1] the words for column 0 and 1, [2] every bit that any number of these rows has, [3] MARK + b */
__attribute__((used, noinline)) void g10_band(u32 map, u32 b, u32 *acc, volatile u32 *line) {
    const u32 n = RWBM_PITCH_MAP / 4u;
    u32 y = b * (RWBM_BAND_ROWS / 4u), e = y + RWBM_BAND_ROWS / 4u + 1u, i, c, all = 0;
    if (e > RWBM_ROWS_MAP) e = RWBM_ROWS_MAP;      /* (behind the last row it stands again) */
    for (i = 0; i < n; i++) acc[i] = 0;
    for (; y < e; y++) {
        const u32 *q = (const u32 *)(map + y * RWBM_PITCH_MAP);
        dc_ci((u32)q, RWBM_PITCH_MAP);           /* the DSP wrote it */
        for (i = 0; i < n; i += 4u) { acc[i] |= q[i]; acc[i + 1u] |= q[i + 1u]; acc[i + 2u] |= q[i + 2u]; acc[i + 3u] |= q[i + 3u]; }
    }
    for (c = 0; c < 2u; c++) {
        const u32 *p = acc + c * (n / 2u);
        u32 blocks = c ? RWBM_BLOCKS1 : RWBM_BLOCKS0, first = blocks, last = 0;
        for (i = 0; i < blocks; i++, p += 4u) {    /* a block: 16 numbers, and the next one, which its last samples look at too */
            u32 v = p[0] | p[1] | p[2] | p[3];
            all |= v;
            if (p + 4u < acc + n) v |= p[4] & 0xFFu;
            if (v) { if (first == blocks) first = i; last = i; }
        }
        line[c] = first < blocks ? (last - first + 1u) << 8 | first : 0;
    }
    line[2] = all;
    line[3] = MARK + b;
    dc_ci((u32)line, 64u);                       /* handed over */
}

/* the bands are done (line: 36 of them): the table goes behind the map and to memory, and the photo into `owed` */
__attribute__((used, noinline)) u32 g10_leave(u32 ctx, const volatile u32 *line) {
    struct owed *w = g10_w;
    u32 b, c, v, h = 0x811C9DC5u, all = 0, bands = 0, blocks = 0;
    volatile u32 *t;
    g10_w = 0;
    if (!w) return no8(8u, 1u);
    dc_ci((u32)line, 64u * RWBM_BANDS);
    t = (volatile u32 *)TAB_AT(w);
    for (c = 0; c < 2u; c++)
        for (b = 0; b < RWBM_BANDS; b++) {
            const volatile u32 *l = line + 16u * b;
            v = l[c];
            all |= l[2];
            if (l[3] != MARK + b || (v && (!(v >> 8) || (v & 0xFFu) + (v >> 8) > (c ? RWBM_BLOCKS1 : RWBM_BLOCKS0)))) return no8(11u, c << 8 | b);
            *t++ = v;
            h = (h ^ v) * 0x01000193u;
            bands += v != 0;
            blocks += v >> 8;
        }
    cg.map_bits = all;
    cg.bands = bands;
    cg.x_blocks = blocks;
    cg.tab_at = TAB_AT(w);
    if (all & 0x80808080u) return no8(12u, all);  /* a number of 128 or more: not this job's law */
    if (tab_sum(TAB_AT(w)) != h) return no8(13u, 0);
    w->tab = h;
    dsb();
    w->ctx = ctx;
    cg.left_out++;
    return 1u;
}

#if C12_MAP
/* ---- Fujifilm's halo map without the engine: what stages 0x85 (two passes x8) and 0x86 make of the 26 x 18 numbers.
 * The law [hw]: linear between the nodes, low pass (2 6 16 25 30 25 16 6 2) / 128, across first, each pass rounded.  As weights of the four nodes around, per phase, of 1024: 0 83 858 83 | 0 34 828 162 | 10 748 266 | 2 636 386 | 512 512, then mirrored (never more than three).
 * Above and below the first and last row stand again; right of column 24 the first pass sees number 27 only (the engine reads two samples past an odd pair; the numbers go on there).
 * Every sample that goes in must be below 128: then no sum leaves its 16 bits, two samples go through one multiplication.  With a number of 128 or more the first pass is made one sample at a time (slow12); the second one only when all that came out of it is below 128: then the map is too (positive weights, sum 1).
 * Three bands (96 rows of the map, 12 of the nodes) a piece; zero stays as stage 0x7F wrote it. */
#define M12_LO 0x007F007Fu
#define M12_W (RWBM_PITCH_MAP / 4u)              /* words in a row: two for a node */
#define M12_N (RWBM_PITCH_MAP / 8u)              /* nodes across, 208; down: 144 */
#define M12_R (RWBM_ROWS_MAP / 8u)
#define M12_PIECES (RWBM_BANDS / 3u)
struct m12 {
    u32 c[4][M12_N / 4u], d[4][M12_N / 2u];      /* first pass across, and differences of two rows of it, + 128, two samples a word (rings) */
    u8 n[16][M12_N];                             /* nodes */
    u32 h[4][M12_W], e[4][2u * M12_W];           /* second pass: the same two rings */
    u32 extra[M12_W];
};
typedef char chk17[(__builtin_offsetof(struct m12, n) == 2496u && __builtin_offsetof(__typeof__(cg), n) == 96u && __builtin_offsetof(__typeof__(cg), ring) == 100u) ? 1 : -1];     /* h17.c counts on these */
typedef char chk12m[(sizeof(struct m12) <= 0xA900u && M12_N == 208u && M12_R == 144u && RWBM_BANDS == 36u && RWBM_BAND_ROWS == 128u) ? 1 : -1];
static const u8 up12[3] = {17, 5, 1}, dn12[3] = {81, 133, 193};      /* phases 1..3, of 512; 5..7 the other way round */

/* a row of w nodes enlarged across, but only nodes x0 .. x1 - 1.  last: the node that stands for all behind number w - 2 */
__attribute__((noinline)) static void across12(u32 *h, const u8 *n, u32 x0, u32 x1, u32 w, u32 last) {
    const u8 *z = n + w - 2u;
    i32 b = n[x0], c = n + x0 < z ? n[x0 + 1u] : n[last], d, q = c - b, p = b - n[x0 ? x0 - 1u : 0], r, t;      /* p, q, r: from each node to the next */
    u32 x = x1 - x0;
    h += 2u * x0;
    for (n += x0 + 2u; x; x--, n++) {
        d = n <= z ? *n : z[2u + last - w];
        r = d - c;
        if (!(p | q | r)) h[0] = h[1] = (u32)b * 0x01010101u;
        else {
            t = 512 + 1024 * b;
            h[0] = (u32)(83 * (q - p) + t) >> 10 | (u32)(162 * q - 34 * p + t) >> 10 << 8 | (u32)(266 * q - 10 * p + t) >> 10 << 16 | (u32)(386 * q - 2 * p + t) >> 10 << 24;
            t = 512 + 1024 * c;
            h[1] = (u32)(b + c + 1) >> 1 | (u32)(2 * r - 386 * q + t) >> 10 << 8 | (u32)(10 * r - 266 * q + t) >> 10 << 16 | (u32)(34 * r - 162 * q + t) >> 10 << 24;
        }
        h += 2; b = c; c = d; p = q; q = r;
    }
}
/* o = base + (wd (dn - 128) - wu (up - 128)) / 2^S, rounded: base = n words of four samples, up and dn two samples a word.  k holds rounding, the two 128 and 64 (32) whole units, which `less` takes away again */
#define DOWN12(name, S) \
__attribute__((naked, noinline)) static void name(u32 *o, const u32 *base, const u32 *up, const u32 *dn, u32 wu, u32 wd, u32 k, u32 mask, u32 less, const u32 *end) { \
    __asm__("push {r4, r5, r6, r7, r8, r9, r10, r11, lr}\n add r4, sp, #36\n ldm r4, {r4, r5, r6, r7, r8, r9}\n" \
            "1: ldm r2!, {r10, r11}\n ldm r3!, {r12, lr}\n mla r12, r12, r5, r6\n mla lr, lr, r5, r6\n mls r12, r10, r4, r12\n mls lr, r11, r4, lr\n ldr r10, [r1], #4\n" \
            "and r12, r7, r12, lsr #" #S "\n and lr, r7, lr, lsr #" #S "\n orr r12, r12, lr, lsl #8\n add r10, r10, r12\n sub r10, r10, r8\n str r10, [r0], #4\n cmp r1, r9\n bne 1b\n" \
            "pop {r4, r5, r6, r7, r8, r9, r10, r11, pc}"); \
}
DOWN12(by512, 9)
DOWN12(by1024, 10)
/* row k (0..7) between two rows: h, g = rows y and y + 1 enlarged across; u, v, t = differences y - (y - 1), (y + 1) - y, (y + 2) - (y + 1); n words, not 0 */
static void row12(u32 *o, u32 k, const u32 *h, const u32 *g, const u32 *u, const u32 *v, const u32 *t, u32 n) {
    u32 i, a, b;
    if (!k) by1024(o, h, u, v, 83u, 83u, 0x82008200u, 0x003F003Fu, 0x20202020u, h + n);
    else if (k == 4u) for (i = 0; i < n; i++) o[i] = (h[i] | g[i]) - ((h[i] ^ g[i]) >> 1 & 0x7F7F7F7Fu);
    else {
        if (k < 4u) { a = up12[k - 1u]; b = dn12[k - 1u]; }
        else { a = dn12[7u - k]; b = up12[7u - k]; h = g; u = v; v = t; }
        by512(o, h, u, v, a, b, (256u + 64u * 512u + 128u * a - 128u * b) * 0x10001u, M12_LO, 0x40404040u, h + n);
    }
}
/* two samples a word: q - a + 128 */
static void less12(u32 *e, const u32 *q, const u32 *a, u32 n) {
    for (; n; n--, a++, q++, e += 2) {
        e[0] = (*q & M12_LO) + 0x00800080u - (*a & M12_LO);
        e[1] = (*q >> 8 & M12_LO) + 0x00800080u - (*a >> 8 & M12_LO);
    }
}
/* has block i (16 numbers of 33 rows, and the first of the next block) anything?  q: 32 rows, x: the 33rd or 0 */
static u32 any12(const u32 *q, const u32 *x, u32 i, u32 lo, u32 hi) {
    u32 y, v = 0;
    if (4u * i + 4u < 2u * lo || 4u * i >= 2u * hi) return 0;
    q += 4u * i;
    for (y = 0; y < 32u; y++, q += M12_W) { v |= q[0] | q[1] | q[2] | q[3]; if (4u * i + 4u < M12_W) v |= q[4] & 0xFFu; }
    if (x) { x += 4u * i; v |= x[0] | x[1] | x[2] | x[3]; if (4u * i + 4u < M12_W) v |= x[4] & 0xFFu; }
    return v;
}
/* row s + 1 of the second pass across, and what it is more than row s */
static void next12(struct m12 *w, u32 s, u32 top, u32 end, u32 lo, u32 hi) {
    across12(w->h[(s + 1u) & 3u], w->n[(s + 1u < end ? s + 1u : end - 1u) - top], lo, hi, M12_N, M12_N - 1u);      /* (below the last row it stands again) */
    less12(w->e[s & 3u] + 4u * lo, w->h[(s + 1u) & 3u] + 2u * lo, w->h[s & 3u] + 2u * lo, 2u * (hi - lo));
}
/* the same for the first pass */
static void next12c(struct m12 *w, const u8 *num, u32 s) {
    across12(w->c[(s + 1u) & 3u], num + 32u * (s + 1u < 18u ? s + 1u : 17u), 0, 26u, 26u, 27u);
    less12(w->d[s & 3u], w->c[(s + 1u) & 3u], w->c[s & 3u], M12_N / 4u);
}
/* row k between rows b and c of the first pass, one sample at a time, for numbers up to 255: the law as it stands.  a = the row before b, e = the one behind c */
static const u16 all12[15] = {83, 858, 83, 34, 828, 162, 10, 748, 266, 2, 636, 386, 0, 512, 512};
__attribute__((noinline, minsize)) static void slow12(u8 *o, u32 k, const u8 *a, const u8 *b, const u8 *c, const u8 *e) {
    const u16 *t;
    u32 x;
    if (k > 4u) { a = b; b = c; c = a; a = e; k = 8u - k; }
    for (t = all12 + 3u * k, x = 0; x < M12_N; x++) o[x] = (u8)((t[0] * a[x] + t[1] * b[x] + t[2] * c[x] + 512u) >> 10);
}
/* map 0: only the first pass, for piece p; -> every bit that a sample of it has (0x80 in one of the four bytes: this map reaches 128).  With a map: of the samples held at 127, for our DSP words know no more; h17.c makes the squares that this changes.
 * piece p of the map at `map`: num = the numbers (rows of 32), w = this core's own room, line = 64 bytes a band as g10_band leaves them; *stop != 0: nothing more is written */
__attribute__((used, noinline)) u32 g12_map(u32 map, const u8 *num, u32 p, struct m12 *w, volatile u32 *line, const volatile u32 *stop) {
    const u32 r0 = 12u * p, r1 = r0 + 12u, top = r0 ? r0 - 1u : 0, end = r1 + 3u < M12_R ? r1 + 3u : M12_R;      /* nodes: rows r0 .. r1 - 1 are ours; needed: top .. end - 1 */
    u32 y, x, k, i, b, c, lo = M12_N / 4u, hi = 0, all = 0, n, big = 0;
    for (i = 0; i < 18u * 8u; i++) big |= ((const u32 *)(const void *)num)[i];
    i = top >> 3;
    across12(w->c[(i - 1u) & 3u], num + 32u * (i ? i - 1u : 0), 0, 26u, 26u, 27u);      /* (above row 0 stands row 0) */
    next12c(w, num, i - 1u);
    next12c(w, num, i);
    next12c(w, num, i + 1u);
    for (y = top; y < end; y++) {
        u32 *d = (u32 *)(void *)w->n[y - top];
        if (y >> 3 != i) { i = y >> 3; next12c(w, num, i + 1u); }
        if (big & 0x80808080u) slow12((u8 *)d, y & 7u, (const u8 *)w->c[(i - 1u) & 3u], (const u8 *)w->c[i & 3u], (const u8 *)w->c[(i + 1u) & 3u], (const u8 *)w->c[(i + 2u) & 3u]);
        else row12(d, y & 7u, w->c[i & 3u], w->c[(i + 1u) & 3u], w->d[(i - 1u) & 3u], w->d[i & 3u], w->d[(i + 1u) & 3u], M12_N / 4u);
        for (x = 0; x < M12_N / 4u; x++) if (d[x]) { if (map) { k = d[x] & 0x80808080u; d[x] = (d[x] | (k - (k >> 7))) & 0x7F7F7F7Fu; } all |= d[x]; if (x < lo) lo = x; if (x >= hi) hi = x + 1u; }
    }
    if (!map) return all;
    lo *= 4u; hi *= 4u;
    lo = lo > 2u ? lo - 2u : 0;                  /* what lies outside is zero in all these rows */
    hi = hi + 1u < M12_N ? hi + 1u : M12_N;
    if (all & 0x80808080u || !all) hi = lo = 0;        /* (128 or more: g10_leave says no) */
    n = 2u * (hi - lo);
    for (i = 0; i < M12_W; i++) w->extra[i] = 0;
    if (n) {
        across12(w->h[(r0 - 1u) & 3u], w->n[0], lo, hi, M12_N, M12_N - 1u);              /* (above row 0 stands row 0) */
        next12(w, r0 - 1u, top, end, lo, hi);
        next12(w, r0, top, end, lo, hi);
        for (y = r0; y <= r1 && y < M12_R; y++) {
            u32 *o = (u32 *)(map + 8u * y * RWBM_PITCH_MAP) + 2u * lo;
            const u32 *h = w->h[y & 3u] + 2u * lo, *g = w->h[(y + 1u) & 3u] + 2u * lo, *u = w->e[(y - 1u) & 3u] + 4u * lo, *v = w->e[y & 3u] + 4u * lo, *t = w->e[(y + 1u) & 3u] + 4u * lo;
            if (*stop) return all;               /* given up: the buffer may be somebody else's soon */
            if (y == r1) { row12(w->extra + 2u * lo, 0, h, g, u, v, t, n); break; }      /* the row behind the last band */
            next12(w, y + 1u, top, end, lo, hi);
            for (k = 0; k < 8u; k++) row12(o + k * M12_W, k, h, g, u, v, t, n);
        }
    }
    for (b = 3u * p; b < 3u * p + 3u; b++) {
        const u32 *q = (const u32 *)(map + 32u * b * RWBM_PITCH_MAP), *z = b + 1u == RWBM_BANDS ? 0 : b == 3u * p + 2u ? w->extra : q + 32u * M12_W;
        volatile u32 *l = line + 16u * b;
        for (c = 0; c < 2u; c++) {
            const u32 blocks = c ? RWBM_BLOCKS1 : RWBM_BLOCKS0, at = c * (M12_W / 8u);
            for (i = 0; i < blocks && !any12(q, z, at + i, lo, hi); i++) {}
            for (k = blocks; k > i + 1u && !any12(q, z, at + k - 1u, lo, hi); k--) {}
            l[c] = i < blocks ? (k - i) << 8 | i : 0;
        }
        l[2] = all;
        l[3] = MARK + b;
        dc_ci((u32)l, 64u);                      /* handed over */
    }
    for (i = map + 8u * r0 * RWBM_PITCH_MAP, k = i + 96u * RWBM_PITCH_MAP; i < k; i += 64u) __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" ::"r"(i) : "memory");      /* DCCIMVAC: the DSP and the engine read it */
    dsb();
    return all;
}
#endif
#if C12_SHORT
/* ---- the job of RWBM_FEW rows, from row RWBM_SKIP on (clst_guard8c.c, C8_SHORT, where it was tried on the camera).  Only the DSP job of ours is short; every other job and the redo have all rows */
#define RECT ((void (*)(u32, u32, u32 *))0x021A40B0u)      /* (context, 0, record): which part of Clarity's output is taken.  Only reads */
static u32 cg_cut;                               /* for cg_wait: the job that runs is short */
#define NEXT_PLACE O_PIECES               /* O to B, where most photos have them.  No store of our DSP words ends more than 4,608 rows behind the O of the mailbox.  For this job, whose O begins 192 rows later, that is O + 0x3CF0000: O's ten pieces and the first
                                          * 960 KB of what lies behind them.  With this photo's own B there, which such a job does not use, all of it is this photo's, but for the rest of the tenth piece, which the camera's list does not know to be O's */
/* not 0: a picture of the list (36 bytes an entry) that is not O reaches into O's ten pieces: a coded file or a RAW could begin in the rest of the tenth */
static u32 beside_o(u32 o) {
    const volatile u32 *e = (const volatile u32 *)0x037311D8u;
    u32 n = R32(0x03735B34u), s;
    if (n > 0x200u) return 1u;
    for (; n; n--, e += 9) {
        s = e[5] * e[7];                         /* pitch x rows, or, without them, the size: as FUN_0219A4AC takes it */
        if (!s) s = e[4];
        if (e[3] != o && e[3] < o + O_PIECES && o < e[3] + s) return 1u;
    }
    return 0;
}
static u32 short_ok(u32 ctx, const u32 *o, u32 b) {
    u32 r[11], i, crop;
    if (b != o[1] + NEXT_PLACE || beside_o(o[1])) { cg.full_why = 4u; return 0; }      /* somebody else's picture may lie there.  The job of 4,608 rows never leaves O */
#if C13_BOX
    if (R8(ctx + 0x5AEu)) { cg.full_why = 1u; return 0; }              /* multiple exposure: O is taken as a whole */
    if (R8(ctx + 0x3FBDu) == 1u && R8(ctx + 0x616u) == 1u) { cg.full_why = 3u; return 0; }
#else
    if (R8(ctx + 0x5AEu)) return 0;              /* multiple exposure: O is taken as a whole */
    if (R8(ctx + 0x3FBDu) == 1u && R8(ctx + 0x616u) == 1u) return 0;
#endif
    crop = R8(ctx + 0xA2Au);
    if ((crop && crop != 3u) || R8(ctx + 0x5BEu) != 1u) { cg.full_why = 5u; return 0; }        /* M, S, 16:9, 1:1: O whole, as Fujifilm's job makes it.  3: the 1.25x crop, taken out of the middle: rows 640 .. 3967 of our 196 .. 4404 */
    for (i = 0; i < 11u; i++) ((volatile u32 *)r)[i] = i < 6u ? o[i] : 0;
    RECT(ctx, 0, r);
#if C13_BOX
    if (crop ? (r[7] | 4u) != 2u * 834u || r[8] != 2u * 640u || r[9] != 4992u || r[10] != 3328u : r[7] != 2u * 208u || r[8] != 2u * 224u || r[9] != 6240u || r[10] != 4160u) { cg.full_why = 2u; return 0; }        /* (| 4: from column 834, with the electronic shutter 832) */
    cg.shorts++;
    return 1u;
#else
    return r[7] == 2u * 208u && r[8] == 2u * 224u && r[9] == 6240u && r[10] == 4160u;
#endif
}
/* the 72 words once more, for bands that begin at row RWBM_SKIP: band b lies in the older bands b + 1 and b + 2, and gets the blocks of both.  (More blocks than needed cost time, no bit: where the map is zero the blend changes nothing) */
static void short_table(u32 at) {
    volatile u32 *t = (volatile u32 *)at;
    u32 c, b;
    for (c = 0; c < 2u; c++, t += RWBM_BANDS)
        for (b = 0; b < RWBM_BANDS; b++) {
            u32 p = b < RWBM_BANDS_FEW ? t[b + 1u] : 0, q = b < RWBM_BANDS_FEW ? t[b + 2u] : 0, f, e;
            if (p && q) {
                f = (p & 0xFFu) < (q & 0xFFu) ? p & 0xFFu : q & 0xFFu;
                e = (p & 0xFFu) + (p >> 8) > (q & 0xFFu) + (q >> 8) ? (p & 0xFFu) + (p >> 8) : (q & 0xFFu) + (q >> 8);
                p = (e - f) << 8 | f;
            } else p |= q;
            t[b] = p;
        }
    dc_ci(at, RWBM_TABLE_BYTES);
    dsb();
}
typedef char chk12f[(RWBM_SKIP == 192u && RWBM_BAND_ROWS == 128u && RWBM_FEW == 33u * 128u && RWBM_BANDS_FEW == 33u && ROWS - 2u * RWBM_SKIP == RWBM_FEW && RWBM_TABLE_BELOW_E3_FEW == RWBM_TABLE_BELOW_E3 + RWBM_SKIP / 4u * RWBM_PITCH_E3) ? 1 : -1];
#endif
#if C13_BOX
/* ---- in place of `bl FUN_011AA938` at 0x021CB5AC (inside the stock CLST call; the DSP is loaded and ours, its core stands still): FUN_011AA938 and FUN_011AA2B4 step by step, with the camera's own functions, and between the mailbox and the go one look.
 * The mailbox lies in the DSP's memory.  Only what is read back THERE counts: A, E3, curve, O, stride | rows, 0, 0, for the pictures of this photo and the height this job was made for.  The two sets: all rows, or RWBM_FEW rows from row RWBM_SKIP on.
 * Refused: no go.  The interrupt is registered by then, so the stock teardown behind cg_wait finds what it finds behind every job, and gives the DSP back itself */
#define BOX ((const volatile u32 *)0xFA000040u)
#define DSP_START ((u32(*)(const u32 *, u32))0x011AA938u)
#define DSP_ROUTE ((u32(*)(u32, u32))0x011AB38Cu)      /* (word 5, word 6): writes nothing at all when the second one is above 3 */
#define DSP_CACHES ((void (*)(void))0x01280BE8u)
#define IRQ_NUMBER ((u32(*)(u32))0x011B10ECu)
#define IRQ_REG ((u32(*)(u32, u32, u32))0x011B0EB0u)
#define DSP_BOX ((u32(*)(const u32 *, u32))0x011AB468u)
#define DSP_GO ((u32(*)(u32))0x011AB3D4u)
#if !C12_SHORT
#define cg_cut 0u
#endif
static const struct owed *cg_w;                  /* the photo whose job is ours: set in cg_job, for cg_start */
static u32 cg_no;                                /* for cg_wait and cg_clst: the job was refused, nothing runs */
__attribute__((used, noinline)) u32 cg_start(const u32 *box, u32 flush) {
    u32 i, r, want[7], skip = cg_cut ? RWBM_SKIP : 0;
    const struct owed *w = cg_w;
    if (cg_run != RWB || !w || box[5] > 3u || box[6] > 3u || R8(STATE) != 3u) return DSP_START(box, flush);      /* (not loaded, or a mailbox that the camera itself refuses: nothing starts, the limit in cg_wait ends it as before) */
    want[0] = w->r[P_A][1] + skip * PITCH;
    want[1] = w->r[P_E3][1] + skip / 4u * RWBM_PITCH_E3;
    want[2] = CURVE;
    want[3] = w->r[P_O][1] + skip * PITCH;
    want[4] = PITCH | (ROWS - 2u * skip) << 16;
    want[5] = want[6] = 0;
    DSP_ROUTE(box[5], box[6]);                    /* 0 into 0xFFF4A768 / 6C: address bits 33:32 of the DSP's transfers */
    DSP_CACHES();
    R32(CB_SLOT) = box[7];
    r = IRQ_REG(IRQ_NUMBER(0x74u), 0x011AA128u, HANDLE);
    R8(STATE) = 1;
    i = DSP_BOX(box, 0x1Cu);
    dsb();
    if (i != 0x40u) { cg_no = 1u; cg.box_at = 7u; cg.box_got = i; }
    else for (i = 0; i < 7u; i++) {
        u32 got = BOX[i];
        if (got != want[i]) { cg_no = 1u; cg.box_at = i; cg.box_got = got; break; }
    }
    if (cg_no) { cg.box_bad++; return r; }
    DSP_GO(0x40u);
    return r;
}
#endif
/* One stock CLST call with version v in RAM, written into the ring.  The lock of a stopped job is given back HERE, behind the stock teardown (clst_guard.c says why).  Every version but RWB reads B: while it is owed, it is made first; when it can't be, no job */
__attribute__((minsize)) static u32 cg_job(u32 v, u32 gate, u32 ctx, const u32 *const *D, const void *curve, struct owed **w, u32 why) {
    struct job *j;
    u32 r, late = cg.late, e[6], i;
    const u32 *b = D[1];
#if C12_SHORT
    const u32 *ra = D[0], *ro = D[2];      /* the records of A and O as the job gets them */
    u32 sa[6], so[6];
    cg_cut = 0;
#else
#define ra D[0]
#define ro D[2]
#endif
    cg_short = 0;
    if (v != RWB && *w) {
        struct owed *x = *w;
        *w = 0;
        if (!make_b(x, D[1], why)) {
            cg.ring[cg.n++ % G5_RING] = (struct job){v | gate << 4 | J_NOT_STARTED << 8 | cg.calls << 16, KTICK, 0, 0xFFFFFFFFu, 0, 0};
            plain(D, 1u);
            return 1;
        }
    }
    if (v == RWB) {                               /* B's record with E3's address: the job is told where to load from, everything else is B's */
        for (i = 0; i < 6u; i++) e[i] = b[i];
        e[1] = cg.e3 = (*w)->r[P_E3][1];
        b = e;
#if C12_SHORT
        if (short_ok(ctx, ro, (*w)->r[P_B][1])) {                 /* copies of the records; D stays as it is for a redo */
            for (i = 0; i < 6u; i++) { sa[i] = ra[i]; so[i] = ro[i]; }
            sa[1] += RWBM_SKIP * PITCH;
            so[1] += RWBM_SKIP * PITCH;
            e[1] += RWBM_SKIP / 4u * RWBM_PITCH_E3;
            sa[5] = so[5] = e[5] = RWBM_FEW;
            ra = sa;
            ro = so;
            cg_cut = 1u;
            short_table(TAB_AT(*w));
        }
#endif
    }
#if C13_BOX
    cg_w = v == RWB ? *w : 0;
    cg_no = 0;
#endif
    j = &cg.ring[cg.n++ % G5_RING];
    cg_run = v;
    if (v == RWB) cg.by_rwb++;
    else cg.by[v]++;
    j->what = v | gate << 4 | J_RUNNING << 8 | cg.calls << 16;
    j->msgs = 0xFFFFFFFFu;
    j->start = KTICK;
    cg_o = 0;
    j->shape = j->o = 0;
    if (ra && ro) {                               /* (as in clst_guard5.c) */
        j->shape = (ra[4] & 0xFFFFu) | ra[5] << 16;
        j->o = cg_o = ro[1];
    }
    r = STOCK_CLST(ctx, ra, b, ro, curve);
    if (cg_owe) {
        cg_owe = 0;
        cg.stop_give = SEM_GIVE(0x7Bu);
    }
    cg.ticks = j->ticks = KTICK - j->start;
    if (v >= NEW && cg.late == late) j->msgs = cg.last_msgs;
#if C13_BOX
    if (cg_no) { j->msgs = 0xFFFFFFFFu; j->what |= J_NOT_STARTED << 8; }
    else
#endif
    j->what |= (cg.late != late ? J_LATE : cg_short ? J_SHORT : J_DONE) << 8;
    return r;
}

/* is the photo still as g8_blend saw it?  Then our driver may make B itself.  (gate: geo() of the job's own three records) */
static u32 same8(const struct owed *w, const u32 *const *D, u32 ctx, u32 gate) {
    u32 t[7], i;
    if (gate || D[0][1] != w->r[P_A][1] || D[2][1] != w->r[P_O][1] || D[1][1] != w->r[P_B][1]) return 0;
    for (i = 0; i < NP; i++) {                    /* all that the DSP will read, and B, whose place its stores may touch if it runs wild */
        GET(ctx + 0x3Cu, 0x53u, shape[i].index, t);
        if (t[1] != w->r[i][1]) return 0;
    }
    return tab_sum(TAB_AT(w)) == w->tab;          /* and the table as it was written */
}

__attribute__((used, noinline, minsize)) u32 cg_clst(u32 ctx, const u32 *A, const u32 *B, const u32 *O, const void *curve) {
    const u32 *D[3] = {A, B, O};
    struct owed *w = owed_of(ctx);
    u32 rec[3][6], i, k, r, v, gate = 8, late = cg.late, why = 5;
    for (i = 0; i < 3u; i++) {                    /* one look at the records: the gate, the ring and the stock call (which first waits for the DSP lock, without a limit) all use these copies.  It reads +4, +0xC, +0x10, +0x14 of them, writes none and keeps no pointer */
        if ((u32)D[i] - 0x1000u >= 0x7FFFF000u || (u32)D[i] & 3u) continue;      /* not a record: geo() says no, and the stock call gets what it was given */
        for (k = 0; k < 6u; k++) rec[i][k] = ((const volatile u32 *)D[i])[k];
        D[i] = rec[i];
    }
    cg.calls++;
    if (cg.state == 0) {
        gate = geo(D, (u32)curve, LOW_TOP);
        v = gate ? OLD : NEW;
        if (w) {
            why = 1;
            i = gate ? geo(D, (u32)curve, HIGH_TOP) : 0;
            if (same8(w, D, ctx, i)) v = RWB;
            if (v == RWB) gate = i;             /* (two questions, for the code that ran on the camera: generate.py) */
        }
        if (v != cg_in) put(v);
    } else
        v = STOCK;
    if (cg.state != 2) {
        cg.sum = sum7(P7);
        if (cg.sum != (v == STOCK ? CG_STOCK : v == OLD ? CG_OURS : v == NEW ? G5_NEW : G8_SUM)) {
            cg.bad_sum++;
            to_stock(1);
            v = STOCK;
            why = 2;
        }
    }
    if (cg.state == 2) {                          /* neither copy is right: this frame gets no job */
        cg.ring[cg.n++ % G5_RING] = (struct job){STOCK | gate << 4 | J_NOT_STARTED << 8 | cg.calls << 16, KTICK, 0, 0xFFFFFFFFu, 0, 0};
        if (w) w->ctx = 0;
        plain(D, 2u);
        return 1;
    }
    r = cg_job(v, gate, ctx, D, curve, &w, why);
#if C13_BOX
    if (cg.state == 0 && (cg.late != late || cg_short || cg_no)) {
        why = cg.late != late ? 3u : cg_no ? 6u : 4u;      /* (6: `why` 5 in the record, `made_why` 6) */
        cg_no = 0;
#else
    if (cg.state == 0 && (cg.late != late || cg_short)) {
        why = cg.late != late ? 3u : 4u;
#endif
        to_stock(why - 1u);
        if (cg.state == 1) r = cg_job(STOCK, gate, ctx, D, curve, &w, why);      /* the frame again, by the stock job; the limit holds for it too */
        else plain(D, 2u);
    }
    if (w) w->ctx = 0;
    return r;
}

#define LOOK_AT 0x00838C80u             /* h7x.c: LANES + 3 * LANE_B, 0xA980 bytes */
#define LOOK_LEN 0x1EA0u
__attribute__((used, noinline)) i32 cg_wait(u32 flags, u32 *out, u32 tmo) {
    u32 v, t, n;
#if C13_BOX
    i32 r;
    if (cg_no) return 0;                          /* cg_start did not start it: nothing will come, and its counters say nothing */
    r = FLG_WAIT(flags, out, tmo == 0xFFFFFFFFu ? CG_MS : tmo);
#else
    i32 r = FLG_WAIT(flags, out, tmo == 0xFFFFFFFFu ? CG_MS : tmo);
#endif
    if (r != E_TMOUT) {
        if (cg_run >= NEW) {                      /* the job is over, its core still has its clock: the stock teardown comes behind this */
#if C13_LOOK
            if (cg_run == RWB) {                  /* the lane of the halo's third worker: nobody's until the next photo, and this card is made for single ones */
                for (n = 0; n < LOOK_LEN; n += 4u) R32(LOOK_AT + n) = n < 0x40u ? 0 : R32(0xFA000000u + n);      /* (0x0 .. 0x3F: the host port's own registers, never read by anybody but for the first) */
                dc_ci(LOOK_AT, LOOK_LEN);
                cg.looks++;
            }
#endif
            cg.last_msgs = R32(IDM_MSGS);
            cg.last_store1 = R32(cg_run == NEW ? IDM_LAST1 : IDM_RWB1);
            cg.last_store = R32(cg_run == NEW ? IDM_LAST : IDM_RWB);
#if C12_SHORT
            if (cg.last_msgs != (cg_run == NEW ? G5_MSGS : cg_cut ? RWBM_MESSAGES_FEW : G8_MSGS) || cg.last_store1 != cg_o + (cg_cut ? RWBM_LAST1_FROM_O_FEW : LAST_BUT_ONE) || cg.last_store != cg_o + (cg_cut ? RWBM_LAST_FROM_O_FEW : LAST_ROW)) {
#else
            if (cg.last_msgs != (cg_run == NEW ? G5_MSGS : G8_MSGS) || cg.last_store1 != cg_o + LAST_BUT_ONE || cg.last_store != cg_o + LAST_ROW) {
#endif
                cg_short = 1;
                cg.rows_missing++;
            }
        }
        return r;
    }
    R8(TASK_BYTE) = 0;
    R32(CB_SLOT) = 0;
    cg.stop_ctrl = R32(CTRL);
    cg.stop_state = R8(STATE);
    v = R32(AA10);
    cg.stop_at = KTICK;
    R32(AA10) = v | 8u;
    for (t = KTICK, n = 0; (R32(CTRL) & 1u) && KTICK - t < 6u && ++n < 10000000u;) {}      /* at least 50 ms; the count is the last resort should the tick stand still */
    cg.go_clr = !(R32(CTRL) & 1u);
    for (t = KTICK, n = 0; KTICK - t < 2u && ++n < 10000000u;) {}                          /* one full tick at least: transfers under way end, before clock and reset are touched */
    R32(AA10) = v & ~8u;
    H_AB03C(1);
    H_AB03C(0);
    cg.stop_unreg = IRQ_UNREG(R32(HANDLE));
    H_AB16C();
    cg.stop_pause = KTICK - cg.stop_at;
    FLG_CLR(~0x10u);                    /* a completion that came in between must not end the next job's wait */
    R8(STATE) = 0;
    cg_owe = 1;                         /* the lock stays ours until the stock teardown has seen state 0 (cg_job) */
    cg.late++;
    return r;
}
