/* The light pass at size L with the DSP's way (../xp4/dsp_pass.c, ../xp4/dsp/hd_draw.c) beside the plain pass. The DSP is played
 * here: it reads the block of records at the address it was given and stores the plain pass's bytes in the windows they name. So
 * the check is of all around the job: what is asked for and given back, what a busy, late or wrong job leaves, and lanes that are
 * lost. The arguments choose a part of the cases, so that several can run side by side (test_dsp_pass.py). */
#include "fake_threads.h"
#include "fm_halation_lanes.h"

#define FM_HALATION_DSP_BUS(address) fake_bus(address)
static unsigned int fake_bus(const void *address);
#include "../../still-passes/xpp/light-lanes/light_lanes.c"
#include "../xp4/dsp_pass.c"
#include "../xp4/dsp/hd_const.generated.h"
#include "x70_halation_setting.h"
#include <stdio.h>
#include <stdlib.h>

/* ---- what the pass is linked with in the camera ---- */
static _Alignas(64) unsigned char arena[XPP_EFFECT_ARENA_BYTES];
unsigned char *volatile xpp_effect_arena = arena;
static struct x70_halo_tables tables;
static unsigned int pinned, unpinned, milliseconds, transfers;
struct x70_halo_tables *FM_XppLightPin(const FM_StillLightLook *look) { (void)look; ++pinned; return &tables; }
void FM_XppLightUnpin(void) { ++unpinned; }
unsigned int FM_TimerClock_milliseconds(void) { return milliseconds += 3; }
int (FM_Caches_transfer)(const void *storage, unsigned int bytes, enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    assert(storage && bytes && !(((uintptr_t)storage | bytes) & 63u) && kind == FM_CACHES_CLEAN_INVALIDATE && flags == FM_CACHES_NONE);
    __atomic_fetch_add(&transfers, 1, __ATOMIC_RELAXED);
    return 1;
}
int FM_Caches_transferEnclosing(const void *storage, unsigned int bytes, enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    assert(storage && bytes && kind == FM_CACHES_CLEAN_INVALIDATE && flags == FM_CACHES_NONE);
    __atomic_fetch_add(&transfers, 1, __ATOMIC_RELAXED);
    return 1;
}

static struct { void *lent; unsigned int bytes, refuse, reserves, releases; } memory;
static struct { void *lent[3]; unsigned int refuse, low, reserves, releases; } rooms;       /* the DSP's */
static struct FM_MemoryBlock reserve_room(unsigned int bytes, unsigned int alignment)
{
    struct FM_MemoryBlock block = {0, bytes, FM_MEMORY_CACHED};
    unsigned int k = rooms.reserves - rooms.releases;
    assert(memory.lent && k < 3);
    if (rooms.refuse && k + rooms.refuse >= 3)
        return (struct FM_MemoryBlock){0, 0, FM_MEMORY_CACHED};
    assert(!posix_memalign(&block.address, alignment, bytes));
    memset(block.address, 0xA5, bytes);
    rooms.lent[k] = block.address;
    ++rooms.reserves;
    return block;
}
struct FM_MemoryBlock FM_Memory_reserveLease(unsigned int bytes, unsigned int alignment, enum FM_MemoryShare share)
{
    struct FM_MemoryBlock none = {0, 0, FM_MEMORY_CACHED}, block = {0, bytes, FM_MEMORY_CACHED};
    if (memory.lent)                    /* the lanes' block comes first */
        return reserve_room(bytes, alignment);
    assert(!memory.lent && share == FM_MEMORY_OTHER_CORE && bytes > 65536u && bytes <= 0x600000u);
    ++memory.reserves;
    if (memory.refuse)
        return none;
    assert(!posix_memalign(&block.address, alignment, bytes));
    memset(block.address, 0xA5, bytes);                 /* nothing may depend on what a block held before */
    memory.lent = block.address;
    memory.bytes = bytes;
    return block;
}
void FM_Memory_release(struct FM_MemoryBlock block)
{
    unsigned int k;
    for (k = 0; k < 3; ++k)
        if (block.address == rooms.lent[k]) {
            free(block.address);
            rooms.lent[k] = 0;
            ++rooms.releases;
            return;
        }
    assert(block.address == memory.lent && block.bytes == memory.bytes && !fake.alive);    /* no thread outlives its stack */
    free(block.address);
    memory.lent = 0;
    ++memory.releases;
}

