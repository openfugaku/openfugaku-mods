/* A foreign job in DSP slot 12 (include/fm_fast_clarity_slot.h). The steps, the limits and the camera functions are those of
 * Clarity's map job (xp4/gen/mm.c, in halo.generated.S): sum of the program before every job, a bounded wait, the same stop of
 * a late job, no event flag; the end wakes the waiting task through a semaphore of our own. RAM only; every loop has a bound.
 *
 * What is new is the way into the slot. The map job asks "is the DSP free, is my program there" without the lock, and one no
 * to the second question ends it until the camera is switched off. Its first use also writes the slot without the lock. So:
 *   inside     Clarity's pass, which holds that look, is running: a start gives the DSP back and tries again;
 *   starting   from in front of that question until the driver's state says "taken": Clarity's pass waits.
 * Each side raises its own word before it reads the other's.
 * The pass waits for a bounded time only. One that gives up is started without Clarity's look (stock's own start): that photo's
 * map job is left out, as when a pass was never started, and Clarity goes on with the next photo. (To mark the DSP as taken in
 * the driver's state byte is not enough: another job before our load, and the load itself, set it back to "free".) */
#include "x70mod.h"
#include "../../../include/fm_fast_clarity.h"
#include "../../../include/fm_fast_clarity_slot.h"

typedef unsigned int u32;
#define R32(a) (*(volatile u32 *)(a))
#define R8(a) (*(volatile unsigned char *)(a))
#define SLOT 0x016D5CC0u                /* program 12, live */
#define SLOT_WORDS (0x7C80u / 4u)
#define PROGRAM7 0x026BB200u            /* program 7, the firmware's backup */
#define PROGRAM7_WORDS (0x60C0u / 4u)
#define PROGRAM7_SUM 0x4CAA0628u
#define FILLER 0x3CC03CC0u
#define TICK R32(0x0005BB64u)           /* 10 ms */
#define CONTROL 0xFFF4AA10u
#define STATE 0x01788E38u               /* 0 = nobody has the DSP */
#define HANDLE 0x01788E3Cu
#define CALLBACK 0x01788E4Cu
#define LOCK 0x7Bu
#define LOAD ((int (*)(u32, u32, u32))0x011AA178u)              /* takes the lock */
#define SUBMIT ((u32 (*)(const void *, u32))0x011AA938u)
#define STOP ((void (*)(void))0x011AA9A0u)
#define END ((void (*)(void))0x011AA9B0u)                       /* clocks off, lock back */
#define CORE ((void (*)(u32))0x011AB03Cu)
#define RESET ((void (*)(void))0x011AB16Cu)
#define UNREGISTER ((int (*)(u32))0x011B0FB0u)
#define TAKE ((int (*)(u32, u32))0x0127E350u)                   /* (number, limit in ms); 0 = we have it */
#define GIVE ((int (*)(u32))0x0127E3A0u)
#define SLEEP ((void (*)(u32))0x0127DC28u)                      /* ticks */
/* The kernel's semaphores, as in lib/frame-crew. The put may come from an interrupt. */
#define SEM_CREATE ((u32 (*)(void *, const char *, u32))0x00043C6Cu)
#define SEM_GET ((u32 (*)(void *, u32))0x00043E18u)             /* ticks; 0 = got it */
#define SEM_PUT ((u32 (*)(void *, u32))0x00043ACCu)             /* no more than the second number of them */
#define TIMER ((int (*)(u32, u32 *))0x0005A21Cu)                /* (7, &v): behind the tick, 54 MHz, down from 540000 */
#define dsb() __asm__ volatile("dsb" ::: "memory")
#define PASS_START ((int (*)(const u32 *, u32))0x01254AA8u)     /* stock's start of a pass, which halo.generated.S's own calls first */
#define PASS_TICKS 10u                  /* Clarity's pass waits this long for a start of ours, then goes without its map job */

/* The DSP's host port and data memory, readable while its clock runs: +0 control (bit 0 = running), +0x330 the DMA queue's 16
 * cells of 16 bytes, +0x448 its last message, and what a job calls its note. A word of its own so that an emulator without a DSP can lay it elsewhere. */
extern const volatile u32 FM_FastClaritySlot_port;
const volatile u32 FM_FastClaritySlot_port __attribute__((used)) = 0xFA000000u;

struct FM_FastClaritySlotState FM_FastClaritySlot_state __attribute__((used));
#define state FM_FastClaritySlot_state
static X70_SHARED volatile u32 inside, starting;
static u32 program[SLOT_WORDS] X70_DATA_REGION_BULK(fast_clarity_slot_program) __attribute__((aligned(64)));
static u32 kept[SLOT_WORDS] X70_DATA_REGION_BULK(fast_clarity_slot_kept) __attribute__((aligned(64)));
static const struct FM_FastClaritySlotProgram *made;
static u32 running, since, older;       /* older: the queue's number right behind the start, maybe still that of the job before */

/* The end of the job is told from an interrupt. The word has its line for itself and goes to memory each time, as the map
 * job's does. */
