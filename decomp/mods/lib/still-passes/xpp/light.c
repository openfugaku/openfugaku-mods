/* The light pass (fm_still_light.h) in time slices on the capture task.
 *   - Cells: the X70 used 16-pixel cells on its 4896-wide plane (spread scale
 *     256). The window's picture scale is taken from its long side against
 *     this body's frame (L, the 16:9 and 1:1 crops: 1; M and S: smaller), the
 *     X70 cell is scaled by the frame over 4896 and by that, and the cell is
 *     the nearest multiple of 4 below it that keeps the cell planes within
 *     the arena's capacity, with every radius rescaled (lib/halation
 *     config.scale), so the glow covers the same share of the picture as on
 *     the X70. L 3:2 on 6000 x 4000: 24-pixel cells, scale 209.
 *   - Memory: the four cell planes, the column sums and the accumulators are
 *     the effect arena's narrow part; light_tables.c of the chain in use has
 *     the tables.
 *   - One core. */
#include "../include/fm_still_light.h"
#include "xpp_still.h"
#include "xpp_still_light.h"
#include "xpp_conversion_cache.h"
#include "xpp_halation.h"
#include "x70_halation_glow.h"

#ifndef XPP_HALATION_COLUMNS
#define XPP_HALATION_COLUMNS 384u
#endif
#define X70_WIDTH 4896u                 /* the X70's plane, where cells were 16 pixels at scale 256 */
#define X70_CELL 16u
#define LINE 64u
#define PLANE_ENTRIES ((XPP_HALATION_CELLS + LINE / 2 - 1) & ~(LINE / 2 - 1))
#define PLANE_BYTES (PLANE_ENTRIES * 2u)
_Static_assert(PLANE_BYTES == XPP_HALATION_PLANE_BYTES, "lib/still-passes/xpp arena layout");
#define COLUMNS_BYTES (XPP_HALATION_COLUMNS * 4u)
#define ARENA_BYTES (4u * PLANE_BYTES + 3u * COLUMNS_BYTES)    /* planes, column sums, accumulators */
XPP_EFFECT_ARENA_SLICE(ARENA_BYTES);

/* Cell size and spread scale (Q8) for a window: 0, or -22 when no cell up to 64 fits the capacity. */
int FM_XppStillCells(unsigned int width, unsigned int height, unsigned int *cell, unsigned int *scale)
{
    unsigned int span = height * 3u / 2u > width ? height * 3u / 2u : width, effective, c, s;
    if (!width || !height || width > 8192u || height > 8192u)
        return -22;
    if (span > FM_HALATION_FRAME_WIDTH)
        span = FM_HALATION_FRAME_WIDTH;
    /* The X70's 16-pixel cell at this picture scale, Q8 pixels. */
    effective = (X70_CELL * 256u * span + X70_WIDTH / 2u) / X70_WIDTH;
    c = (effective >> 8) & ~3u;
    if (c < 4u)
        c = 4u;
    while ((width + c - 1u) / c > XPP_HALATION_COLUMNS ||
           ((width + c - 1u) / c) * ((height + c - 1u) / c) > XPP_HALATION_CELLS)
        if ((c += 4u) > 64u)
            return -22;
    s = (effective + c / 2u) / c;
    *cell = c;
    *scale = s < 64u ? 64u : s > 512u ? 512u : s;
    return 0;
}

#if defined(XPP_STILL_RAW_EDITOR)
/* The RAW editor's preview: the draft pass would extract its lights from the 768x512 downscale, where
 * averaging the picture first drops small lights under the 244 threshold. Before stock resizes the full
 * developed plane, raw-conversion/raw_conversion_body.c hands its address and the draft size to this hook; the draft pass's
 * geometry() then reads the full plane once, read-only, with the full window's extraction and maps its cell
 * planes onto the draft's cells (x70_halo_measure_draft) in its own arena workspace and tables, and masks
 * from those planes. The full plane is untouched by the resize and passes until the resize back. */