/* ---- the chain, as far as one pass sees it ---- */
enum { W = 6240, H = 4160, STRIDE = W * 2 + 832, BYTES = STRIDE * H };
static _Alignas(64) unsigned char start[BYTES], expected[BYTES], picture[BYTES];

static unsigned int run_pass(const FM_StillPass *p, unsigned char *pixels, unsigned int *calls)
{
    static uint64_t state[8];
    static FM_StillLightLook look;
    FM_StillShot shot = {.settings = &look, .drive = FM_STILL_SINGLE};
    FM_StillDescription description = {.width = W, .height = H};
    FM_StillReadView view = {pixels, STRIDE, {0, 0, W, H}, {0, 1, 2, 3}};
    FM_StillWriteView write = {.pixels = pixels, .stride = STRIDE, .rect = {0, 0, W, H}};
    FM_StillScratch scratch = {0, 0};
    FM_StillSettle settle;
    unsigned int done = 0;
    assert(p->state_bytes <= sizeof state && p->active(0, &shot));
    memset(state, 0, sizeof state);
    *calls = 0;
    assert(p->prepare(0, &shot, &description, state, 0));
    for (unsigned int row = 0; p->observe && row < H; ++*calls) {   /* lib/still-passes' order: a growing view, then settle */
        row = row + 16 < H ? row + 16 : H;
        FM_StillReadView rows = view;
        rows.rect.height = row;
        p->observe(0, state, &rows, H, scratch);
    }
    do {
        settle = p->settle(0, state, &view, scratch);
        assert(++*calls < 2000);
    } while (settle == FM_STILL_AGAIN);
    if (settle == FM_STILL_APPLY) {
        unsigned int frontier = 0, more = 1, steps = 0;
        for (;;) {
            FM_StillProgress progress;
            if (more)
                frontier = frontier + 16 < H ? frontier + 16 : H;
            write.rect.y = done;
            write.rect.height = frontier - done;
            write.pixels = done < frontier ? pixels + done * STRIDE : 0;
            progress = p->stages[0].run.sequential(0, state, &write, scratch);
            *calls += progress.action != FM_STILL_WAIT;
            assert(++steps < 2000);
            if (progress.action == FM_STILL_DONE) {
                assert(progress.done == H ? done == H && frontier == H : halation_last_status == 4);
                break;
            }
            assert(progress.action == FM_STILL_PROGRESS ? progress.done > done && progress.done <= frontier : progress.done == done);
            assert(progress.action != FM_STILL_WAIT || frontier < H);
            more = progress.action == FM_STILL_WAIT || (progress.action == FM_STILL_PROGRESS && progress.done == frontier && frontier < H);
            done = progress.done;
        }
    }
    p->cleanup(0, state, settle != FM_STILL_APPLY ? FM_STILL_DECLINED : done == H ? FM_STILL_COMPLETED : FM_STILL_STOPPED);
    return done;
}

static void paint(unsigned int lamps)
{
    unsigned int x, y, k, s = 7;
    for (y = 0; y < H; ++y)
        for (x = 0; x < STRIDE; ++x)
            start[y * STRIDE + x] = (unsigned char)((x & 3) < 2 ? 20 + (s = s * 1103515245u + 12345u) % 9 : 120 + (x & 3) * 4);
    for (k = 0; k < 30 * lamps; ++k) {
        unsigned int cx = (k * 397u) % W, cy = (k * 211u) % H, r = 4 + k % 23;
        for (y = cy > r ? cy - r : 0; y < H && y <= cy + r; ++y)
            for (x = cx > r ? cx - r : 0; x < W && x <= cx + r; ++x)
                start[y * STRIDE + (x & ~1u) * 2 + (x & 1)] = 255;
    }
}

/* One shot; the picture must be the plain pass's. The calls it took, those that only wait for rows left out. */
static unsigned int shoot(void)
{
    unsigned int calls, pins = pinned, lit;
    memcpy(expected, start, BYTES);
    run_pass(&FM_XppLightPlainPass, expected, &calls);
    lit = halation_last_lit;
    memcpy(picture, start, BYTES);
    run_pass(&FM_StillLightPass, picture, &calls);
    assert(!memcmp(picture, expected, BYTES) && halation_last_lit == lit && halation_last_status == (lit ? 0 : 1));
    assert(pinned == pins + 2 && unpinned == pinned);
    return calls;
}

