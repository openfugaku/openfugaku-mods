/* The light pass (fm_still_light.h) on two cores.
 *
 * The glow (lib/halation) is added to the developed plane of a still's
 * primary JPEG encode, once per capture, before image_warp streams it into
 * the encoder. It covers the rectangle image_warp reads (its Resize packet's
 * source), so every IMAGE SIZE, native or added aspect ratio, JPEG desqueeze
 * and RAW+JPEG gets it; the RAF's sensor data is never touched.
 * Core 1 extracts about half the cell rows into private buffers, and
 * composites too, through lib/plane-bands (its bounded in-place bands, or a
 * private copy CPU0 copies in), burst frames too. */
#include "../include/fm_still_exr2.h"
#include "../include/x70_still_passes.h"
#include "../include/target/fm_still_link.h"
#include "../include/target/fm_still_light_memory.h"
#include "../../include/fm_still_light.h"
#include "../../include/fm_still_run_events.h"
#include "fm_look_order.h"
#include "x70mod.h"
#include "../../include/fm_still_plane_rows.h"
#include "x70_spare_memory.h"
#include "fm_log.h"
#include "fm_core_jobs.h"
#include "x70_core1_caches.h"
#include "fm_core1_hand_back.h"
#include "x70_halation.h"
#include "x70_halation_setting.h"
#include "x70_effect_arena.h"
#include "x70_plane_bands.h"

/* The largest source: the developed plane of a full-size shot (grain.md,
 * "Control words"). The tables are built for its width (16-pixel cells), so
 * the glow has the same size in plane pixels for every unzoomed source. The
 * digital teleconverter's window (35 mm: 3920 x 2612, 50 mm: 2744 x 1828) is
 * scaled up after the glow, so its cells want to be 16 pixels times the zoom
 * (12.8 and 9): the smallest multiple of 4 from there that fits these planes'
 * 306 x 204 cells (cell_size: 16 at 35 mm, 12 at 50 mm), every radius scaled
 * to keep its size in pixels. Cells of exactly 16 x zoom (12 and 8) need
 * 343 x 229 cells, 129 KiB more working memory. */
#define PLANE_WIDTH 4896u
#define PLANE_HEIGHT 3264u
#define REDUCTION 16u
#define COLUMNS ((PLANE_WIDTH + REDUCTION - 1) / REDUCTION)
#define ROWS ((PLANE_HEIGHT + REDUCTION - 1) / REDUCTION)
#define CELLS (COLUMNS * ROWS)
#define PLANE_ENTRIES ((CELLS + 15u) & ~15u)        /* whole 32-byte lines per plane */
#define LINE 32u
#define LINE_ENTRIES (LINE / 2u)                     /* u16 plane entries per line */


/* CPU0's wait for core 1's rows, in 10 ms kernel ticks from when CPU0 has
 * finished its own rows (core 1 started at about the same time, so a
 * healthy job is normally done already). Core 1's job reads every other
 * raster row of 104 of the 204 cell rows, about 8.2 MB of the plane's
 * 16.1 MB (halation-setting.md), in about 19.5 M instructions plus about
 * 5.5 M invalidating its half (grain.md: 11.09 M per whole plane). At the
 * camera's measured plane bandwidth (grain.md, cards 9071ae25 and 8f9b352a:
 * 65-155 MB/s) that is 53-126 ms; 25 M instructions at an assumed 300 MHz
 * is 83 ms. Three times the slowest, 3 x 126 ms = 378 ms, rounded up: 40
 * ticks. With lib/core1-job's 2-tick settle, the longest a busy core 1 can
 * hold the shot is about 0.43 s (it was 3 s to minutes in polls). */
#define HALATION_JOIN_TICKS 40u

/* The user's settings. */
X70_SHARED static FM_StillLightLook chosen;

/* The tables (about 67 KiB) are cached spare memory held while HALATION is
 * on: kept between shots, rebuilt when a setting changes, released at OFF
 * (prepare()). Every per-shot buffer is lib/effect-arena's HALATION slice,
 * taken for the pass (the other still passes use the same memory while
 * halation is not running): reduced planes 0-3, each core's accumulators and
 * the column sums. The caches of the two cores are not coherent: a buffer
 * one core writes while the other runs starts and ends on a cache line
 * (core 1's accumulators and the rest are whole lines apart; core 1's rows of
 * planes 0 and 1 start and end on a line, struct halation_split), or a
 * writeback of a shared line would overwrite the other core's part. Core 1's
 * outputs (planes 0 and 1, its accumulators) are the slice's last
 * X70_EFFECT_HALO_CORE1_BYTES, which the pass quarantines after a stall. */
