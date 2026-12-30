/* mm.c: one clst-mm job from the ARM: min and max of A's luma per 8 x 8 block, made by the DSP.   #include it; freestanding ARMv7-A, no libc.
 * RAM only; every loop has a bound.  Not run on the camera; BLOCKED until an independent review and the owner's yes.
 *
 *   mm_start(rec, first, rows)   rec = the camera's record of A (words: +4 address, +0xC pitch, +0x10 width in bytes, +0x14 rows).  0 = started; else the reason (mm.why), nothing was started, nothing to clean up
 *   mm_finish()                  after every mm_start that returned 0, on the same thread, exactly once.  0 = every row of the window is in M (0x23CBA000) and in no cache any more: read it.  Else: do not use M
 *
 * Pattern: clst_guard5.c.  Same in both: checksum of the program in RAM before every job, bounded wait, the stop sequence with a pause between stop bit and core reset, "was every row done" read from the DSP's
 * memory behind the wait and before the teardown, the lock given back by us only when the stock teardown can't.  Different, and why:
 *   - program slot 12, not 7: nothing in the firmware starts it (FUN_011AAC64 has no caller), so there is no stock version to put back in a hurry.  After any error: no job for the rest of the boot (mm.dead)
 *   - our own completion callback instead of event flag 0x10: the picture engine, which runs at the same time, uses that flag for the same thread
 *   - our program is Fujifilm's program 7 with our words in it.  Its stock words come from the firmware's own backup copy, so no word of Fujifilm's is in our code
 *
 * Needs mm_words.h: MM_KINDS, mm_sum[], mm_n[], mm_at[], mm_new[], MM_BASE_SUM, MM_SLOT_SUM.
 * Addresses written: slot 12 0x016D5CC0..0x016DBD7F; DSP control 0xFFF4AA10 (bit 3, only to stop a job that is late), the DSP driver's state byte 0x01788E38 and callback word 0x01788E4C (only then); everything else
 * goes through Fujifilm's own functions: 0x011AA178 start, 0x011AA938 submit, 0x011AA9A0 stop, 0x011AA9B0 end, (late job:) 0x011AB03C, 0x011AB16C, 0x011B0FB0, 0x0127E3A0. */
#ifndef MM_C
#define MM_C
#ifndef MM_BASE_SUM
#include "mm_words.h"
#endif
#define MM_R32(a) (*(volatile unsigned int *)(a))
#define MM_R8(a) (*(volatile unsigned char *)(a))
#define MM_P12 0x016D5CC0u              /* program 12, live (the page is write-through, not cached inside: clst_guard5.c) */
#define MM_P7_OBJ2 0x026BB200u          /* program 7, the firmware's backup */
#define MM_WORDS (0x60C0u / 4u)
#define MM_TICK MM_R32(0x0005BB64u)     /* 10 ms */
#define MM_CTRL 0xFA000000u             /* DSP host port: bit 0 = running */
#define MM_IDM 0xFA000000u              /* DSP data memory, readable until the clock goes */
#define MM_MSGS (MM_IDM + 0x448u)       /* number of the last message of the DMA queue */
#define MM_RING (MM_IDM + 0x330u)       /* 16 cells of 16 bytes; word 0 = picture address */
#define MM_AA10 0xFFF4AA10u
#define MM_STATE 0x01788E38u            /* 0 = nobody has the DSP */
#define MM_HANDLE 0x01788E3Cu
#define MM_CB 0x01788E4Cu
#define MM_LOAD ((int (*)(unsigned int, unsigned int, unsigned int))0x011AA178u)      /* takes the lock 0x7B */
#define MM_SUBMIT ((unsigned int (*)(const void *, unsigned int))0x011AA938u)
#define MM_STOP ((void (*)(void))0x011AA9A0u)
#define MM_END ((void (*)(void))0x011AA9B0u)       /* clocks off, lock back */
#define MM_SEM_GIVE ((int (*)(unsigned int))0x0127E3A0u)
#define MM_IRQ_UNREG ((int (*)(unsigned int))0x011B0FB0u)
#define MM_CORE ((void (*)(unsigned int))0x011AB03Cu)
#define MM_RESET ((void (*)(void))0x011AB16Cu)
#define MM_SLEEP ((void (*)(unsigned int))0x0127DC28u)
#define mm_dsb() __asm__ volatile("dsb" ::: "memory")

#define MM_A 0x2023A000u                /* both are constants in the DSP code too */
#define MM_M 0x23CBA000u
#define MM_ROWS 576u
#define MM_ROW 0x680u                   /* bytes of a row of M: 52 x (16 minima, 16 maxima) */
#define MM_CURVE 0x02885590u            /* stock's Clarity curve: the prologue, which is Fujifilm's, loads 256 bytes from here */
#ifndef MM_LIMIT
#define MM_LIMIT 10u                    /* ticks from the start to the stop: 100 ms (the job: about 16) */
#endif

