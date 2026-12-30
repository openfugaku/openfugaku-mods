/* dsp_pass.h: the owner of dsp/hd_draw.c. */
#include "dsp_pass.h"
#include "dsp/hd_draw.h"
#include "dsp/hd_image.h"
#include "fm_caches.h"
#include "fm_event.h"
#include "fm_frame_crew.h"
#include "fm_memory.h"
#include "fm_still_light_lanes.h"

#ifndef FM_HALATION_DSP_BUS
#define FM_HALATION_DSP_BUS(address) ((unsigned int)(address))      /* the DSP's address is the cores' */
#endif
_Static_assert(sizeof(struct HdDraw_tile) == sizeof(struct FM_HaloTileStart), "one tile, two names");
_Static_assert(FM_HALO_LANES <= HD_LANES && FM_HALATION_DSP_ROOMS + 1u <= HD_ROOMS, "as many as the drawing takes");
#define CLEAN_BYTES 0x20000u            /* a lane cleans at a time */

struct FM_HaloDspState FM_halation_dsp __attribute__((used));
static struct HdDraw_life life;
static struct {
    struct HdDraw draw;
    struct FM_RowCrew crew;             /* the shot's own, watched */
    const struct FM_FrameCrewRows *rows;
    struct FM_MemoryBlock room[FM_HALATION_DSP_ROOMS];
    void *spare;                        /* a room that is not ours to give back */
    unsigned int spare_bytes;
    unsigned int opened, started, open;
    unsigned int lost;                  /* set once, never cleared */
} dsp_shot;

unsigned int FM_HaloDsp_clock(void)
{
    return FM_FastClaritySlot_microseconds();
}

/* ---- What hd_draw.c asks of its owner ---- */

unsigned int HdDraw_clock(void) { return FM_HaloDsp_clock(); }

unsigned int HdDraw_tiles(const void *source, unsigned int lane, unsigned int tile_row, struct HdDraw_tile *out)
{
    return FM_HaloLanes_tiles(source, lane, tile_row, (struct FM_HaloTileStart *)(void *)out);
}