#define ACCUMULATOR_STRIDE ((2 * COLUMNS + LINE / 4 - 1) & ~(LINE / 4 - 1))
_Static_assert(PLANE_ENTRIES * 2 == X70_EFFECT_HALO_PLANE_BYTES && COLUMNS * 4 == X70_EFFECT_HALO_COLUMNS_BYTES &&
               ACCUMULATOR_STRIDE * 4 == X70_EFFECT_HALO_ACCUMULATOR_BYTES,
               "the arena's HALATION slice holds this mod's planes, accumulators and column sums");
#define ARENA(offset) (x70_effect_arena + X70_EFFECT_HALO_OFFSET + (offset))
/* Core 1's outputs sit at the end of the slice, clear of every row-local slice. */
#define PLANE0 ((unsigned short *)ARENA(X70_EFFECT_HALO_CORE1_OFFSET))
#define PLANE1 ((unsigned short *)ARENA(X70_EFFECT_HALO_CORE1_OFFSET + X70_EFFECT_HALO_PLANE_BYTES))
#define CORE1_ACCUMULATORS ((unsigned int *)ARENA(X70_EFFECT_HALO_CORE1_OFFSET + 2 * X70_EFFECT_HALO_PLANE_BYTES))
/* CPU0's accumulators, planes 2 and 3 and column sums share the row-local
 * slices: one pass at a time on CPU0. */
#define CPU0_ACCUMULATORS ((unsigned int *)ARENA(0))
#define PLANE(n) ((unsigned short *)ARENA(X70_EFFECT_HALO_ACCUMULATOR_BYTES + \
                                          ((n) - 2) * X70_EFFECT_HALO_PLANE_BYTES))     /* planes 2 and 3 */
#define COLUMN_SUMS ((unsigned int *)ARENA(X70_EFFECT_HALO_ACCUMULATOR_BYTES + 2 * X70_EFFECT_HALO_PLANE_BYTES))
/* Core 1's mask spreads: the halo's plane and core 1's column sums. Everything core 1 writes (planes 0
 * and 1, its accumulators, these) is the slice from X70_EFFECT_HALO_CORE1_OFFSET to its end. */
#define SPREAD_PLANE ((unsigned short *)ARENA(X70_EFFECT_HALO_SPREAD_OFFSET))
#define SPREAD_COLUMNS ((unsigned int *)ARENA(X70_EFFECT_HALO_SPREAD_OFFSET + X70_EFFECT_HALO_PLANE_BYTES))
#define CORE1_RANGE_BYTES (X70_EFFECT_HALO_BYTES - X70_EFFECT_HALO_CORE1_OFFSET)
/* Written by CPU0 in prepare(), read by core 1. */
X70_SHARED static struct x70_halo_tables *halation_tables;

/* Last shot, for tests: status 0 applied, 2 tables
 * building, 3 applied with CPU0 extracting the rows core 1 did not take
 * (no worker slot for halation, or canceled), 4 engine refused, 5 core 1 stalled in
 * a claimed job: halation stays off until the camera restarts. The plane
 * is unchanged in 4, 5 and 7. Status 6: a second encode of a plane that
 * already has the glow passes through. Status 7: no working memory, because lib/effect-arena could not
 * reserve the arena for the shot, or another pass's stalled core-1 job may
 * still write part of it (logged). */
X70_SHARED unsigned int halation_shots, halation_last_status, halation_last_lit;
/* This shot's cell size and spread scale (Q8, lib/halation config.reduction and .scale): 16 and 256 at 28 mm,
 * 16 and 167 at 35 mm, 12 and 142 at 50 mm with DIGITAL TELE-CONV. upscaling on, REALISTIC (cell_size). */
X70_SHARED unsigned int halation_scale, halation_cell;
X70_SHARED volatile unsigned int halation_building, halation_applying, halation_ready;
X70_SHARED struct FM_CoreJob halation_core1;     /* lib/core1-job */
/* Status 5 (above) no longer lasts until restart: a shot whose job core 1
 * did not finish within HALATION_JOIN_TICKS has no halation, and later
 * shots skip it (5 again) only until core 1 returns from that job
 * (quarantined()). Status 8: as 5 with core 1 wedged for 30 s. The plane is
 * unchanged in 8 too.
 * Kernel ticks from submitting the last core-1 job to its join (for camera
 * timing of HALATION_JOIN_TICKS); shots that skipped halation while an
 * abandoned job was quarantined; and 1 while core 1 is wedged (status 8,
 * the menu row reads PAUSED). */