static void reset(void)
{
    memset(&FM_halation_dsp, 0, sizeof FM_halation_dsp);
    memset(&dsp_shot, 0, sizeof dsp_shot);
    memset(&life, 0, sizeof life);
    memset(&rooms, 0, sizeof rooms);
    memset(&FM_halation_lanes, 0, sizeof FM_halation_lanes);
    memset(&fake, 0, sizeof fake);
    memset(&memory, 0, sizeof memory);
}

enum { PICTURE = 0x265121A0, ROOM = 0x3B23A000, LANES = 0x3B83A000 };
static struct { unsigned int busy, broken, late, spoil, jobs, ran, message, senseless, windows; } dsp;     /* message: behind which a late job stops, 0 = half way */
static unsigned int job[5];
struct FM_FastClaritySlotState FM_FastClaritySlot_state;
unsigned int FM_FastClaritySlot_microseconds(void) { return milliseconds * 1000u; }

static unsigned int fake_bus(const void *address)
{
    unsigned int k;
    for (k = 0; k < 3; ++k)
        if (address && address == rooms.lent[k])
            return (rooms.low ? 0x2023A000u : ROOM) - k * HD_ROOM_BYTES;
    if (memory.lent && (const unsigned char *)address >= (unsigned char *)memory.lent &&
        (const unsigned char *)address < (unsigned char *)memory.lent + memory.bytes)       /* what the lanes leave of theirs */
        return LANES + (unsigned int)((const unsigned char *)address - (unsigned char *)memory.lent);
    return address ? (unsigned int)((const unsigned char *)address - picture) + PICTURE : 0;
}

enum FM_FastClaritySlotResult FM_FastClaritySlot_start(const struct FM_FastClaritySlotProgram *p, const unsigned int m[5], unsigned int wait)
{
    assert(p == &FM_halation_dsp_program && p->run_count && wait == FM_HALATION_DSP_WAIT && !dsp.ran);
    if (dsp.busy)
        return FM_FAST_CLARITY_SLOT_BUSY;
    if (dsp.broken)
        return FM_FAST_CLARITY_SLOT_BROKEN;
    assert(m[0] == PICTURE && m[1] == ROOM && (m[4] & 0xFFFFu) == HD_PITCH);
    memcpy(job, m, sizeof job);
    ++dsp.jobs;
    dsp.ran = 1;
    return FM_FAST_CLARITY_SLOT_OK;
}

enum FM_FastClaritySlotResult FM_FastClaritySlot_finish(const struct FM_FastClaritySlotExpect *e)
{
    const unsigned char *records = (const unsigned char *)rooms.lent[0] + (job[3] - PICTURE);
    unsigned int windows = (job[4] >> 16) - 1u, k, y, half, late = dsp.jobs == dsp.late, last;
    assert(dsp.ran && e->milliseconds >= 100u && e->messages);
    dsp.ran = 0;
    if (dsp.jobs == 1)
        dsp.windows = windows;
    FM_FastClaritySlot_state.ticks = 7;
    last = !late ? e->messages : dsp.message ? dsp.message : 8u * (windows / 2u) + 13u;
    FM_FastClaritySlot_state.counted = !late ? ~0u : dsp.senseless ? e->messages + 1u : last;
    for (k = 1; k <= windows; ++k)
        for (half = 0; half < 2; ++half) {              /* the window's upper rows, and those under them if it has more */
            const unsigned int *h = (const unsigned int *)(const void *)(records + k * HD_REC_BYTES + HD_HDR) + (half ? 5 : 16);
            assert(h[2] && h[2] <= HD_PITCH - h[1] && h[0] + h[4] <= HD_HEIGHT && (half || h[4]));
            for (y = h[0]; y < h[0] + h[4]; ++y)
                if (8u * k + (half ? 11u : 7u) + (y - h[0] >= 11u) <= last)      /* the message behind this row */
                    memcpy(picture + y * STRIDE + h[1], expected + y * STRIDE + h[1], h[2]);
            if (dsp.spoil && k == 1 && !half)
                picture[h[0] * STRIDE + h[1] + 5] ^= 1;
        }
    return late ? FM_FAST_CLARITY_SLOT_LATE : FM_FAST_CLARITY_SLOT_OK;
}