static const unsigned char *draft_source;
static unsigned int draft_source_width, draft_source_height, draft_source_stride;
static unsigned int draft_target_width, draft_target_height;

void FM_Xt20DraftSource(const unsigned char *plane, unsigned int width, unsigned int height,
    unsigned int stride, unsigned int target_width, unsigned int target_height)
{
    draft_source = plane;
    draft_source_width = width;
    draft_source_height = height;
    draft_source_stride = stride;
    draft_target_width = target_width;
    draft_target_height = target_height;
}
#endif

/* Each offer borrows the provider's halation workspace. */
static struct x70_halo_workspace workspace;

static void bind_planes(void)
{
    unsigned int k;
    for (k = 0; k < 4; ++k)
        workspace.plane[k] = (unsigned short *)(xpp_effect_arena + k * PLANE_BYTES);
    workspace.cells = PLANE_ENTRIES;
    workspace.columns = (unsigned int *)(xpp_effect_arena + 4 * PLANE_BYTES);
    workspace.column_capacity = XPP_HALATION_COLUMNS;
}
#define ACCUMULATORS ((unsigned int *)(xpp_effect_arena + 4 * PLANE_BYTES + COLUMNS_BYTES))


/* The last shot, for the checks: status 0 glow added, 1 nothing lit (plane
 * unchanged), 2 no tables for this shot, 4 engine refused (plane unchanged),
 * 7 window outside the arena's capacity (plane unchanged). lit = lit cells;
 * cell and scale = this shot's. */
volatile unsigned int halation_shots, halation_last_status, halation_last_lit, halation_cell, halation_scale;

bool FM_StillLightPaused(void)
{
    return false;
}

/* One picture at a time; the chain's state object is 64 bytes. */
static FM_StillLightLook shot_look;
static unsigned int light_state[FM_STILL_LIGHT_GLOW ? X70_HALO_GLOW_STATE_WORDS : 1u];

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->settings != NULL;
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *description,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)scratch_bytes;
    FM_XppLightShot *run = state;
    if (!xpp_effect_arena)
        return false;
    ++halation_shots;
    halation_last_lit = 0;
    run->begun = true;
    run->tables = FM_XppLightPin(shot->settings);
    run->height = description->height;
    shot_look = *(const FM_StillLightLook *)shot->settings;
    if (!run->tables) {
        halation_last_status = 2;
        return false;
    }
    bind_planes();
    return true;
}

static int geometry(FM_XppLightShot *run, const struct x70_halo_raster *raster)
{
    unsigned int cell, scale, columns = 0, rows = 0;
    if (FM_XppStillCells(raster->width, raster->height, &cell, &scale))
        return 7;
    halation_cell = cell;
    halation_scale = scale;
    run->tables->config.reduction = cell;
    run->tables->config.scale = scale;
    if (x70_halo_cells(raster, run->tables, &columns, &rows) ||
        columns > XPP_HALATION_COLUMNS || columns * rows > PLANE_ENTRIES ||
        FM_XPP_LIGHT->begin(light_state, raster, run->tables, &workspace, (unsigned int)shot_look.strength,
                     (unsigned int)shot_look.color, (unsigned int)shot_look.size, ACCUMULATORS))
        return 4;
#if defined(XPP_STILL_RAW_EDITOR)
    if (draft_source && draft_target_width == raster->width && draft_target_height == raster->height) {
        unsigned int cell_full, scale_full, sfirst = 0, scached;
        if (!FM_XppStillCells(draft_source_width, draft_source_height, &cell_full, &scale_full)) {
            scached = FM_XppConversionCache_on((unsigned int)(uintptr_t)draft_source,
                                               draft_source_stride * draft_source_height, &sfirst);
            run->measured = !x70_halo_measure_draft(draft_source, draft_source_width, draft_source_height,
                draft_source_stride, run->tables, &workspace, ACCUMULATORS, cell_full,
                raster->width, raster->height);
            FM_XppConversionCache_off(sfirst, scached);
        }
        draft_source = 0;
    }
#endif
    return 0;
}

