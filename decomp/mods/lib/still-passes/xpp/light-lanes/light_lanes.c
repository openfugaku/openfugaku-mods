/* The light pass on four cores: the plain pass (../light.c) with its three parts run by lib/halation's lanes on threads
 * that live for the shot.
 *
 *   first settle   the plain pass's geometry; then one block for the shot (lib/memory) and four threads with their
 *                  stacks in it (lib/frame-crew), one per core. The caller only waits: its own stack is small.
 *   settle         extraction, source, spreads, light: in one call, well under the 100 ms after which the chain rests
 *                  and looks at the picture's mapping again; one call each in a shot that is checked. The caller sleeps
 *                  meanwhile, and the threads give way to camera threads themselves;
 *   composite      by the drawer where the build has one that takes the shot (fm_still_light_lanes.h), a step a call. The
 *                  lanes draw the tile rows it leaves, all of them as a rule, COMPOSITE_ROWS tile rows a call; a lane
 *                  writes what it changed back to memory itself, so that the encoder's copy does not rest on which core
 *                  walks its cache later;
 *   cleanup        the threads end, then the block goes back.
 *
 * A refused block or thread: the plain pass does the shot, from the start. The first CHECKED_SHOTS lit shots (and as many
 * dark ones) after power-on are done both ways and compared, light and picture. A difference keeps the plain bytes and
 * leaves every later shot to the plain pass. A thread that cannot be removed keeps the block for good, and the same
 * follows. */
#include "../include/xpp_still.h"
#include "../include/xpp_still_light.h"
#include "fm_caches.h"
#include "fm_frame_crew.h"
#include "fm_halation_lanes.h"
#include "fm_memory.h"
#include "../../include/fm_still_light_lanes.h"
#include "x70_timer_clock.h"

#ifndef XPP_STILL_LIGHT_LANES
#error "the target does not declare XPP_STILL_LIGHT_LANES: light.c's pass would have this one's name"
#endif
#if FM_STILL_LIGHT_GLOW
#error "the lanes take lib/halation's own light (x70_halo_light_own)"
#endif

#define PLAIN FM_XppLightPlainPass
#define LINE 64u

#ifndef FM_HALATION_LANES_CHECKED_SHOTS
#define FM_HALATION_LANES_CHECKED_SHOTS 3u
#endif
#define COMPOSITE_ROWS 20u              /* tile rows a call: 5 a lane, 1/7 of a full-size picture's 150 */
#define STACK_BYTES 8192u
#define SLOT_BYTES 0x600000u            /* what a lease really is: a slot of the image pool */
#define OBSERVE_ROWS 64u                /* rows the plain pass's extraction takes a call when it follows the lanes */
_Static_assert(FM_HALO_LANES == FM_FRAME_CREW_MEMBERS, "a lane per member");

static const struct FM_StillLightDrawer *drawer;    /* set while the camera starts, 0: none */
struct FM_HaloLanesState FM_halation_lanes __attribute__((used));

typedef struct {
    FM_XppLightShot plain;
    struct FM_HaloLanes *lanes;         /* 0: the plain pass has the shot */
    unsigned int since;
    unsigned char tried, step, checking, drawing;       /* drawing: DRAWER_* */
} LanesShot;
_Static_assert(sizeof(LanesShot) <= 64, "the chain keeps a pass's state in 64 bytes");

enum { EXTRACT, SOURCE, SPREAD, ENCODE, COMPARE, SETTLE_PARTS };
enum { DRAWER_UNASKED, DRAWER_DRAWS, DRAWER_DONE };

/* One shot at a time: the chain runs on one task. */
static struct FM_FrameCrew crew;
static struct {
    struct FM_FrameCrewRows rows;
    struct FM_MemoryBlock block;
    unsigned int column;                /* the first tile still to draw in tile row next_tile: 0 but behind a cut-off drawer */
    unsigned int since_us, used;        /* `used`: bytes from the block's start that are the lanes'; behind them the drawer's */
} shot;
static const char *const names[FM_FRAME_CREW_MEMBERS] = {"halo_l0", "halo_l1", "halo_l2", "halo_l3"};