X70_SHARED unsigned int halation_last_join_ticks, halation_skipped, halation_paused;

static unsigned int ready_key(const FM_StillLightLook *look)
{
    return (unsigned int)look->strength | (unsigned int)look->color << 8 | (unsigned int)look->size << 12 | 1u << 16 |
           (unsigned int)look->fast << 17;
}

static bool wants_glow(const FM_StillLightLook *look)
{
    return look->strength > X70_HALO_OFF && look->strength < X70_HALO_STRENGTHS && look->color >= 0 &&
           look->color < X70_HALO_COLORS && look->size >= 0 && look->size < X70_HALO_SIZES;
}

/* The faster composite: one glow value per 2 x 2 block, light codes 1-4 dropped (lib/halation). */
static void speed_look(struct x70_halo_config *config, bool fast)
{
    config->min_code = fast ? 5u : 0u;
    config->half = fast;
}

/* ---- Tables: built when a setting changes or loads, or when the shot that read them ends. ---- */

/* Held while HALATION is on. */
FM_MEMORY_PLAN(halation_tables_plan, "halation/tables", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "halation",
               FM_PLAN_CACHED, sizeof(struct x70_halo_tables), LINE, 1);

/* Never while a shot reads them (halation_applying, which also stays 1 while
 * an abandoned core-1 job may still read them): halation_building and
 * halation_applying are each set before the other is read, so the pass and
 * this never both proceed. */
static void build_tables(void)
{
    struct x70_halo_config config;
    const FM_StillLightLook look = chosen;
    const bool on = wants_glow(&look);
    halation_building = 1;
    __asm__ volatile("dmb" ::: "memory");
    if (!halation_applying) {
        halation_ready = 0;
        if (!on) {
            if (halation_tables)
                x70_spare_memory_release(halation_tables);
            halation_tables = 0;
        } else if ((halation_tables || (halation_tables = FM_PLAN_RESERVE(halation_tables_plan, sizeof *halation_tables)) != 0) &&
                   !x70_halo_setting_config((unsigned int)look.strength, (unsigned int)look.color, (unsigned int)look.size, PLANE_WIDTH,
                                            &config) &&
                   (speed_look(&config, look.fast), 1) &&
                   !x70_halo_prepare(&config, halation_tables))
            halation_ready = ready_key(&look);
    }
    __asm__ volatile("dmb" ::: "memory");
    halation_building = 0;
}

#include "light_tables.h"

void FM_StillLightChosen(const FM_StillLightLook *look)
{
    chosen = *look;
    prepare();
}

/* Core 1 is wedged: the feature's row reads PAUSED. */
bool FM_StillLightPaused(void)
{
    return halation_paused != 0;
}

/* ---- The shot. ---- */

/* Written by CPU0 per shot, read by core 1, which never reads the arena's
 * base (an ordinary variable a take() may just have changed). */
X70_SHARED static struct x70_halo_raster raster;
X70_SHARED static struct x70_halo_workspace workspace = {{0, 0, 0, 0}, CELLS, 0, COLUMNS};
X70_SHARED static unsigned int *core1_accumulators;
X70_SHARED static unsigned short *spread_plane;
X70_SHARED static unsigned int *spread_columns;

/* The arena moves between reservations: point the workspace at it after each successful take. */
static void bind_workspace(void)
{
    workspace.plane[0] = PLANE0;
    workspace.plane[1] = PLANE1;
    workspace.plane[2] = PLANE(2);
    workspace.plane[3] = PLANE(3);
    workspace.columns = COLUMN_SUMS;
    core1_accumulators = CORE1_ACCUMULATORS;
    spread_plane = SPREAD_PLANE;
    spread_columns = SPREAD_COLUMNS;
}

/* CPU0: the raster's plane rows, each from its start to the end of its padding. */
static unsigned int raster_left;   /* bytes from a plane row's start to the raster's first column */

static void publish_rows(void)
{
    FM_StillPlaneRows_transfer(raster.data - raster_left, raster.height, raster.stride, FM_CACHES_CLEAN_INVALIDATE);
}

/* Core 1 extracts cell rows first..split-1, CPU0 the rest. Both ends are
 * whole lines of the reduced planes (first * columns and split * columns
 * entries are multiples of 16). first is at least 1 and split below the
 * last cell row, so the raster rows core 1 reads, and the lines it
 * invalidates, start and end inside the raster: a source that is not on a
 * cache line (RAW+JPEG's plane, aspect crops) shares those boundary lines
 * only with raster bytes nobody writes during the job. split balances the
 * cores (104 of 204 cell rows on core 1 at 4896 x 3264). A raster too small
 * to split runs on CPU0 (split 0). */