static struct { volatile u32 word, spare[15]; } ended __attribute__((aligned(64)));
static struct { u32 object[8], made; } wake __attribute__((aligned(64)));      /* put behind the word, never asked for the truth */
static u32 ended_now(void)
{
    __asm__ volatile("mcr p15, 0, %0, c7, c14, 1\n\tdsb" :: "r"(&ended.word) : "memory");       /* clean and invalidate the line */
    return ended.word;
}
__attribute__((target("arm"))) static void job_ended(void)
{
    ended.word = 1;
    __asm__ volatile("mcr p15, 0, %0, c7, c14, 1\n\tdsb" :: "r"(&ended.word) : "memory");
    if (wake.made)
        (void)SEM_PUT(wake.object, 1u);
}

/* Before a job: no wake left over from the last one. */
static void no_wake(void)
{
    u32 n;
    if (!wake.made && SEM_CREATE(wake.object, "fc_slot", 0) == 0)
        wake.made = 1;
    for (n = 0; wake.made && n < 4u && SEM_GET(wake.object, 0) == 0; ++n) {}
}

/* Until the end of the job is told, a tick at most. */
static void wait_a_tick(void)
{
    u32 t = TICK;
    if (wake.made && (SEM_GET(wake.object, 1u) == 0 || TICK != t))
        return;
    SLEEP(1);
}

static u32 sum_of(const volatile u32 *p, u32 words)
{
    u32 h = 0x811C9DC5u;
    for (; words; --words)
        h = (h ^ *p++) * 0x01000193u;
    return h;
}

/* The slot := these words, out to memory. Only while no job runs in it. */
static void fill_slot(const u32 *from)
{
    volatile u32 *to = (volatile u32 *)SLOT;
    u32 i, a;
    for (i = 0; i < SLOT_WORDS; ++i)
        to[i] = from[i];
    dsb();
    for (a = SLOT & ~31u; a < SLOT + 4u * SLOT_WORDS; a += 32u)
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(a) : "memory");       /* clean the line */
    dsb();
}

/* The whole program beside the slot, once. */
static int make(const struct FM_FastClaritySlotProgram *p)
{
    const volatile u32 *base = (const volatile u32 *)PROGRAM7;
    const u32 *w = p->words;
    u32 i, k, n;
    if (made == p)
        return 1;
    made = 0;
    if (sum_of(base, PROGRAM7_WORDS) != PROGRAM7_SUM)
        return 0;
    for (i = 0; i < SLOT_WORDS; ++i)
        program[i] = i < PROGRAM7_WORDS ? base[i] : FILLER;
    for (k = 0; k < p->run_count; ++k) {
        i = p->runs[k][0];
        n = p->runs[k][1];
        if (i + n > SLOT_WORDS)
            return 0;
        for (; n; --n)
            program[i++] = *w++;
    }
    if (sum_of(program, SLOT_WORDS) != p->sum)
        return 0;
    made = p;
    return 1;
}

static enum FM_FastClaritySlotResult over(enum FM_FastClaritySlotResult why)
{
    if (!state.off)
        state.off = why;
    return why;
}

/* The DSP lock, with Clarity's pass kept out. */
static int enter(u32 wait)
{
    u32 t0 = TICK, n;
    for (n = 0; n < 1000u; ++n) {
        if (TAKE(LOCK, wait))
            return 0;
        starting = 1;
        dsb();
        if (!inside && !R8(STATE))
            return 1;
        starting = 0;
        dsb();
        GIVE(LOCK);
        if (TICK - t0 > wait / 10u)
            return 0;
        SLEEP(1);
    }
    return 0;
}

static void open_pass(void)
{
    dsb();
    starting = 0;
    dsb();
}

enum FM_FastClaritySlotResult FM_FastClaritySlot_start(const struct FM_FastClaritySlotProgram *p, const u32 mailbox[5], u32 wait)
{
    static u32 job[8] __attribute__((aligned(64)));
    u32 i;
    if (state.off)
        return (enum FM_FastClaritySlotResult)state.off;
    if (running || FM_FastClarity_state() != FM_FAST_CLARITY_OURS)
        return FM_FAST_CLARITY_SLOT_BUSY;
    if (!make(p))
        return over(FM_FAST_CLARITY_SLOT_BROKEN);
    if (!enter(wait)) {
        ++state.busy;
        return FM_FAST_CLARITY_SLOT_BUSY;
    }
    for (i = 0; i < SLOT_WORDS; ++i)
        kept[i] = R32(SLOT + 4u * i);
    fill_slot(program);
    ended.word = 0;
    (void)ended_now();
    no_wake();
    GIVE(LOCK);                         /* the load takes it itself. Whoever comes between runs another slot */
    if (LOAD(12u, 0xCu, 3u)) {          /* the driver's state is not "loaded", so its end would not give the lock back */
        fill_slot(kept);
        R8(STATE) = 0;
        open_pass();
        GIVE(LOCK);
        return over(FM_FAST_CLARITY_SLOT_BROKEN);
    }
    open_pass();                        /* the state says "taken" now */
    if (sum_of((const volatile u32 *)SLOT, SLOT_WORDS) == p->sum) {
        for (i = 0; i < 5u; ++i)
            job[i] = mailbox[i];
        job[5] = job[6] = 0;
        job[7] = (u32)job_ended;
        dsb();
        state.counted = ~0u;
        since = TICK;
        if (!SUBMIT(job, 1u)) {
            older = R32(FM_FastClaritySlot_port + 0x448u);
            running = 1;
            ++state.starts;
            return FM_FAST_CLARITY_SLOT_OK;
        }
    }
    STOP();
    fill_slot(kept);
    END();
    return over(FM_FAST_CLARITY_SLOT_BROKEN);
}