void FM_StillLightLanes_setDrawer(const struct FM_StillLightDrawer *one)
{
    drawer = one;
}

static unsigned int microseconds(void)
{
    return drawer ? drawer->clock() : 0;
}

static void write_back(void)
{
    (void)FM_Caches_transfer(shot.block.address, shot.used, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
}

/* Part of one of the picture's rows, whose ends are not on cache lines. */
static void write_back_row(void *row, unsigned int bytes)
{
    (void)FM_Caches_transferEnclosing(row, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
}

static bool lanes_allowed(void)
{
    return !FM_halation_lanes.bad && !FM_halation_lanes.stuck;
}

/* The threads end, the block goes back, and the plain pass has what is left of the shot. */
static void close_lanes(LanesShot *run)
{
    run->lanes = NULL;
    if (run->drawing == DRAWER_DRAWS) { /* a shot that ends early; it draws nothing between two calls */
        (void)drawer->close();
        run->drawing = DRAWER_DONE;
    }
    if (!shot.block.address)
        return;
    if (!FM_FrameCrew_end(&crew)) {
        ++FM_halation_lanes.stuck;
        shot.block.address = NULL;
        return;
    }
    if (drawer && drawer->lost())       /* then nobody has cleaned the rest */
        shot.used = shot.block.bytes;
    write_back();                       /* nothing of ours stays in a cache over a block stock will use */
    FM_Memory_release(shot.block);
    shot.block.address = NULL;
}

static void open_lanes(LanesShot *run, const struct x70_halo_raster *raster)
{
    unsigned int lanes_bytes, stacks;
    struct FM_FrameCrewPlan plan = {.stack_bytes = STACK_BYTES, .members = FM_FRAME_CREW_MEMBERS, .own_core = 1, .names = names,
                                    .wait_ticks = FM_STILL_LIGHT_LANE_TICKS};
    run->checking = FM_halation_lanes.checked < FM_HALATION_LANES_CHECKED_SHOTS;
    lanes_bytes = FM_HaloLanes_bytes(raster, run->plain.tables, run->checking);
    if (!lanes_bytes)
        return;
    stacks = (lanes_bytes + LINE - 1u) & ~(LINE - 1u);
    shot.used = stacks + FM_FRAME_CREW_MEMBERS * STACK_BYTES;
    shot.block = FM_Memory_reserveLease(shot.used < SLOT_BYTES ? SLOT_BYTES : shot.used, FM_HALO_LANES_ALIGN,
                                        FM_MEMORY_OTHER_CORE);
    if (!shot.block.address) {
        ++FM_halation_lanes.refused;
        return;
    }
    write_back();                       /* lines left by the block's earlier users */
    run->lanes = FM_HaloLanes_open(raster, run->plain.tables, shot.block.address, lanes_bytes, run->checking, write_back_row);
    plan.stacks = (unsigned char *)shot.block.address + stacks;
    unsigned int members = FM_FrameCrew_begin(&crew, &plan);
    FM_FrameCrew_rows(&shot.rows, &crew, members);
    if (!run->lanes || members < FM_FRAME_CREW_MEMBERS) {
        ++FM_halation_lanes.refused;
        close_lanes(run);
    }
}

/* The crew did not finish: some thread is lost, or very late. */
static void lost(LanesShot *run)
{
    ++FM_halation_lanes.stuck;
    close_lanes(run);
}

/* The plain pass's extraction and mask, a step a call. The chain gives a pass with an `observe` its rows before settle;
 * this one has none, so that a shot the lanes do is read once. */
static FM_StillSettle plain_settle(void *self, FM_XppLightShot *plain, const FM_StillReadView *view, FM_StillScratch scratch)
{
    FM_StillReadView rows = *view;
    if (plain->failure || plain->extracted >= view->rect.height)
        return PLAIN.settle(self, plain, view, scratch);
    if (view->rect.height - plain->extracted > OBSERVE_ROWS)
        rows.rect.height = plain->extracted + OBSERVE_ROWS;
    PLAIN.observe(self, plain, &rows, view->rect.height, scratch);
    return FM_STILL_AGAIN;
}

static FM_StillSettle settled(LanesShot *run, int lit)
{
    halation_last_lit = (unsigned int)lit;
    halation_last_status = lit ? 0 : 1;
    FM_halation_lanes.settle_milliseconds = FM_TimerClock_milliseconds() - run->since;
    FM_halation_lanes.light_us = microseconds() - shot.since_us;
    shot.since_us = microseconds();
    if (lit)
        run->since = FM_TimerClock_milliseconds();
    else
        ++FM_halation_lanes.shots;
    return lit ? FM_STILL_APPLY : FM_STILL_SKIP;
}

static FM_StillSettle settle_part(void *self, void *state, const FM_StillReadView *view, FM_StillScratch scratch)
{
    LanesShot *run = state;
    struct x70_halo_raster raster = {(void *)view->pixels, view->rect.width, view->rect.height, view->stride};
    const struct FM_RowCrew *rows = &shot.rows.crew;
    int lit;
    if (!run->tried && lanes_allowed()) {
        run->tried = 1;
        run->since = FM_TimerClock_milliseconds();
        shot.since_us = microseconds();
        run->plain.geometry_ready = true;
        run->plain.failure = FM_XppLight_geometry(&run->plain, &raster);
        if (run->plain.failure)
            return PLAIN.settle(self, &run->plain, view, scratch);
        open_lanes(run, &raster);
        return FM_STILL_AGAIN;
    }
    if (!run->lanes)
        return plain_settle(self, &run->plain, view, scratch);

    switch (run->step) {
    case EXTRACT:
        if (!FM_HaloLanes_extract(run->lanes, rows))
            break;
        run->step = SOURCE;
        return FM_STILL_AGAIN;
    case SOURCE:
        lit = FM_HaloLanes_source(run->lanes, rows);
        if (lit < 0)
            break;
        run->step = lit ? SPREAD : ENCODE;
        if (run->step == ENCODE) {       /* nothing glows: the light is all 0 */
            if (!run->checking || FM_halation_lanes.dark >= FM_HALATION_LANES_CHECKED_SHOTS)
                return settled(run, 0);
            halation_last_lit = 0;
            run->step = COMPARE;
        }
        return FM_STILL_AGAIN;
    case SPREAD:
        if (!FM_HaloLanes_spread(run->lanes, rows))
            break;
        run->step = ENCODE;
        return FM_STILL_AGAIN;
    case ENCODE:
        lit = FM_HaloLanes_light(run->lanes, rows);
        if (lit < 0)
            break;
        if (!run->checking)
            return settled(run, lit);
        run->step = COMPARE;
        return FM_STILL_AGAIN;
    default: {                          /* the plain pass's light too, a step a call, and then the two compared */
        FM_StillSettle plain = plain_settle(self, &run->plain, view, scratch);
        unsigned int differ;
        if (plain == FM_STILL_AGAIN)
            return plain;
        differ = FM_HaloLanes_lightDiffers(run->lanes, FM_XppLight_cells());
        if (differ) {
            FM_halation_lanes.bad += differ;
            close_lanes(run);
            return plain;
        }
        if (!halation_last_lit)
            ++FM_halation_lanes.dark;
        return settled(run, (int)halation_last_lit);
    }
    }
    /* The plain pass from the start; it keeps nothing of the shot yet. */
    lost(run);
    return plain_settle(self, &run->plain, view, scratch);
}

static FM_StillSettle lanes_settle(void *self, void *state, const FM_StillReadView *view, FM_StillScratch scratch)
{
    LanesShot *run = state;
    FM_StillSettle result;
    unsigned int parts = 0;
    do
        result = settle_part(self, state, view, scratch);
    while (result == FM_STILL_AGAIN && run->lanes && !run->checking && ++parts < SETTLE_PARTS);
    return result;
}

static FM_StillProgress lanes_composite(void *self, void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    LanesShot *run = state;
    FM_XppLightShot *plain = &run->plain;
    unsigned int frontier = view->rect.y + view->rect.height, first = plain->next_tile, bad;
    int ended = 0;
    if (!run->lanes || !view->rect.height)
        return PLAIN.stages[0].run.sequential(self, plain, view, scratch);
    if (frontier < plain->height)
        return (FM_StillProgress){FM_STILL_WAIT, view->rect.y};
    if (view->pixels != run->lanes->raster.data) {  /* another picture than the settled one: nothing is drawn */
        close_lanes(run);
        halation_last_status = 4;
        return (FM_StillProgress){FM_STILL_DONE, view->rect.y};
    }
    if (run->drawing == DRAWER_UNASKED) {
        shot.column = 0;
        run->drawing = drawer && drawer->open(run->lanes, &shot.rows, (unsigned char *)shot.block.address + shot.used,
                                              shot.block.bytes - shot.used) ? DRAWER_DRAWS : DRAWER_DONE;
        if (run->drawing == DRAWER_DRAWS && drawer->compares())
            return (FM_StillProgress){FM_STILL_RETRY, view->rect.y};
    }
    if (run->drawing == DRAWER_DRAWS) {
        if (drawer->step())
            return (FM_StillProgress){FM_STILL_RETRY, view->rect.y};
        run->drawing = DRAWER_DONE;
        plain->next_tile = first = drawer->close();
        shot.column = drawer->column();
        if (first <= run->lanes->rows && !drawer->lost())
            return (FM_StillProgress){FM_STILL_RETRY, view->rect.y};
        ended = first <= run->lanes->rows;      /* a lost lane may still put old bytes into the picture: nobody draws on */
    }
    if (ended || !FM_HaloLanes_compositeFrom(run->lanes, &shot.rows.crew, first, shot.column, first + COMPOSITE_ROWS)) {
        lost(run);
        halation_last_status = 4;
        return (FM_StillProgress){FM_STILL_DONE, view->rect.y};
    }
    shot.column = 0;
    plain->next_tile = first + COMPOSITE_ROWS;
    if (plain->next_tile <= run->lanes->rows)
        return (FM_StillProgress){FM_STILL_RETRY, view->rect.y};
    bad = FM_HaloLanes_bad(run->lanes);
    FM_halation_lanes.bad += bad;
    if (run->checking && !bad)
        ++FM_halation_lanes.checked;
    ++FM_halation_lanes.shots;
    FM_halation_lanes.composite_milliseconds = FM_TimerClock_milliseconds() - run->since;
    if (drawer)
        drawer->finished(microseconds() - shot.since_us);
    return (FM_StillProgress){FM_STILL_PROGRESS, frontier};
}

static void lanes_cleanup(void *self, void *state, FM_StillOutcome outcome)
{
    LanesShot *run = state;
    unsigned int k;
    if (run->lanes)
        for (FM_halation_lanes.slept = k = 0; k < FM_FRAME_CREW_MEMBERS; ++k)
            FM_halation_lanes.slept += shot.rows.slept[k];
    close_lanes(run);
    PLAIN.cleanup(self, &run->plain, outcome);
}

static bool lanes_active(void *self, const FM_StillShot *taken)
{
    return PLAIN.active(self, taken);
}

/* The plain pass's state is the first part of this one's. */
static bool lanes_prepare(void *self, const FM_StillShot *taken, const FM_StillDescription *description, void *state,
                          size_t *scratch_bytes)
{
    return PLAIN.prepare(self, taken, description, state, scratch_bytes);
}

static const FM_StillStage lanes_stages[] = {{.kind = FM_STILL_SEQUENTIAL, .run.sequential = lanes_composite}};
const FM_StillPass FM_StillLightPass = {
    .state_bytes = sizeof(LanesShot), .state_alignment = __alignof__(LanesShot),
    .stages = lanes_stages, .stage_count = 1, .active = lanes_active,
    .prepare = lanes_prepare, .settle = lanes_settle, .cleanup = lanes_cleanup,
};