enum { MM_OK, MM_DEAD, MM_BUSY, MM_NOT_A, MM_WINDOW, MM_PROGRAM, MM_NOT_LOADED, MM_NOT_SENT, MM_LATE, MM_SHORT, MM_NO_JOB };

struct {
    unsigned int magic;                 /* 'MMAX' */
    unsigned int dead;                  /* reason of the first error: no job any more until the next restart */
    unsigned int why;                   /* of the last call: MM_* */
    unsigned int starts, done;          /* jobs started, jobs complete */
    unsigned int kind;                  /* number of the program in slot 12, ~0 = none of ours */
    unsigned int sum;                   /* its checksum */
    unsigned int first, rows;           /* the last window, as the DSP cuts it */
    unsigned int t0, ticks;             /* tick at the start; ticks until mm_finish saw the end */
    unsigned int msgs, cell;            /* read behind the job: message counter, picture address of the last store */
    unsigned int stop_ctrl, stop_state, stop_clr;      /* a late job: host port and state byte before the stop; the go bit cleared within the bound */
    int stop_unreg, stop_give;
} mm = {.magic = 0x58414D4Du, .kind = 0xFFFFFFFFu};

#ifdef MM_FLAG_AT                       /* clst-all7h (h7.c, LINE): the flag has a line of 64 bytes to itself there.  Behind every write and in front of every read it goes to memory and out of every cache: the interrupt's core or the waiting one may be without its cache just now */
#define mm_flag (*(volatile unsigned int *)MM_FLAG_AT)
__attribute__((noinline)) static unsigned int mm_flag_now(void) { __asm__ volatile("mcr p15, 0, %0, c7, c14, 1\n dsb" ::"r"(&mm_flag) : "memory"); return mm_flag; }      /* DCCIMVAC */
#define mm_flag_out() ((void)mm_flag_now())
#else                                   /* the lab cards card-mm-1 .. 3, as they ran on 12-23: not a byte of them may change */
static volatile unsigned int mm_flag;
#define mm_flag_now() mm_flag
#define mm_flag_out() ((void)0)
#endif
static unsigned int mm_running;
static unsigned int mm_job[8] __attribute__((aligned(64)));

static void mm_cb(void) { mm_flag = 1u; mm_flag_out(); mm_dsb(); }      /* interrupt context: the DSP has ended the job */

static unsigned int mm_sum_of(unsigned int at) {
    const volatile unsigned int *p = (const volatile unsigned int *)at;
    unsigned int i, h = 0x811C9DC5u;
    for (i = 0; i < MM_WORDS; i++) h = (h ^ p[i]) * 0x01000193u;      /* one changed word always changes the result */
    return h;
}

/* slot 12 := program 7's stock words with our words in them.  Only while no job runs.  0 = the checksum is right */
static unsigned int mm_load(unsigned int kind) {
    volatile unsigned int *d = (volatile unsigned int *)MM_P12;
    const volatile unsigned int *s = (const volatile unsigned int *)MM_P7_OBJ2;
    unsigned int i, a;
    if (mm.kind == 0xFFFFFFFFu && mm_sum_of(MM_P12) != MM_SLOT_SUM) return 1u;      /* somebody else has put something into the slot */
    if (mm_sum_of(MM_P7_OBJ2) != MM_BASE_SUM) return 1u;
    mm.kind = kind;
    for (i = 0; i < MM_WORDS; i++) d[i] = s[i];
    for (i = 0; i < mm_n[0]; i++) d[mm_at[i]] = mm_new[i];                               /* the first program, whole */
    for (a = mm_n[0], i = 1; i < MM_KINDS && i <= kind; a += mm_n[i], i++)               /* the others: the words in which they differ from it */
        if (i == kind) { unsigned int k; for (k = 0; k < mm_n[i]; k++) d[mm_at[a + k]] = mm_new[a + k]; }
    mm_dsb();
    for (a = MM_P12 & ~31u; a < MM_P12 + 4u * MM_WORDS; a += 32u) __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" ::"r"(a) : "memory");      /* DCCMVAC */
    mm_dsb();
    return 0;
}

static unsigned int mm_no(unsigned int why, unsigned int for_good) {
    mm.why = why;
    if (for_good && !mm.dead) mm.dead = why;
    return why;
}

