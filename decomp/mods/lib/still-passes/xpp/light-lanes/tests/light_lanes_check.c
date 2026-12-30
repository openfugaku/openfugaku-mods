/* The light pass on four cores (../light_lanes.c) beside the plain one (../../light.c) on the same pictures: the same bytes
 * when the lanes run, when a shot is checked, when a block or a thread is refused or lost, and when a drawer has done the
 * whole picture, a part of it, or nothing; what it keeps and gives back. */
#include "fake_threads.h"
#include "fm_halation_lanes.h"

/* A lane that goes wrong, for the checked shots to find: one cell's light, or the table the tile rows add from. */
static int spoil_light, spoil_picture;
static int light_spoiled(struct FM_HaloLanes *l, const struct FM_RowCrew *crew)
{
    int lit = FM_HaloLanes_light(l, crew);
    l->workspace.plane[2][l->columns] ^= (unsigned short)spoil_light;
    return lit;
}
static int extract_spoiled(struct FM_HaloLanes *l, const struct FM_RowCrew *crew)
{
    int done = FM_HaloLanes_extract(l, crew);
    unsigned int k;
    for (k = 0; spoil_picture && k < 65536u; ++k)
        ((unsigned char *)l->lane[0].light.added)[k] ^= 1;
    return done;
}
#define FM_HaloLanes_light light_spoiled
#define FM_HaloLanes_extract extract_spoiled
#include "../light_lanes.c"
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
static struct { void *lent; unsigned int bytes, refuse, reserves, releases, cleaned; } memory;
int (FM_Caches_transfer)(const void *storage, unsigned int bytes, enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    assert(storage && bytes && !(((uintptr_t)storage | bytes) & 63u));
    assert(kind == FM_CACHES_CLEAN_INVALIDATE && flags == FM_CACHES_NONE);
    if (storage == memory.lent)
        memory.cleaned = bytes;
    __atomic_fetch_add(&transfers, 1, __ATOMIC_RELAXED);
    return 1;
}
int FM_Caches_transferEnclosing(const void *storage, unsigned int bytes, enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    assert(storage && bytes && kind == FM_CACHES_CLEAN_INVALIDATE && flags == FM_CACHES_NONE);
    __atomic_fetch_add(&transfers, 1, __ATOMIC_RELAXED);
    return 1;
}
struct FM_MemoryBlock FM_Memory_reserveLease(unsigned int bytes, unsigned int alignment, enum FM_MemoryShare share)
{
    struct FM_MemoryBlock none = {0, 0, FM_MEMORY_CACHED}, block = {0, bytes, FM_MEMORY_CACHED};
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
    assert(block.address == memory.lent && block.bytes == memory.bytes && !fake.alive);    /* no thread outlives its stack */
    free(block.address);
    memory.lent = 0;
    ++memory.releases;
}