void HdDraw_cache(const void *at, unsigned int bytes)
{
    (void)FM_Caches_transferEnclosing(at, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
}

int HdDraw_arm(const void *source, unsigned int first, unsigned int end)
{
    return FM_HaloLanes_composite((struct FM_HaloLanes *)(__UINTPTR_TYPE__)source, &dsp_shot.crew, first, end);
}

int HdDraw_start(const unsigned int mailbox[5])
{
    unsigned int t = FM_HaloDsp_clock();
    enum FM_FastClaritySlotResult r = FM_FastClaritySlot_start(&FM_halation_dsp_program, mailbox, FM_HALATION_DSP_WAIT);
    dsp_shot.started = FM_HaloDsp_clock();
    FM_halation_dsp.start_us += dsp_shot.started - t;
    if (r == FM_FAST_CLARITY_SLOT_OK) {
        ++FM_halation_dsp.stages;
        /* The DSP is ours until finish: a lane that is lost beside the job must not keep it from others for long. */
        FM_FrameCrew_limit(dsp_shot.rows->threads, FM_HALATION_DSP_LANE_TICKS);
    }
    return r == FM_FAST_CLARITY_SLOT_OK ? 0 : r == FM_FAST_CLARITY_SLOT_BUSY ? HD_BUSY : HD_START;
}

int HdDraw_finish(const struct HdDraw_expect *e)
{
    struct FM_FastClaritySlotExpect expect = {e->messages, e->cell, e->address, e->milliseconds, 0x283Cu};
    unsigned int t = FM_HaloDsp_clock();
    enum FM_FastClaritySlotResult r = FM_FastClaritySlot_finish(&expect);
    FM_FrameCrew_limit(dsp_shot.rows->threads, FM_STILL_LIGHT_LANE_TICKS);
    FM_halation_dsp.wait_us += FM_HaloDsp_clock() - t;
    FM_halation_dsp.job_us += FM_HaloDsp_clock() - dsp_shot.started;
    FM_halation_dsp.ticks += FM_FastClaritySlot_state.ticks;
    if (r == FM_FAST_CLARITY_SLOT_LATE)
        ++FM_halation_dsp.late;
    if (r == FM_FAST_CLARITY_SLOT_SHORT)
        FM_halation_dsp.note = FM_FastClaritySlot_state.note;
    return r == FM_FAST_CLARITY_SLOT_OK ? HD_FINE : r == FM_FAST_CLARITY_SLOT_LATE ? HD_LATE : HD_SHORT;
}

unsigned int HdDraw_messages(void) { return FM_FastClaritySlot_state.counted; }

/* ---- The shot ---- */

static int watched_run(const struct FM_RowCrew *crew, FM_RowWork work, const void *job, unsigned int bytes, unsigned int rows)
{
    int done = dsp_shot.rows->crew.run(&dsp_shot.rows->crew, work, job, bytes, rows);
    (void)crew;
    if (!done)
        dsp_shot.lost = 1;
    return done;
}

static void take_rooms(struct HdDraw_room *room, unsigned int want)
{
    unsigned int n;
    for (n = 0; n < want; ++n) {
        /* For the cores' use, as the pool lends it. The DSP comes in between: hd_draw.c has every line it reads in memory and
         * out of the caches before a start, and nobody touches those until the job is over. Lines left by a slot's earlier
         * users need nothing: the cores see one another's, and nothing is read here that was not written here first. */
        struct FM_MemoryBlock b = FM_Memory_reserveLease(HD_ROOM_BYTES, 64u, FM_MEMORY_OTHER_CORE);
        if (!b.address)
            break;
        if (FM_HALATION_DSP_BUS(b.address) < FM_HALATION_DSP_ROOM_LOW) {
            FM_Memory_release(b);
            break;
        }
        dsp_shot.room[n] = b;
        room[n] = (struct HdDraw_room){b.address, FM_HALATION_DSP_BUS(b.address), HD_ROOM_BYTES};
    }
    FM_halation_dsp.rooms = n;
}

struct cleaned { struct { unsigned char *at; unsigned int bytes; } part[FM_HALATION_DSP_ROOMS + 1u]; };
_Static_assert(sizeof(struct cleaned) <= FM_ROW_JOB_BYTES, "the crew's own copy");

static unsigned int pieces(unsigned int bytes) { return (bytes + CLEAN_BYTES - 1u) / CLEAN_BYTES; }

static void clean_rows(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct cleaned *c = job;
    for (; first < last && FM_RowLane_live(lane); ++first) {
        unsigned int k = 0, n = first, left;
        while (k < FM_HALATION_DSP_ROOMS && n >= pieces(c->part[k].bytes))
            n -= pieces(c->part[k++].bytes);
        if (n >= pieces(c->part[k].bytes))
            continue;
        left = c->part[k].bytes - n * CLEAN_BYTES;
        (void)FM_Caches_transfer(c->part[k].at + n * CLEAN_BYTES, left < CLEAN_BYTES ? left : CLEAN_BYTES, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    }
}
FM_ROW_WORK(clean_rows);

static int refuse(unsigned int why)
{
    FM_halation_dsp.why = why;
    return 0;
}

static void copy_life(void)
{
    FM_halation_dsp.off = life.off;
    FM_halation_dsp.checked = life.checked;
    FM_halation_dsp.bad = life.differ;
    FM_halation_dsp.outside = life.outside;
    FM_halation_dsp.undone = life.undone;
    FM_halation_dsp.ahead = life.ahead;
    FM_halation_dsp.torn = life.torn;
}

int FM_HaloDsp_open(struct FM_HaloLanes *l, const struct FM_FrameCrewRows *crew, void *spare, unsigned int spare_bytes)
{
    const struct x70_halo_raster *p = &l->raster;
    struct HdDraw_picture picture = {p->data, FM_HALATION_DSP_BUS(p->data), p->width, p->height, p->stride, l->workspace.plane[2],
                                     l->tables->linear, l};
    struct HdDraw_room room[FM_HALATION_DSP_ROOMS + 1u];
    struct FM_HaloDspState *s = &FM_halation_dsp;
    s->from = s->column = s->rooms = s->windows = s->stages = s->ticks = 0;
    s->tables_us = s->copy_us = s->start_us = s->job_us = s->dsp_us = s->wait_us = s->after_us = s->close_us = 0;
    if (life.off)
        return refuse(HD_OFF);
    if (FM_HaloDsp_lost())
        return refuse(HD_CREW);
    /* What hd_draw.c would refuse, before any memory is asked for. */
    if (p->width != HD_WIDTH || p->height != HD_HEIGHT || p->stride != HD_PITCH || l->columns != HD_COLUMNS || l->rows != HD_ROWS)
        return refuse(HD_SHAPE);
    if (picture.bus < 0x10000000u || picture.bus > 0x40000000u - HD_HEIGHT * HD_PITCH)
        return refuse(HD_PLACE);
    dsp_shot.opened = FM_HaloDsp_clock();
    dsp_shot.rows = crew;
    dsp_shot.crew.run = watched_run;
    take_rooms(room, life.checked < HD_CHECKED_PHOTOS ? FM_HALATION_DSP_ROOMS : 1u);
    if (!s->rooms)
        return refuse(HD_LEASE);
    dsp_shot.open = 1;
    room[s->rooms] = (struct HdDraw_room){spare, FM_HALATION_DSP_BUS(spare), spare_bytes};
    dsp_shot.spare = spare_bytes ? spare : 0;
    dsp_shot.spare_bytes = spare_bytes;
    if (!HdDraw_open(&dsp_shot.draw, &life, &dsp_shot.crew, &picture, room, s->rooms + (dsp_shot.spare != 0)))
        dsp_shot.draw.ready = 0;            /* nothing to step through; close gives the rooms back */
    return 1;
}

int FM_HaloDsp_step(void)
{
    return dsp_shot.open && HdDraw_step(&dsp_shot.draw);
}

int FM_HaloDsp_compares(void) { return dsp_shot.open && dsp_shot.draw.ready && dsp_shot.draw.checking; }

unsigned int FM_HaloDsp_close(void)
{
    struct FM_HaloDspState *s = &FM_halation_dsp;
    unsigned int k, n = 0, t, most;
    struct cleaned job = {0};
    if (!dsp_shot.open)
        return s->from;
    dsp_shot.open = 0;
    HdDraw_abandon(&dsp_shot.draw);
    t = FM_HaloDsp_clock();
    /* Nothing of ours stays in a cache over a slot stock will use. */
    for (k = 0; k < s->rooms + (dsp_shot.spare != 0); ++k) {
        job.part[k].at = k < s->rooms ? dsp_shot.room[k].address : dsp_shot.spare;
        most = k < s->rooms ? HD_ROOM_BYTES : dsp_shot.spare_bytes;
        job.part[k].bytes = HdDraw_used(&dsp_shot.draw, k);
        if (job.part[k].bytes > most)
            job.part[k].bytes = most;
        n += pieces(job.part[k].bytes);
    }
    if (!FM_HaloDsp_lost())
        (void)watched_run(&dsp_shot.crew, clean_rows, &job, sizeof job, n);     /* a lane lost here: the rooms are kept, too */
    for (k = 0; k < s->rooms && !FM_HaloDsp_lost(); ++k)
        FM_Memory_release(dsp_shot.room[k]);
    s->close_us = FM_HaloDsp_clock() - t;
    s->from = dsp_shot.draw.from;
    s->column = dsp_shot.draw.from_tile;
    s->why = dsp_shot.draw.why;
    s->windows = dsp_shot.draw.windows;
    s->tables_us = dsp_shot.draw.tables_us;
    s->copy_us = dsp_shot.draw.copy_us;
    s->after_us = dsp_shot.draw.after_us;
    s->dsp_us = FM_HaloDsp_clock() - dsp_shot.opened;
    copy_life();
    return s->from;
}

unsigned int FM_HaloDsp_column(void) { return FM_halation_dsp.column; }

int FM_HaloDsp_lost(void) { return dsp_shot.lost || dsp_shot.draw.lost; }

void FM_HaloDsp_finished(unsigned int microseconds)
{
    FM_halation_dsp.total_us = microseconds;
    if (FM_halation_dsp.from < HD_TILE_ROWS)
        ++FM_halation_dsp.cores;
    else if (!dsp_shot.draw.unproven)   /* (else nobody has drawn it to the end: `torn`) */
        ++FM_halation_dsp.drawn;
}

/* ---- The light pass has it from the camera's start on ---- */

static const struct FM_StillLightDrawer dsp_drawer = {
    .clock = FM_HaloDsp_clock, .open = FM_HaloDsp_open, .compares = FM_HaloDsp_compares, .step = FM_HaloDsp_step,
    .close = FM_HaloDsp_close, .column = FM_HaloDsp_column, .lost = FM_HaloDsp_lost, .finished = FM_HaloDsp_finished,
};
static void offer_drawer(void) { FM_StillLightLanes_setDrawer(&dsp_drawer); }
FM_ON(FM_BootBackground, offer_drawer);