__attribute__((noinline)) static unsigned int mm_start_kind(unsigned int kind, const unsigned int *rec, unsigned int first, unsigned int rows, unsigned int a, unsigned int m) {
    if (mm.dead) return mm_no(MM_DEAD, 0);
    if (mm_running || MM_R8(MM_STATE)) return mm_no(MM_BUSY, 0);
    if ((unsigned int)rec - 0x1000u >= 0x7FFFF000u || (unsigned int)rec & 3u || rec[1] != MM_A || rec[3] != 0x3400u || rec[4] != 0x3400u || rec[5] != 4608u) return mm_no(MM_NOT_A, 0);
    if (first >= MM_ROWS || rows > MM_ROWS - first) return mm_no(MM_WINDOW, 0);      /* (the DSP would cut it: asked for by mistake) */
    if (kind != mm.kind && mm_load(kind)) return mm_no(MM_PROGRAM, 1);
    mm.sum = mm_sum_of(MM_P12);
    if (mm.sum != mm_sum[kind]) return mm_no(MM_PROGRAM, 1);
    mm.first = first;
    mm.rows = rows;
    mm_flag = 0;
    mm_flag_out();
    if (MM_LOAD(12u, 0xCu, 3u)) {                  /* as FUN_011AAC64; a program that can't be loaded: the state byte is not 3, so the end function would not give the lock back */
        MM_R8(MM_STATE) = 0;
        MM_SEM_GIVE(0x7Bu);
        return mm_no(MM_NOT_LOADED, 1);
    }
    mm_job[0] = a;
    mm_job[1] = first;
    mm_job[2] = MM_CURVE;
    mm_job[3] = m;
    mm_job[4] = 0x3400u | rows << 16;
    mm_job[5] = mm_job[6] = 0;
    mm_job[7] = (unsigned int)mm_cb;
    mm_dsb();
    mm.t0 = MM_TICK;
    if (MM_SUBMIT(mm_job, 1u)) {
        MM_STOP();
        MM_END();
        return mm_no(MM_NOT_SENT, 1);
    }
    mm_running = 1u + kind;
    mm.starts++;
    return mm_no(MM_OK, 0);
}

/* the job did not end in time: clst_guard5.c, cg_wait, step by step, without the event flag (it is not ours) */
static void mm_stop(void) {
    unsigned int t, n, v;
    MM_R32(MM_CB) = 0;
    mm.stop_ctrl = MM_R32(MM_CTRL);
    mm.stop_state = MM_R8(MM_STATE);
    v = MM_R32(MM_AA10);
    MM_R32(MM_AA10) = v | 8u;
    for (t = MM_TICK, n = 0; (MM_R32(MM_CTRL) & 1u) && MM_TICK - t < 6u && ++n < 10000000u;) {}      /* at least 50 ms; the count is the last resort should the tick stand still */
    mm.stop_clr = !(MM_R32(MM_CTRL) & 1u);
    for (t = MM_TICK, n = 0; MM_TICK - t < 2u && ++n < 10000000u;) {}      /* one full tick at least: transfers under way end before clock and reset are touched */
    MM_R32(MM_AA10) = v & ~8u;
    MM_CORE(1);
    MM_CORE(0);
    mm.stop_unreg = MM_IRQ_UNREG(MM_R32(MM_HANDLE));
    MM_RESET();
    MM_R8(MM_STATE) = 0;
    mm.stop_give = MM_SEM_GIVE(0x7Bu);
}

/* first word of the DMA ring cell with the last store of a complete job: 2 cells of the curve, then 8 loads + 1 message a tile, 1 store a row */
static unsigned int mm_last(unsigned int rows) { return MM_RING + 16u * ((37u * rows + 1u) & 15u); }

#define MM_ANY 0xFFFFFFFFu
/* msgs, cell: what the two words behind the job must be (MM_ANY: not asked).  They are read while the state byte is still 2: the clock goes in the teardown */
__attribute__((noinline)) static unsigned int mm_finish_as(unsigned int msgs, unsigned int cell) {
    unsigned int n, r = MM_OK, a;
    if (!mm_running) return mm_no(MM_NO_JOB, 0);
    for (n = 0; !mm_flag_now() && MM_TICK - mm.t0 < MM_LIMIT + 1u && ++n < 4000u;) MM_SLEEP(1);
    mm.ticks = MM_TICK - mm.t0;
    mm_running = 0;
    if (!mm_flag_now()) {
        mm_stop();
        return mm_no(MM_LATE, 1);
    }
    mm.msgs = MM_R32(MM_MSGS);
    mm.cell = mm.rows ? MM_R32(mm_last(mm.rows)) : 0;
    if (mm.msgs != msgs || (cell != MM_ANY && mm.cell != cell)) r = MM_SHORT;
    MM_STOP();
    MM_END();
    for (a = MM_M + mm.first * MM_ROW & ~63u; a < MM_M + (mm.first + mm.rows) * MM_ROW; a += 64u) __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" ::"r"(a) : "memory");      /* DCCIMVAC: lines read ahead while the job ran */
    mm_dsb();
    if (r == MM_OK) mm.done++;
    return mm_no(r, r != MM_OK);
}
/* a complete job: message 1 (the curve), 4 a row, 1 at the end; the last store is the window's last row */
#define MM_MSGS_OF(n) ((n) ? 4u * (n) + 2u : 1u)
#define MM_CELL_OF(f, n) ((n) ? MM_M + ((f) + (n) - 1u) * MM_ROW : 0u)

#ifndef MM_LAB
unsigned int mm_start(const unsigned int *rec, unsigned int first, unsigned int rows) { return mm_start_kind(0, rec, first, rows, MM_A, MM_M); }
unsigned int mm_finish(void) { return mm_finish_as(MM_MSGS_OF(mm.rows), MM_CELL_OF(mm.first, mm.rows)); }
#endif
#endif