static void observe(void *self, void *state, const FM_StillReadView *view, uint32_t height,
                    FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    FM_XppLightShot *run = state;
    const struct x70_halo_raster raster = {(void *)view->pixels, view->rect.width, height, view->stride};
    if (!run->geometry_ready) {
        run->geometry_ready = true;
        run->failure = geometry(run, &raster);
    }
#if defined(XPP_STILL_RAW_EDITOR)
    if (run->measured)                  /* the light came from the full plane */
        return;
#endif
    while (!run->failure && run->extracted < view->rect.height) {
        unsigned int end = height - run->extracted < 16u ? height : run->extracted + 16u;
        if (end > view->rect.height)
            break;
        FM_XPP_LIGHT->rows(light_state, &raster, run->tables, &workspace, run->extracted, end, ACCUMULATORS);
        run->extracted = end;
    }
}

static FM_StillSettle settle(void *self, void *state, const FM_StillReadView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    FM_XppLightShot *run = state;
    const struct x70_halo_raster raster = {(void *)view->pixels, view->rect.width, view->rect.height, view->stride};
    if (run->failure) {
        halation_last_status = run->failure;
        return FM_STILL_SKIP;
    }

    int lit = FM_XPP_LIGHT->mask(light_state, &raster, run->tables, &workspace, run->mask_step++);
    if ((FM_XPP_LIGHT->dark_ends ? lit > 0 : lit >= 0) && run->mask_step < FM_XPP_LIGHT->mask_steps)
        return FM_STILL_AGAIN;
    halation_last_lit = lit > 0 ? (unsigned int)lit : 0;
    halation_last_status = lit < 0 ? 4 : !lit ? 1 : 0;
    return lit > 0 ? FM_STILL_APPLY : FM_STILL_SKIP;
}

/* Tile rows start half a cell above the cells': tile t ends at row t * cell + cell / 2. */
static FM_StillProgress composite(void *self, void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    FM_XppLightShot *run = state;
    unsigned int cell = halation_cell, frontier = view->rect.y + view->rect.height;
    if (!view->rect.height)
        return (FM_StillProgress){FM_STILL_DONE, frontier};
    unsigned int end = run->next_tile * cell + cell - cell / 2u;
    if (end > run->height)
        end = run->height;
    if (frontier < end)
        return (FM_StillProgress){FM_STILL_WAIT, view->rect.y};
    struct x70_halo_raster raster = {
        view->pixels - view->rect.y * view->stride, view->rect.width, run->height, view->stride,
    };
    if (x70_halo_composite(&raster, run->tables, &workspace, run->next_tile, 1) < 0) {
        halation_last_status = 4;
        return (FM_StillProgress){FM_STILL_DONE, view->rect.y};
    }
    ++run->next_tile;
    if (end == view->rect.y)
        return (FM_StillProgress){FM_STILL_RETRY, end};
    return (FM_StillProgress){FM_STILL_PROGRESS, end};
}

static void cleanup(void *self, void *state, FM_StillOutcome outcome)
{
    (void)self;
    (void)outcome;
    const FM_XppLightShot *run = state;
#if defined(XPP_STILL_RAW_EDITOR)
    draft_source = 0;
#endif
    if (run->begun)
        FM_XppLightUnpin();
}

static const FM_StillStage stages[] = {{.kind = FM_STILL_SEQUENTIAL, .run.sequential = composite}};
const FM_StillPass FM_XPP_LIGHT_PASS = {
    .state_bytes = sizeof(FM_XppLightShot), .state_alignment = __alignof__(FM_XppLightShot),
    .stages = stages, .stage_count = 1, .active = active,
    .prepare = prepare, .observe = observe, .settle = settle, .cleanup = cleanup,
};

#ifdef XPP_STILL_LIGHT_LANES
int FM_XppLight_geometry(FM_XppLightShot *run, const struct x70_halo_raster *raster)
{
    return geometry(run, raster);
}

const unsigned short *FM_XppLight_cells(void)
{
    return workspace.plane[2];
}
#endif