/* The last message is this job's: a job sets the number to 0 when it makes its queue, and only its messages change it. One that
 * still has the older job's number may never have come that far. */
static u32 counted(void)
{
    return state.messages && state.messages == older ? ~0u : state.messages;
}

/* The job did not end in time: the map job's stop, step by step, and the slot back before the lock. */
static void stop_late(void)
{
    u32 t, n, v, early;
    R32(CALLBACK) = 0;
    state.stop_control = R32(FM_FastClaritySlot_port);
    state.stop_state = R8(STATE);
    v = R32(CONTROL);
    R32(CONTROL) = v | 8u;
    for (t = TICK, n = 0; (R32(FM_FastClaritySlot_port) & 1u) && TICK - t < 6u && ++n < 10000000u;) {}
    state.stop_cleared = !(R32(FM_FastClaritySlot_port) & 1u);
    for (t = TICK, n = 0; TICK - t < 2u && ++n < 10000000u;) {}      /* transfers under way end before clock and reset are touched */
    early = R32(FM_FastClaritySlot_port + 0x448u);
    for (n = 0; TICK - t < 3u && ++n < 10000000u;) {}
    state.messages = R32(FM_FastClaritySlot_port + 0x448u);
    /* A cleared go bit does not prove that the DSP stands: one that runs on moves the number within a tick. A port that no longer
     * answers reads 0; behind this stop the word is 0x10000. */
    if (state.stop_cleared && early == state.messages && (R32(FM_FastClaritySlot_port) & 0x10001u) == 0x10000u)
        state.counted = counted();
    R32(CONTROL) = v & ~8u;
    CORE(1);
    CORE(0);
    (void)UNREGISTER(R32(HANDLE));
    RESET();
    fill_slot(kept);
    R8(STATE) = 0;
    (void)GIVE(LOCK);
}

enum FM_FastClaritySlotResult FM_FastClaritySlot_finish(const struct FM_FastClaritySlotExpect *e)
{
    u32 n, limit = e->milliseconds / 10u + 1u;
    if (!running)
        return FM_FAST_CLARITY_SLOT_BROKEN;
    for (n = 0; !ended_now() && TICK - since <= limit && ++n < 4000u;)
        wait_a_tick();
    state.ticks = TICK - since;
    running = 0;
    if (!ended_now()) {
        stop_late();
        return over(FM_FAST_CLARITY_SLOT_LATE);
    }
    state.messages = R32(FM_FastClaritySlot_port + 0x448u);     /* before the clock goes */
    state.address = R32(FM_FastClaritySlot_port + 0x330u + 16u * (e->cell & 15u));
    if (state.messages != e->messages || state.address != e->address) {
        state.note = R32(FM_FastClaritySlot_port + (e->note & 0x3FFFCu));
        state.counted = counted();          /* (a SHORT job whose number is right: the caller sees that, too) */
    }
    STOP();
    fill_slot(kept);
    END();
    if (state.messages != e->messages || state.address != e->address)
        return over(FM_FAST_CLARITY_SLOT_SHORT);
    ++state.done;
    return FM_FAST_CLARITY_SLOT_OK;
}

int FM_FastClarityHaloStart(const u32 *pass, u32 flush);

/* In the place of the start of every pass of the resize engine: Clarity's own (halo.generated.S), which behind one of its passes looks
 * at slot 12 and starts the map job. */
int FM_FastClaritySlotHaloStart(const u32 *pass, u32 flush)
{
    u32 n;
    int r;
    for (n = 0;; ++n) {
        (void)__atomic_add_fetch(&inside, 1, __ATOMIC_SEQ_CST);
        dsb();
        if (!starting)
            break;
        (void)__atomic_sub_fetch(&inside, 1, __ATOMIC_SEQ_CST);
        if (n >= PASS_TICKS) {
            ++state.left_out;
            return PASS_START(pass, flush);
        }
        if (!n)
            ++state.waited;
        SLEEP(1);
    }
    r = FM_FastClarityHaloStart(pass, flush);
    dsb();
    (void)__atomic_sub_fetch(&inside, 1, __ATOMIC_SEQ_CST);
    return r;
}

u32 FM_FastClaritySlot_microseconds(void)
{
    u32 k, v = 0, n = 0;
    do {
        k = TICK;
        (void)TIMER(7, &v);
    } while (k != TICK && ++n < 4u);
    return k * 10000u + (540000u - (v > 540000u ? 540000u : v)) / 54u;
}