struct halation_split { unsigned int columns, rows, first, split; };

static int split_rows(struct halation_split *cells)
{
    unsigned int step = LINE_ENTRIES, c;
    if (x70_halo_cells(&raster, halation_tables, &cells->columns, &cells->rows) ||
        cells->columns > COLUMNS || cells->rows > ROWS)
        return -22;
    for (c = cells->columns; !(c & 1) && step > 1; c >>= 1)
        step >>= 1;
    cells->first = step;
    cells->split = ((cells->rows + step) / 2 + step - 1) / step * step;
    if (cells->split >= cells->rows || cells->first >= cells->split)
        cells->first = cells->split = 0;
    return 0;
}

/* Core-1 job: extracts cell rows first..split-1 into its private outputs
 * (those rows of planes 0 and 1, its accumulators), then publishes them.
 * It only reads the plane, and only invalidates it: a clean would itself be
 * a late write (lib/core1-job's ownership rule). What this core's cache
 * holds of the tables, the arena and the raster is from an earlier shot and
 * stale: FujiMod's cached memory by line (lib/core1-caches; the tables are a
 * spare-memory lease, the planes the arena), then the raster rows the
 * extraction samples (every second row). Never a whole-cache walk, which
 * would write back stock's lines too. CPU0 cleaned its own cache before
 * submitting and writes nothing of these rows or tables while the job runs. */
struct halation_job { unsigned int nonce, columns, first, split; };