static void again(void) { reset(); memset(&dsp, 0, sizeof dsp); }

/* Compared shots, and all that keeps the DSP out of one. */
static void check_shots(void)
{
    const struct FM_HaloDspState *s = &FM_halation_dsp;
    unsigned int k, n, reserves = 0;
    for (k = 1; k <= 5; ++k) {                          /* compared shots first */
        shoot();
        assert(s->drawn == k && !s->cores && !s->why && !s->off && s->checked == (k < 3 ? k : 3) && !s->bad && !s->outside);
        assert(s->ahead == (k >= 3 && s->stages > 1));    /* the third in two sets */
        assert(s->from == HD_TILE_ROWS && s->stages && s->windows && s->ticks == 7 * s->stages && !dsp.ran);
        reserves += k <= 3 ? 3 : 1;                     /* copies only while shots are compared */
        assert(rooms.reserves == reserves && (k <= 3 || s->stages <= 2) && rooms.releases == rooms.reserves && !memory.lent && !fake.alive);
    }
    paint(0);                                           /* nothing glows */
    n = dsp.jobs;
    shoot();
    assert(dsp.jobs == n && rooms.releases == rooms.reserves);
    paint(8);

    again(); dsp.busy = 1;                              /* busy is not for good; broken is */
    shoot();
    assert(s->cores == 1 && s->why == HD_BUSY && !s->off && !s->from && rooms.releases == 3);
    dsp.busy = 0;
    shoot();
    assert(s->drawn == 1 && s->cores == 1 && !s->why);
    dsp.broken = 1;
    shoot();
    assert(s->cores == 2 && s->off == HD_START && rooms.releases == 9);
    dsp.broken = 0; n = dsp.jobs;
    shoot();
    assert(s->cores == 3 && s->why == HD_OFF && dsp.jobs == n && rooms.reserves == 9);


    again(); rooms.refuse = 3;                          /* no slot; a slot where the next photo wants its own */
    shoot();
    assert(s->cores == 1 && s->why == HD_LEASE && !dsp.jobs && !s->off);
    again(); rooms.low = 1;
    shoot();
    assert(s->cores == 1 && s->why == HD_LEASE && rooms.reserves == 1 && rooms.releases == 1);
    again(); dsp.spoil = 1;                             /* one wrong byte: the cores' stay */
    shoot();
    assert(s->bad == 1 && s->off == HD_DIFFERENT && s->cores == 1 && rooms.releases == 3);
}

static void check_late(void)
{
    const struct FM_HaloDspState *s = &FM_halation_dsp;
    unsigned int k;
    for (k = 1; k <= 2; ++k) {                          /* a job that does not end */
        again(); dsp.late = k; rooms.refuse = 2;        /* (one room: several stages) */
        shoot();
        assert(s->late == 1 && s->undone == 1 && s->cores == 1 && s->off == HD_LATE && (k == 1 ? !s->from : s->from) && rooms.releases == 1);
        shoot();
        assert(s->cores == 2 && s->why == HD_OFF && dsp.jobs == k);
    }
}