/* ---- the chain, as far as one pass sees it ---- */
enum { W = 1500, H = 1004, STRIDE = W * 2 + 32, BYTES = STRIDE * H };
static _Alignas(64) unsigned char start[BYTES], expected[BYTES], picture[BYTES];
static unsigned int stop_after;         /* the shot ends behind that many calls of the drawing (0: never) */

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
        unsigned int frontier = 0, more = 1, steps = 0, drawing = 0;
        while (!stop_after || drawing < stop_after) {
            FM_StillProgress progress;
            if (more)
                frontier = frontier + 16 < H ? frontier + 16 : H;
            write.rect.y = done;
            write.rect.height = frontier - done;
            write.pixels = done < frontier ? pixels + done * STRIDE : 0;
            progress = p->stages[0].run.sequential(0, state, &write, scratch);
            *calls += progress.action != FM_STILL_WAIT;
            drawing += progress.action != FM_STILL_WAIT;
            assert(++steps < 2000);
            if (progress.action == FM_STILL_DONE) {
                assert(progress.done == H ? done == H && frontier == H : halation_last_status == 4);
                break;
            }
            assert(progress.action == FM_STILL_PROGRESS ? progress.done > done && progress.done <= frontier : progress.done == done);
            assert(progress.action != FM_STILL_WAIT || frontier < H);
            more = progress.action == FM_STILL_WAIT ||
                   (progress.action == FM_STILL_PROGRESS && progress.done == frontier && frontier < H);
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

/* ---- A drawer: it stores the plain pass's bytes, and leaves from tile row `from`, tile `column` on to the cores. ---- */
static struct {
    unsigned int refuse, compares, steps, from, column, loses;                      /* the test's */
    unsigned int opens, stepped, closes, finishes, open, is_lost, time, spare;      /* what became of it */
} fake_drawer;
static struct FM_HaloLanes *drawn;

static unsigned int drawer_clock(void) { return milliseconds * 1000u; }
static int drawer_open(struct FM_HaloLanes *l, const struct FM_FrameCrewRows *rows, void *spare, unsigned int spare_bytes)
{
    assert(l->raster.data == picture && rows == &shot.rows && !fake_drawer.open && !((uintptr_t)spare & 63u));
    assert((unsigned char *)spare + spare_bytes == (unsigned char *)memory.lent + memory.bytes);
    ++fake_drawer.opens;
    if (fake_drawer.refuse)
        return 0;
    memset(spare, 0x5A, spare_bytes);                   /* its to use, and nobody else's */
    fake_drawer.spare = spare_bytes;
    fake_drawer.open = 1;
    fake_drawer.stepped = 0;
    drawn = l;
    return 1;
}
static int drawer_compares(void) { assert(fake_drawer.open); return (int)fake_drawer.compares; }
static int drawer_step(void)
{
    unsigned int r = tables.config.reduction, y, row, side;
    assert(fake_drawer.open);
    if (++fake_drawer.stepped < fake_drawer.steps)
        return 1;
    for (y = 0; y < H; ++y) {
        row = (y + r / 2) / r;
        side = row < fake_drawer.from ? W : row == fake_drawer.from && fake_drawer.column ? fake_drawer.column * r - r / 2 : 0;
        memcpy(picture + y * STRIDE, expected + y * STRIDE, side * 2);
    }
    fake_drawer.is_lost = fake_drawer.loses;
    return 0;
}
static unsigned int drawer_close(void)
{
    assert(fake_drawer.open && memory.lent && fake.alive);      /* before the threads and the block go */
    fake_drawer.open = 0;
    ++fake_drawer.closes;
    return fake_drawer.from < drawn->rows + 1 ? fake_drawer.from : drawn->rows + 1;
}
static unsigned int drawer_column(void) { assert(!fake_drawer.open); return fake_drawer.column; }
static int drawer_lost(void) { return (int)fake_drawer.is_lost; }
static void drawer_finished(unsigned int time) { ++fake_drawer.finishes; fake_drawer.time = time; }

static void reset(void)
{
    memset(&fake_drawer, 0, sizeof fake_drawer);
    fake_drawer.steps = 3;
    fake_drawer.from = ~0u;
    memset(&FM_halation_lanes, 0, sizeof FM_halation_lanes);
    memset(&fake, 0, sizeof fake);
    memset(&memory, 0, sizeof memory);
}

static void check_drawer(void)
{
    static const struct FM_StillLightDrawer one = {
        .clock = drawer_clock, .open = drawer_open, .compares = drawer_compares, .step = drawer_step, .close = drawer_close,
        .column = drawer_column, .lost = drawer_lost, .finished = drawer_finished,
    };
    static const struct { unsigned int from, column; } left[] = {{0, 0}, {1, 0}, {7, 5}, {30, 1}, {41, 62}, {~0u, 0}};
    const struct FM_HaloLanesState *s = &FM_halation_lanes;
    unsigned int k, n, calls;
    FM_StillLightLanes_setDrawer(&one);

    for (k = 0; k < sizeof left / sizeof *left; ++k)    /* all of the picture, a part of it, none; checked shots and later ones */
        for (n = 0; n < 2; ++n) {
            reset();
            FM_halation_lanes.checked = n ? 3 : 0;
            fake_drawer.compares = !n;
            fake_drawer.from = left[k].from;
            fake_drawer.column = left[k].column;
            shoot();
            assert(fake_drawer.opens == 1 && fake_drawer.stepped == 3 && fake_drawer.closes == 1 && fake_drawer.finishes == 1);
            assert(s->shots == 1 && s->checked == (n ? 3 : 1) && !s->bad && !s->stuck && memory.releases == 1);
            assert(s->light_us && fake_drawer.time && memory.cleaned == memory.bytes - fake_drawer.spare);
        }
    reset(); fake_drawer.refuse = 1;                    /* it has no time for the shot */
    shoot();
    assert(fake_drawer.opens == 1 && !fake_drawer.closes && fake_drawer.finishes == 1 && s->shots == 1 && s->checked == 1);
    paint(0);                                           /* nothing glows: it is not asked */
    reset();
    shoot();
    assert(!fake_drawer.opens && !fake_drawer.finishes && s->dark == 1);
    paint(1);
    reset(); memory.refuse = 1;                         /* the plain pass's shot: neither */
    shoot();
    assert(!fake_drawer.opens && s->refused == 1);

    shoot();                                            /* `expected` holds from here on */
    for (k = 1; k <= 3; ++k) {                          /* the chain stops the shot between two steps */
        reset(); fake_drawer.compares = 1; stop_after = k;
        memcpy(picture, start, BYTES);
        run_pass(&FM_StillLightPass, picture, &calls);
        assert(fake_drawer.opens == 1 && fake_drawer.closes == 1 && !fake_drawer.finishes && !s->shots && !s->stuck);
        assert(memory.releases == 1 && !fake.alive && !memcmp(picture, start, BYTES));
    }
    stop_after = 0;

    reset(); fake_drawer.loses = 1; fake_drawer.from = 20;      /* it lost a lane: nobody draws on, */
    memcpy(picture, start, BYTES);
    assert(run_pass(&FM_StillLightPass, picture, &calls) == 0 && halation_last_status == 4);
    assert(s->stuck == 1 && fake_drawer.closes == 1 && !fake_drawer.finishes && memory.releases == 1);
    assert(memory.cleaned == memory.bytes);             /* and the whole block is cleaned */
    shoot();                                            /* and the plain pass has every later shot */
    assert(memory.reserves == 1 && fake_drawer.opens == 1);
    reset(); fake_drawer.loses = 1;                     /* lost, but the picture was drawn to the end */
    shoot();
    assert(s->shots == 1 && !s->stuck && fake_drawer.finishes == 1 && memory.cleaned == memory.bytes);

    reset();                                            /* a lane lost while the cores draw what the drawer left */
    shoot();
    n = fake.waits;
    reset(); fake_drawer.from = 20; fake.never_done = n + 1;
    memcpy(picture, start, BYTES);
    assert(run_pass(&FM_StillLightPass, picture, &calls) == 0 && halation_last_status == 4);
    assert(s->stuck == 1 && fake_drawer.closes == 1 && !fake_drawer.finishes && memory.releases == 1);
    FM_StillLightLanes_setDrawer(0);
}

int main(void)
{
    const struct FM_HaloLanesState *s = &FM_halation_lanes;
    struct x70_halo_config config;
    unsigned int k, n;
    assert(!x70_halo_setting_config(3, 0, 0, 6000, &config) && !x70_halo_prepare(&config, &tables));
    reset();

    paint(1);
    for (k = 1; k <= 5; ++k) {                          /* checked shots first, then the lanes alone */
        n = shoot();
        assert(s->shots == k && s->checked == (k < 3 ? k : 3) && !s->bad && !s->stuck && !s->refused);
        assert(memory.reserves == k && memory.releases == k && !fake.alive && fake.ended == k);
        assert(k <= 3 ? n > 24 : n < 16);
    }
    assert(halation_last_lit && s->composite_milliseconds && s->settle_milliseconds && transfers);
    paint(0);                                           /* nothing glows, checked and not */
    shoot();
    assert(s->shots == 6 && !halation_last_lit);
    reset();
    shoot(); shoot();
    assert(s->shots == 2 && !s->checked && s->dark == 2 && !memory.lent);
    n = shoot();                                        /* three compared, then the plain pass is left out ... */
    assert(s->dark == 3 && shoot() < n / 2 && s->dark == 3 && s->shots == 4 && !s->checked && !memory.lent);
    paint(1);                                           /* ... but the first shots with a glow are compared all the same */
    shoot();
    assert(s->shots == 5 && s->checked == 1 && !s->bad);

    reset(); memory.refuse = 1;                         /* no block, then one again */
    shoot();
    assert(s->refused == 1 && !s->shots && !fake.begun && !memory.lent);
    memory.refuse = 0;
    shoot();
    assert(s->shots == 1 && s->checked == 1);

    for (k = 1; k <= 4; ++k) {                          /* fewer threads than lanes */
        reset(); fake.members_refused = k;
        shoot();
        assert(s->refused == 1 && !s->shots && !s->stuck && memory.releases == 1 && fake.ended == 1);
    }

    for (k = 1; k <= 3; ++k) {                          /* a thread is lost before anything is written: the plain pass */
        reset(); fake.never_done = k;
        shoot();
        assert(s->stuck == 1 && memory.releases == 1);
        shoot();
        assert(s->stuck == 1 && memory.reserves == 1);  /* and it stays with the plain pass */
    }
    reset();                                            /* lost while compositing: told, and off */
    shoot();
    n = fake.waits;
    reset(); fake.never_done = n;
    memcpy(picture, start, BYTES);
    assert(run_pass(&FM_StillLightPass, picture, &n) == 0 && halation_last_status == 4 && s->stuck == 1);

    reset(); fake.cannot_end = 1;                       /* a thread that stays keeps the block */
    shoot();
    assert(s->stuck == 1 && !memory.releases && memory.lent);
    fake.cannot_end = 0;
    shoot();
    assert(memory.reserves == 1);
    free(memory.lent);
    fake.alive = 0;

    reset();                                            /* tables that differ under the lanes: the plain bytes, and off */
    spoil_light = 1;
    shoot();
    assert(s->bad && !s->checked && memory.releases == 1);
    spoil_light = 0;
    shoot();
    assert(memory.reserves == 1);
    reset();
    spoil_picture = 1;
    shoot();
    assert(s->bad && !s->checked && memory.releases == 1 && s->shots == 1);
    spoil_picture = 0;
    shoot();
    assert(memory.reserves == 1);

    check_drawer();
    puts("light lanes: the plain bytes in every case");
    return 0;
}