unsigned int halation_core1_job(unsigned int payload, unsigned char length)
{
    const struct halation_job *job = (const struct halation_job *)payload;
    unsigned int offset, bytes, cell, end, row, y;
    if (length != sizeof(*job))
        return 1;
    if (!FM_CoreJobs_claim(&halation_core1, job->nonce))
        return 0;
    offset = job->first * job->columns;
    bytes = (job->split - job->first) * job->columns * 2;
    FM_Core1Caches_drop();
    cell = halation_tables->config.reduction;
    /* Each cell row's sampled raster rows just before that cell row's extraction (each cell row stands alone). */
    for (row = job->first; row < job->split; ++row) {
        end = (row + 1) * cell < raster.height ? (row + 1) * cell : raster.height;
        for (y = row * cell; y < end; y += 2)
            FM_Caches_transferEnclosing(raster.data + y * raster.stride, raster.width * 2, FM_CACHES_INVALIDATE,
                                        FM_CACHES_NONE);   /* stock plane rows */
        (void)x70_halo_extract(&raster, halation_tables, &workspace, row, 1, core1_accumulators);
    }
    FM_Caches_transfer(workspace.plane[0] + offset, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    FM_Caches_transfer(workspace.plane[1] + offset, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    /* Its accumulators too: no dirty line of the arena outlives the job (the arena goes back to the graphics pool). */
    FM_Caches_transfer(core1_accumulators, X70_EFFECT_HALO_ACCUMULATOR_BYTES, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    FM_Core1Caches_finish(&halation_core1, job->nonce);
    return 0;
}

/* The mask on both cores (lib/halation x70_halo_mask_source, x70_halo_spread, x70_halo_mask_light): core 1
 * spreads the halo from plane 0 into the spread plane, then the red in place in plane 0, with plane 1 as
 * its temporary; CPU0 spreads the core from its copy of plane 0 in plane 3, in place, with plane 2. Each
 * core writes only its own planes, so their lines are never shared. Read by core 1. */
X70_SHARED static struct x70_halo_spreads spreads;
X70_SHARED unsigned int halation_last_mask_split;   /* 0 shared with core 1, 1 CPU0 alone */

static void core1_spreads(void)
{
    x70_halo_spread(&spreads, X70_HALO_SPREAD_HALO, workspace.plane[0], spread_plane, workspace.plane[1],
                    spread_columns);
    x70_halo_spread(&spreads, X70_HALO_SPREAD_RED, workspace.plane[0], workspace.plane[0], workspace.plane[1],
                    spread_columns);
}

/* Core-1 job: core 1's spreads. CPU0 cleaned and invalidated its lines of the range before submitting and
 * does not touch it until the join; core 1 drops its stale lines first and leaves none dirty. */
unsigned int halation_spread_job(unsigned int payload, unsigned char length)
{
    const unsigned int *nonce = (const unsigned int *)payload;
    if (length != sizeof(*nonce))
        return 1;
    if (!FM_CoreJobs_claim(&halation_core1, *nonce))
        return 0;
    FM_Core1Caches_drop();
    core1_spreads();
    FM_Caches_transfer(workspace.plane[0], X70_EFFECT_HALO_PLANE_BYTES, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    FM_Caches_transfer(workspace.plane[1], X70_EFFECT_HALO_PLANE_BYTES, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    FM_Caches_transfer(spread_plane, X70_EFFECT_HALO_SPREAD_BYTES, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    FM_Core1Caches_finish(&halation_core1, *nonce);
    return 0;
}

/* After extraction: the lit cells, or -1 when core 1 claimed its spreads and did not answer (status 5). */
static int mask(void)
{
    unsigned int nonce = 0, y, at, width;
    int lit = x70_halo_mask_source(&raster, halation_tables, &workspace, &spreads), ran;
    halation_last_mask_split = 1;
    if (lit <= 0)
        return lit;
    width = (spreads.x1 - spreads.x0) * 2;
    for (y = spreads.y0; y < spreads.y1; ++y) {
        at = y * spreads.stride + spreads.x0;
        __builtin_memcpy(PLANE(3) + at, PLANE0 + at, width);
    }
    FM_Caches_transfer(PLANE0, CORE1_RANGE_BYTES, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    nonce = FM_CoreJobs_submit(&halation_core1, halation_spread_job, &nonce, sizeof nonce);
    x70_halo_spread(&spreads, X70_HALO_SPREAD_CORE, PLANE(3), PLANE(3), PLANE(2), COLUMN_SUMS);
    ran = nonce ? FM_CoreJobs_joinWithin(&halation_core1, nonce, HALATION_JOIN_TICKS) : 0;
    if (ran < 0)
        return -1;
    halation_last_mask_split = !ran;
    if (ran) {
        FM_Caches_transfer(PLANE0, X70_EFFECT_HALO_PLANE_BYTES, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
        FM_Caches_transfer(SPREAD_PLANE, X70_EFFECT_HALO_PLANE_BYTES, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
    } else {
        core1_spreads();
    }
    return x70_halo_mask_light(halation_tables, &workspace, &spreads, PLANE(3), SPREAD_PLANE, PLANE0);
}

/* The rectangle image_warp reads (lib/still-passes): the Resize packet's
 * source at any scale. 3:2, 16:9 and 1:1 at L read the whole 4896 x 3264
 * developed plane (16:9 and 1:1 a window of it), added aspect ratios a
 * centered crop (lib/picture-shape/exr2/shaped-capture: 5:4 starts 16 bytes into a cache line),
 * M and S scale the plane down, and RAW+JPEG develops it 16 bytes into a
 * line (0x46aa47f0, the address jpeg.md recorded on the camera). Probe runs:
 * halation-setting.md, "Sources". */
/* The cell size and spread scale for a zoom (Q12): cells of 16 pixels times the zoom, a multiple of 4 that
 * fits the capacity (larger when it would not), and the radii scaled so the glow's size in the saved picture
 * is the unzoomed glow's (x70_halo_zoom_scale). 4096: 16 and 256, the unzoomed engine exactly. */
static void cell_size(unsigned int zoom)
{
    unsigned int cell = REDUCTION * zoom / 4096u & ~3u;
    if (cell < 4)
        cell = 4;
    while (cell < REDUCTION && ((raster.width + cell - 1) / cell > COLUMNS || (raster.height + cell - 1) / cell > ROWS))
        cell += 4;
    halation_cell = cell;
    halation_scale = x70_halo_zoom_scale(zoom, REDUCTION, cell, halation_tables ? halation_tables->config.spread : 0);
}

/* Compositing on both cores (pre-merge 20ced650be): lib/plane-bands over the rectangle outside which
 * compositing changes nothing (x70_halo_lit_bounds), in bands of COMPOSITE_BAND_ROWS rows. Core 1 takes
 * bands from the top, in place where no cache line holds two
 * rows' data (each band claimed with interrupts masked: two rows, a few ms at most), else in a private
 * copy (planes 0 and 1, free after the mask) that CPU0 copies in; CPU0 takes the rest, and steals core
 * 1's unclaimed bands. Each core keeps each tile row's lit tiles (lib/halation x70_halo_composite_rows): with
 * BEST their walks at the tile row's first row, every band stepping a copy of them down to its own first
 * row, from either end; with FAST their terms. A tile is set up once per core and tile row, not once per
 * band. Core 1's walks
 * sit at the end of plane 0 (cleaned after each band, so core 1 leaves no dirty line in the arena),
 * CPU0's in plane 3; the copy scheme's two band buffers in plane 1. A compositing job abandoned at its
 * deadline (CPU0 finished the bands, the plane is whole) may still write planes 0 and 1: they are
 * quarantined in the arena, and halation skips its shots (status 5) until core 1 returns. Last shot:
 * lib/plane-bands' status
 * (0 shared, 1 CPU0 alone, 2 canceled at the deadline, 3 a claimed band unfinished; 4 CPU0's whole-plane
 * loop), whether core 1 ran in place, and the bands it composited. */
#define COMPOSITE_BAND_ROWS 2u
#define WALKS_BYTES ((X70_HALO_WALKS_BYTES(COLUMNS) + LINE - 1) & ~(LINE - 1))
#define CORE1_WALKS ((unsigned int *)PLANE0)
#define CPU0_WALKS ((unsigned int *)PLANE(3))
#define CORE1_BUFFER_BYTES ((X70_EFFECT_HALO_PLANE_BYTES / 2 / LINE) * LINE)   /* two buffers in plane 1 */
_Static_assert(WALKS_BYTES <= X70_EFFECT_HALO_PLANE_BYTES &&
               COMPOSITE_BAND_ROWS * 9888u <= CORE1_BUFFER_BYTES,
               "each core's walks fit a reduced plane; two bands of the widest plane fit the next");
X70_SHARED struct FM_CoreJob halation_composite_core1;
X70_SHARED struct x70_plane_bands_counters halation_composite_counters;
X70_SHARED unsigned int halation_last_composite_split, halation_last_composite_in_place,
    halation_last_composite_core1_bands;
/* Written by CPU0 before the run, read by core 1: the rectangle (x0, y0, x1, y1) and core 1's walks. */
X70_SHARED static unsigned int composite_bounds[4];
X70_SHARED static unsigned int *core1_walks;

/* lib/plane-bands' pass: rows first_row.. of the rectangle at `rows` (the plane, or core 1's copy). */
static void composite_band(const void *context, unsigned char *rows, unsigned int count, unsigned int stride,
                           unsigned int first_row, unsigned int lane)
{
    (void)context;
    (void)stride;
    (void)x70_halo_composite_rows(&raster, halation_tables, &workspace, composite_bounds[1] + first_row, count, rows,
                                  composite_bounds[0], composite_bounds[2], lane ? core1_walks : CPU0_WALKS);
    if (lane) {
        /* The walks' header and the entries of the rectangle's tile columns (x70_halo_composite_rows). */
        unsigned int r = halation_cell, last = (composite_bounds[2] - 1 + r / 2) / r;
        /* In whole lines: the walks own WALKS_BYTES, whole lines at the start of plane 0. */
        FM_Caches_transfer(core1_walks, (X70_HALO_WALKS_BYTES(last) + LINE - 1) & ~(LINE - 1), FM_CACHES_CLEAN, FM_CACHES_NONE);
    }
}

FM_CORE1_CALLBACK(composite_band, x70_plane_bands_job);  /* composite_bands.rows */

/* Read by core 1: uncached; the band height and buffers are set for each shot. */
X70_SHARED static struct x70_plane_bands composite_bands = {
    &halation_composite_core1, &halation_composite_counters, {0, 0}, COMPOSITE_BAND_ROWS,
    CORE1_BUFFER_BYTES, composite_band, 0, 0, 0, 1
};

/* After the mask. The raster was cleaned and invalidated before extraction and only read since
 * (plane_ready). By-line maintenance of FujiMod's memory (never a whole-cache walk, which writes back stock's
 * dirty lines too) writes back the mask's light (plane 2) and the walks' headers core 1 reads, and the lines
 * of planes 0, 1 and 3 the mask left dirty, which could otherwise reach memory over core 1's writes. */
static void composite(unsigned int tile_rows)
{
    struct x70_plane_bands_result result;
    unsigned int *b = composite_bounds;
    halation_last_composite_split = 4;
    halation_last_composite_in_place = 0;
    halation_last_composite_core1_bands = 0;
    if (x70_halo_lit_bounds(&raster, halation_tables, &workspace, b) > 0) {
        core1_walks = CORE1_WALKS;
        core1_walks[0] = 0;
        CPU0_WALKS[0] = 0;
        composite_bands.buffers[0] = (unsigned char *)PLANE1;
        composite_bands.buffers[1] = (unsigned char *)(PLANE1 + CORE1_BUFFER_BYTES / 2);
        /* By line, FujiMod's own memory only: its cached state (the tables, the walks' headers, the bands'
         * structures), then the four planes. Planes 0 and 1 are core 1's outputs and private copies, plane 2
         * holds the mask's light core 1 reads, plane 3 CPU0's walks and what the mask left dirty. */
        FM_Core1Caches_drop();
        FM_Caches_transfer(PLANE0, 2 * X70_EFFECT_HALO_PLANE_BYTES, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
        FM_Caches_transfer(PLANE(2), 2 * X70_EFFECT_HALO_PLANE_BYTES, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
        if (!x70_plane_bands_run(&composite_bands, raster.data + b[1] * raster.stride + b[0] * 2, raster.stride,
                                 (b[2] - b[0]) * 2, b[3] - b[1], &result)) {
            halation_last_composite_split = result.status;
            halation_last_composite_in_place = result.in_place;
            halation_last_composite_core1_bands = result.core1_bands;
            /* A claimed job that did not answer may still write its buffers and walks. */
            if (halation_composite_core1.stalled)
                x70_effect_arena_quarantine(X70_EFFECT_HALATION, ARENA(X70_EFFECT_HALO_CORE1_OFFSET),
                                            X70_EFFECT_HALO_CORE1_BYTES, &halation_composite_core1);
            return;
        }
    }
    (void)x70_halo_composite(&raster, halation_tables, &workspace, 0, tile_rows);
}

/* When core 1 does not take the job, CPU0 extracts its rows too. A job
 * core 1 claimed and never finished stops halation (status 5) before CPU0
 * writes the plane, and its private outputs are never read again. */
static unsigned int apply(void)
{
    struct halation_split cells;
    struct halation_job request;
    unsigned int job = 0, status = 0, offset, bytes, submitted = 0;
    int failed, lit, ran;
    /* Read by the stages only; the tables are built for any cell size and scale. */
    halation_tables->config.reduction = halation_cell;
    halation_tables->config.scale = halation_scale;
    if (split_rows(&cells))
        return 4;
    offset = cells.first * cells.columns;
    bytes = (cells.split - cells.first) * cells.columns * 2;
    /* In whole lines: the lease is sizeof *halation_tables rounded up to a line (halation_tables_plan). */
    FM_Caches_transfer(halation_tables, (sizeof *halation_tables + LINE - 1) & ~(LINE - 1), FM_CACHES_CLEAN, FM_CACHES_NONE);
    if (cells.split) {
        /* The last mask stage left core 1's plane rows dirty in CPU0's cache. */
        FM_Caches_transfer(PLANE0 + offset, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
        FM_Caches_transfer(PLANE1 + offset, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    }
    /* CPU0 reads and writes every row: read them fresh, and before core 1
     * reads its rows, so no dirty CPU0 line can reach DRAM under it. */
    publish_rows();
    if (cells.split) {
        request.columns = cells.columns;
        request.first = cells.first;
        request.split = cells.split;
        job = FM_CoreJobs_submit(&halation_core1, halation_core1_job, &request, sizeof request);
        submitted = FM_CoreJobs_ticks();
    }
    failed = cells.first ? x70_halo_extract(&raster, halation_tables, &workspace, 0, cells.first,
                                            CPU0_ACCUMULATORS) : 0;
    if (!failed)
        failed = x70_halo_extract(&raster, halation_tables, &workspace, cells.split, cells.rows - cells.split,
                                  CPU0_ACCUMULATORS);
    ran = job ? FM_CoreJobs_joinWithin(&halation_core1, job, HALATION_JOIN_TICKS) : 0;
    halation_last_join_ticks = job ? FM_CoreJobs_ticks() - submitted : 0;
    if (ran < 0)
        return 5;
    if (ran) {
        FM_Caches_transfer(PLANE0 + offset, bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
        FM_Caches_transfer(PLANE1 + offset, bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
    } else if (!failed && cells.split) {
        status = 3;
        failed = x70_halo_extract(&raster, halation_tables, &workspace, cells.first, cells.split - cells.first,
                                  CPU0_ACCUMULATORS);
    }
    if (failed)
        return 4;
    lit = mask();
    halation_last_lit = lit > 0 ? (unsigned int)lit : 0;
    if (lit == -1)
        return 5;
    if (lit < 0)
        return 4;
    if (!lit)
        return status;
    composite(cells.rows + 1);
    publish_rows();
    return status;
}

/* A core-1 job abandoned at its deadline (status 5, the shot without
 * halation) may still write its private outputs (planes 0 and 1, its
 * accumulators) and still reads the tables and the raster. Until core 1
 * returns from it, each shot skips halation (status 5 again, logged) and
 * leaves the raster, the tables and those buffers alone. Once core 1 has
 * returned (lib/core1-job releases the quarantine) halation resumes, after
 * rebuilding tables a setting change could not rebuild meanwhile. Only a
 * job still outstanding FM_CORE1_WEDGED_TICKS (30 s) after it was
 * abandoned pauses halation visibly: status 8, the menu row reads PAUSED,
 * until core 1 returns. */
static int quarantined(void)
{
    /* halation_applying is still 1 only after a shot that abandoned its job,
     * even if another caller of FM_CoreJobs_quarantined released it first. */
    if (!halation_core1.stalled && !halation_applying)
        return 0;
    if (!FM_CoreJobs_quarantined(&halation_core1)) {
        halation_paused = 0;
        __asm__ volatile("dmb" ::: "memory");
        release_tables();
        FM_Log_text("halation: core 1 returned; halation resumes", halation_core1.releases);
        return 0;
    }
    if (!halation_paused && FM_CoreJobs_wedged(&halation_core1, FM_CORE1_WEDGED_TICKS)) {
        halation_paused = 1;
        FM_Log_text("halation: core 1 wedged; halation paused", halation_core1.abandoned);
    }
    ++halation_skipped;
    halation_last_status = halation_paused ? 8 : 5;
    FM_Log_text("halation: core-1 job quarantined; shot without", halation_core1.abandoned);
    return 1;
}

typedef struct {
    FM_StillRect saved;
    unsigned int zoom;
    bool pinned;
} HaloShot;

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->settings && wants_glow(shot->settings);
}

/* The JPEG of a RAW+JPEG has the light from the preview's encode. */
static void run_finished(const struct FM_StillRunFinished *run)
{
    if (run->encoded_again && FM_StillExr2PassActive(FM_LOOK_LIGHT))
        halation_last_status = 6;
}
FM_ON(FM_StillRunFinished, run_finished);

static bool prepare_shot(void *self, const FM_StillShot *shot, const FM_StillDescription *description,
                         void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)scratch_bytes;
    HaloShot *run = state;
    const FM_StillLightLook *look = shot->settings;
    unsigned int want = ready_key(look);
    if (quarantined())
        return false;
    if (FM_CoreJobs_quarantined(&halation_composite_core1)) {
        ++halation_skipped;
        halation_last_status = 5;
        FM_Log_text("halation: core-1 compositing job quarantined; shot without", halation_composite_core1.abandoned);
        return false;
    }
    if (halation_core1.stalled) {
        halation_last_status = 5;
        return false;
    }
    run->pinned = true;
    halation_applying = 1;
    __asm__ volatile("dmb" ::: "memory");
    ++halation_shots;
    if (halation_building || halation_ready != want) {
        halation_last_status = 2;
        return false;
    }
    if (!x70_effect_arena_take(X70_EFFECT_HALATION, X70_EFFECT_HALO_OFFSET, X70_EFFECT_HALO_BYTES)) {
        halation_last_status = 7;
        return false;
    }
    bind_workspace();
    run->saved = description->saved;
    run->zoom = description->saved_scale_q12;
    return true;
}

static void develop(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    const HaloShot *run = state;
    const FM_StillRect saved = run->saved;
    raster_left = 2u * saved.x;
    raster.data = view->pixels + saved.y * view->stride + raster_left;
    raster.width = saved.width;
    raster.height = saved.height;
    raster.stride = view->stride;
    cell_size(run->zoom);
    halation_last_status = apply();
    if (halation_core1.stalled)
        x70_effect_arena_quarantine(X70_EFFECT_HALATION, ARENA(X70_EFFECT_HALO_CORE1_OFFSET),
                                    CORE1_RANGE_BYTES, &halation_core1);
}

static void cleanup(void *self, void *state, FM_StillOutcome outcome)
{
    (void)self;
    (void)outcome;
    const HaloShot *run = state;
    if (!run->pinned)
        return;
    __asm__ volatile("dmb" ::: "memory");
    if (halation_last_status != 5)
        release_tables();
    else
        FM_Log_text("halation: core-1 job abandoned; shot without", halation_core1.abandoned);
}

static const FM_StillStage stages[] = {{.kind = FM_STILL_ORDERED, .run.rows = develop}};
const FM_StillPass FM_StillLightPass = {
    .state_bytes = sizeof(HaloShot), .state_alignment = __alignof__(HaloShot),
    .stages = stages, .stage_count = 1, .active = active,
    .prepare = prepare_shot, .cleanup = cleanup,
};
