/* The light pass (fm_still_light.h) over one workspace leased for the shot. */
#include "../include/fm_still_light.h"
#include "fm_halation_disc.h"
#include "fm_still_xp5_workspace.h"
#include "x70_halation_setting.h"

/* The red discs follow the last strength of lib/halation's setting. */
enum { FIRST_DISC = X70_HALO_STRENGTHS };

enum { LARGE_WORKSPACE = 627 * 1024, SMALL_WORKSPACE = 383 * 1024 };

typedef struct {
    uint64_t prepare, extract, mask, composite;
    uintptr_t workspace;
    uint32_t shots, bytes, cell, lit, lease, outcome;
} HalationTrace;

volatile HalationTrace fm_halation_xp5_trace;

typedef struct {
    struct x70_halo_config config;
    unsigned int rows, columns, next, tile, tier;
    uint32_t bytes, height;
    bool ready;
} HalationRun;

static uint32_t large = LARGE_WORKSPACE;
static uint32_t small = SMALL_WORKSPACE;

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    const FM_StillLightLook *look = shot->settings;
    return look && look->strength > X70_HALO_OFF && shot->origin == FM_STILL_CAPTURE &&
           shot->output == FM_STILL_JPEG;
}

static unsigned int ceil_cells(unsigned int pixels, unsigned int cell)
{
    return (pixels + cell - 1) / cell;
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *description,
                    void *state, size_t *scratch_bytes)
{
    const FM_StillLightLook *look = shot->settings;
    uint32_t capacity = *(uint32_t *)self;
    if (capacity == LARGE_WORKSPACE) {
        uint32_t shots = fm_halation_xp5_trace.shots;
        fm_halation_xp5_trace = (HalationTrace){.shots = shots + 1};
    } else if (fm_halation_xp5_trace.lease != 1) {
        return false;
    }

    HalationRun *run = state;
    unsigned int width = description->width, height = description->height;
    int strength = look->strength;
    run->tier = 0;
    if (strength >= FIRST_DISC) {
        unsigned int needed = FM_Disc_bytes(width, height);
        if (!needed || needed > capacity || capacity != LARGE_WORKSPACE)
            return false;
        run->tier = strength - FIRST_DISC + 1;
        run->height = height;
        run->bytes = needed;
        scratch_bytes[0] = needed;
        fm_halation_xp5_trace.bytes = needed;
        fm_halation_xp5_trace.cell = 24;
        return true;
    }
    if (x70_halo_setting_config((unsigned int)strength, (unsigned int)look->color, (unsigned int)look->size,
                                width, &run->config))
        return false;

    unsigned int span = (height * 3 / 2 > width) ? height * 3 / 2 : width;
    unsigned int pitch_q8 = (span * 4096u + 2448u) / 4896u;
    unsigned int cell = (pitch_q8 >> 8) & ~3u;
    if (cell < 4)
        cell = 4;
    for (; cell <= 64; cell += 4) {
        unsigned int columns = ceil_cells(width, cell), rows = ceil_cells(height, cell);
        size_t bytes = sizeof(struct x70_halo_tables) + 4u * columns * rows * sizeof(uint16_t) +
                       3u * columns * sizeof(uint32_t);
        if (bytes > capacity)
            continue;
        run->rows = rows;
        run->columns = columns;
        run->height = height;
        run->bytes = capacity;
        run->config.reduction = cell;
        unsigned int scale = (pitch_q8 + cell / 2) / cell;
        run->config.scale = scale < 64 ? 64 : scale > 512 ? 512 : scale;
        scratch_bytes[0] = capacity;
        fm_halation_xp5_trace.bytes = capacity;
        fm_halation_xp5_trace.cell = cell;
        fm_halation_xp5_trace.lease = 1;
        return true;
    }
    return false;
}

static struct x70_halo_workspace halo_workspace(struct x70_halo_tables *tables, const HalationRun *run)
{
    uint16_t *base = (void *)(tables + 1);
    unsigned int cells = run->columns * run->rows;
    return (struct x70_halo_workspace){
        .plane = {base, base + cells, base + 2 * cells, base + 3 * cells},
        .cells = cells, .columns = (void *)(base + 4 * cells), .column_capacity = run->columns,
    };
}