/* This part's share of the messages: every one of `parts` parts takes each `parts`-th. */
static void check_messages(unsigned int part, unsigned int parts)
{
    const struct FM_HaloDspState *s = &FM_halation_dsp;
    unsigned int k, n, torn = 0, turn = 0;
    /* A later shot has no copies: the same job ends behind every message in turn. */
    again(); life.checked = 3; life.ahead = 1;
    shoot();                                            /* `expected` holds from here on */
    n = dsp.windows;
    for (k = 9; k <= 8u * n + 18u; k += k < 32u || k > 8u * n + 4u ? 1u : k + 155u > 8u * n + 5u ? 8u * n + 5u - k : 155u) {
        unsigned int calls, y, x, left = 0, x0 = STRIDE, x1 = 0, y0 = H, y1 = 0;
        if (turn++ % parts != part)
            continue;
        again();
        life.checked = 3; life.ahead = 1; dsp.late = 1; dsp.message = k; dsp.senseless = 0;
        memcpy(picture, start, BYTES);
        run_pass(&FM_StillLightPass, picture, &calls);
        for (y = 0; y < H; ++y)
            for (x = 0; x < STRIDE; ++x)
                if (picture[y * STRIDE + x] != expected[y * STRIDE + x]) {
                    assert(picture[y * STRIDE + x] == start[y * STRIDE + x]);
                    ++left;
                    if (y < y0) y0 = y;
                    if (y > y1) y1 = y;
                    if (x < x0) x0 = x;
                    if (x > x1) x1 = x;
                }
        assert(s->late == 1 && s->off == HD_LATE && !s->undone && !s->drawn + !s->cores == 1 && s->torn <= 1 && rooms.reserves == 1 && rooms.releases == 1);
        assert(!left || (s->torn && y1 - y0 < 28 && x1 - x0 < 896));    /* one window at most */
        torn += s->torn;
    }
    assert(torn * parts > 20);
    shoot();
    assert(s->why == HD_OFF && dsp.jobs == 1);
    again(); life.checked = 3; life.ahead = 1; dsp.late = 1; dsp.senseless = 1; dsp.message = 100;      /* a count that can't be: nobody draws on */
    memcpy(picture, start, BYTES);
    run_pass(&FM_StillLightPass, picture, &k);
    assert(memcmp(picture, expected, BYTES) && s->torn == 1 && !s->drawn && !s->cores && s->from == HD_TILE_ROWS);
    for (k = 0; k < BYTES; ++k)
        assert(picture[k] == start[k] || picture[k] == expected[k]);
    printf("%u torn\n", torn);
}

/* late: the job is, too. */
static void check_lost(unsigned int n, unsigned int part, unsigned int parts)
{
    unsigned int k, waits, unfinished = 0, kept = 0;
    /* A lane is lost at every wait of a shot in turn; with a late job that has the undo in it, else comparison and sums. */
    again(); dsp.late = n;
    shoot();
    waits = fake.waits;                             /* `expected` holds from here on */
    for (k = 1; k <= waits; ++k) {
        unsigned int calls;
        if (k % parts != part)
            continue;
        again(); dsp.late = n; fake.never_done = k;
        memcpy(picture, start, BYTES);
        run_pass(&FM_StillLightPass, picture, &calls);
        assert(!dsp.ran && FM_halation_lanes.stuck <= 1);
        if (halation_last_status == 4)
            ++unfinished;                           /* not drawn to the end, and told */
        else
            assert(!memcmp(picture, expected, BYTES));
        if (FM_HaloDsp_lost()) {                    /* whatever `why` says, the rooms stay */
            assert(!rooms.releases && rooms.reserves);
            ++kept;
            calls = dsp.jobs;
            fake.never_done = 0;
            memcpy(picture, start, BYTES);
            run_pass(&FM_StillLightPass, picture, &calls);
            assert(!memcmp(picture, expected, BYTES) && !rooms.releases && FM_HaloDsp_lost());
            for (calls = 0; calls < 3; ++calls)
                free(rooms.lent[calls]);
        } else
            assert(rooms.releases == rooms.reserves);
        if (memory.lent) { free(memory.lent); memory.lent = 0; }
    }
    printf("%u shots with a lane lost beside the DSP, rooms kept; %u unfinished; %u waits\n", kept, unfinished, waits);
    assert(kept * parts > (n ? 3 : 8) && unfinished);
}

int main(int count, char **arguments)
{
    struct x70_halo_config config;
    const char *name = count > 1 ? arguments[1] : "";
    unsigned int part = count > 3 ? (unsigned int)atoi(arguments[2]) : 0, parts = count > 3 ? (unsigned int)atoi(arguments[3]) : 1;
    assert(part < parts && STRIDE == HD_PITCH && !x70_halo_setting_config(3, 0, 0, 6240, &config) && !x70_halo_prepare(&config, &tables));
    offer_drawer();
    paint(8);
    if (!strcmp(name, "shots"))
        check_shots();
    else if (!strcmp(name, "late"))
        check_late();
    else if (!strcmp(name, "messages"))
        check_messages(part, parts);
    else if (!strcmp(name, "lost"))
        check_lost(0, part, parts);
    else if (!strcmp(name, "lost-late"))
        check_lost(1, part, parts);
    else
        assert(!"no such part");
    return 0;
}
