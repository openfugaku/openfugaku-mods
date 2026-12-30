/* The color pass (fm_still_color.h) on the plane of a main still, strip by
 * strip in the byte order the encoder reads, on the capture task alone. The
 * tables are color_tables.c's of the chain in use. */
#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#include "xpp_still_color.h"
#include "fm_still_queries.h"
#include "x70_color_chrome.h"

/* The last shot, for the checks: status 0 applied, 5 no tables for it.
 * mains: main stills offered with a look; shots: those that ran, and written:
 * the pairs their rows covered (0 when the plane is refused); levels: effect |
 * blue << 4. */
volatile unsigned int color_chrome_mains, color_chrome_shots, color_chrome_last_status, color_chrome_last_written,
    color_chrome_last_levels;

typedef struct {
    const struct x70_chrome_tables *tables;
    bool pinned;
} ColorShot;

/* A film's prepared table holds the look already. */
bool FM_StillColorTakes(const FM_StillShot *shot)
{
    return !FM_XppFilmTableIsPreparedAsk(FM_XppStillSourceOf(shot));
}

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->settings != NULL;
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *description,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)description;
    (void)scratch_bytes;
    const FM_StillColorLook *look = shot->settings;
    ColorShot *run = state;
    ++color_chrome_mains;
    ++color_chrome_shots;
    color_chrome_last_levels = (unsigned int)look->effect | (unsigned int)look->blue << 4;
    color_chrome_last_written = 0;
    run->pinned = true;
    run->tables = FM_XppColorPin(look);
    color_chrome_last_status = run->tables ? 0 : 5;
    return run->tables != NULL;
}

static void rows(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    const ColorShot *run = state;
    const unsigned int pairs = view->rect.width / 2u;
    const struct x70_chrome_order order = {view->packing.y0, view->packing.y1, view->packing.cb, view->packing.cr};
    if (!x70_chrome_rows_in_order(run->tables, view->pixels, pairs, view->rect.height, view->stride, &order))
        color_chrome_last_written += pairs * view->rect.height;
}

static void cleanup(void *self, void *state, FM_StillOutcome outcome)
{
    (void)self;
    (void)outcome;
    const ColorShot *run = state;
    if (run->pinned)
        FM_XppColorUnpin();
}

static const FM_StillStage stages[] = {{
    .kind = FM_STILL_ROW_LOCAL, .accepts_native_packing = true, .run.rows = rows,
}};
const FM_StillPass FM_StillColorPass = {
    .state_bytes = sizeof(ColorShot), .state_alignment = __alignof__(ColorShot),
    .stages = stages, .stage_count = 1, .active = active, .prepare = prepare, .cleanup = cleanup,
};