static FM_StillSettle settle(void *self, void *state, const FM_StillReadView *view, FM_StillScratch scratch)
{
    (void)self;
    HalationRun *run = state;
    struct x70_halo_tables *tables = scratch.slots[0];
    const struct x70_halo_raster raster = {
        (void *)view->pixels, view->rect.width, view->rect.height, (unsigned int)view->stride
    };
    uint64_t start = FM_StillXP5Ticks();
    if (run->tier) {
        int lit = FM_Disc_analyze(&raster, run->tier, scratch.slots[0], run->bytes);
        fm_halation_xp5_trace.workspace = (uintptr_t)scratch.slots[0];
        fm_halation_xp5_trace.lease = 2;
        fm_halation_xp5_trace.mask = FM_StillXP5Ticks() - start;
        fm_halation_xp5_trace.lit = lit > 0 ? (uint32_t)lit : 0;
        return lit > 0 ? FM_STILL_APPLY : FM_STILL_SKIP;
    }
    struct x70_halo_workspace work = halo_workspace(tables, run);

    if (!run->ready) {
        fm_halation_xp5_trace.workspace = (uintptr_t)tables;
        fm_halation_xp5_trace.lease = 2;
        int result = x70_halo_prepare(&run->config, tables);
        fm_halation_xp5_trace.prepare = FM_StillXP5Ticks() - start;
        if (result)
            return FM_STILL_SKIP;
        run->ready = true;
        return FM_STILL_AGAIN;
    }
    if (run->next < run->rows) {
        int result = x70_halo_extract(&raster, tables, &work, run->next++, 1,
                                      work.columns + run->columns);
        fm_halation_xp5_trace.extract += FM_StillXP5Ticks() - start;
        return result ? FM_STILL_SKIP : FM_STILL_AGAIN;
    }
    int lit = x70_halo_mask(&raster, tables, &work);
    fm_halation_xp5_trace.mask = FM_StillXP5Ticks() - start;
    fm_halation_xp5_trace.lit = lit > 0 ? (uint32_t)lit : 0;
    return lit < 0 ? FM_STILL_SKIP : FM_STILL_APPLY;
}

static FM_StillProgress apply(void *self, void *state, const FM_StillWriteView *view,
                              FM_StillScratch scratch)
{
    (void)self;
    HalationRun *run = state;
    if (view->rect.height < run->height)
        return (FM_StillProgress){FM_STILL_WAIT, 0};

    const struct x70_halo_raster halo = {
        view->pixels, view->rect.width, view->rect.height, (unsigned int)view->stride
    };
    uint64_t start = FM_StillXP5Ticks();
    if (run->tier) {
        unsigned int rows = run->height - run->next;
        if (rows > 32)
            rows = 32;
        FM_Disc_render(&halo, scratch.slots[0], run->next, rows);
        fm_halation_xp5_trace.composite += FM_StillXP5Ticks() - start;
        run->next += rows;
        return run->next < run->height ? (FM_StillProgress){FM_STILL_RETRY, 0}
                                      : (FM_StillProgress){FM_STILL_DONE, run->height};
    }
    if (fm_halation_xp5_trace.lit && run->tile <= run->rows) {
        struct x70_halo_tables *tables = scratch.slots[0];
        struct x70_halo_workspace work = halo_workspace(tables, run);
        int result = x70_halo_composite(&halo, tables, &work, run->tile++, 1);
        fm_halation_xp5_trace.composite += FM_StillXP5Ticks() - start;
        return (FM_StillProgress){result < 0 ? FM_STILL_DONE : FM_STILL_RETRY, 0};
    }

    return (FM_StillProgress){FM_STILL_DONE, run->height};
}

static void cleanup(void *self, void *state, FM_StillOutcome outcome)
{
    (void)self;
    const HalationRun *run = state;
    if (run->bytes)
        fm_halation_xp5_trace.outcome = outcome;
}

static const FM_StillScratchSpec workspace = {
    .bytes = 0, .alignment = 64, .first = {FM_STILL_SETTLE, 0}, .last = {FM_STILL_CHANGE, 0},
};
static const FM_StillStage stage = {.kind = FM_STILL_SEQUENTIAL, .run.sequential = apply};

#define HALATION_PASS(capacity) { .self = &(capacity), .state_bytes = sizeof(HalationRun), \
    .state_alignment = _Alignof(HalationRun), .scratch = &workspace, .scratch_count = 1, \
    .stages = &stage, .stage_count = 1, .active = active, .prepare = prepare, .settle = settle, \
    .cleanup = cleanup }

const FM_StillPass FM_StillLightPass = HALATION_PASS(large);
const FM_StillPass FM_StillLightFallbackPass = HALATION_PASS(small);

void FM_StillLightChosen(const FM_StillLightLook *look)
{
    (void)look;
}

bool FM_StillLightPaused(void)
{
    return false;
}
