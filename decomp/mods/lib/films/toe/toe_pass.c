/* The X100VI gain-row toe applies its luma lookup before film tables and
 * Color Chrome. The table cache is keyed by the captured development. */
#include "x70mod.h"
#include "fm_event.h"
#include "fm_still_exr2.h"
#include "x70_still_passes.h"
#include "fm_look_order.h"
#include "fm_film_still.h"
#include "fm_film_still_exr2.h"
#include "fm_film_tables_exr2.h"
#include "film_toe.h"

#if FILM_TOE_ROWS
/* Set on CPU0 at join; lib/still-passes/exr2/workers cleans them to memory before core 1 reads them. */
static struct film_toe_table table FM_CROSS_CORE;
FM_CORE1_INPUT(table, FM_StillRunRowStage);
static unsigned short row[FILM_TOE_CONTROLS];
static unsigned int work[256];
/* The development `table` was built for and what it came to: a burst, or the next shot at the same settings,
 * keeps it. */
static struct FM_FilmStillGain built;
static int changes;

static int same(const struct FM_FilmStillGain *a, const struct FM_FilmStillGain *b)
{
    const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
    unsigned int i;
    for (i = 0; i != sizeof *a; ++i)
        if (x[i] != y[i]) return 0;
    return 1;
}

/* The default settings: DR100 or DR200 (film_hs_slot 1 and 2), HIGHLIGHT and SHADOW 0 and no D RANGE PRIORITY
 * (STRONG, or a tone curve it rewrote). The stage's own gain table follows the row there: the lookup moves luma by
 * at most two codes and a picture by under 0.01 delta E a pixel, so the toe is dropped. */
int film_toe_plain(const struct FM_FilmStillGain *gain)
{
    unsigned int i;
    if (gain->strong || gain->h || gain->s || (gain->slot != 1 && gain->slot != 2))
        return 0;
    for (i = 0; i != sizeof gain->segments; ++i)
        if (gain->segments[i] != gain->film_segments[i]) return 0;
    for (i = 0; i != 28; ++i)
        if (gain->points[i] != gain->film_points[i]) return 0;
    return 1;
}

int film_toe_table_of(const struct FM_FilmStillGain *gain, struct film_toe_table *out,
                      unsigned short controls[FILM_TOE_CONTROLS], unsigned int scratch[256])
{
    struct film_toe_stage shot;
    if (gain->strong)
        shot.row = film_toe_strong[gain->row];
    else {
        film_toe_row(controls, film_toe_rows[gain->row][gain->slot & 3], gain->h, gain->s,
                     film_toe_split[gain->slot & 3]);
        shot.row = controls;
    }
    shot.gain = gain->gain;
    shot.segments = gain->segments;
    shot.points = gain->points;
    shot.film_segments = gain->film_segments;
    shot.film_points = gain->film_points;
    return film_toe_lookup(&shot, out, scratch);
}

int film_tables_toe(const FM_StillShot *picture) __attribute__((weak));

/* An ACROS still whose grain does not run (GRAIN EFFECT OFF with NOISE REDUCTION +1 or more) would walk the plane
 * for the toe alone. Only D RANGE PRIORITY STRONG is worth that walk: without the toe an ACROS picture differs by
 * 0.08-0.21 delta E a pixel (two codes at most) at DR400 with HIGHLIGHT and SHADOW -2, and by 0.7-1.9 (twelve codes)
 * at STRONG. With its grain the
 * toe is a stage of the grain's walk. */
static int alone_on_a_gray(const struct FM_FilmStillGain *gain, bool gray)
{
    return !gain->strong && gray &&
           !FM_StillExr2PassActive(FM_LOOK_TEXTURE);
}

#define FILM_TOE_OWNER 384u

typedef struct {
    struct FM_FilmStillGain gain;
    bool gray;
} ToeLook;

static const void *latch(const FM_StillShot *shot)
{
    const struct x70_still_plane *plane = FM_StillExr2Plane(shot);
    const struct FM_FilmStillGain *gain;
    FM_FilmStill still;
    if (!FM_FilmStill_read(shot, &still) || !(gain = still.gain) || plane->repeat || (plane->address & 3) || (plane->pitch & 3) ||
        film_toe_plain(gain) || (film_tables_toe && film_tables_toe(shot)))
        return NULL;
    static ToeLook look;
    look.gain = *gain;
    look.gray = still.monochrome_detail;
    return &look;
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
    const ToeLook *look = shot->settings;
    if (alone_on_a_gray(&look->gain, look->gray))
        return false;
    if (!built.carried || !same(&built, &look->gain)) {
        changes = film_toe_table_of(&look->gain, &table, row, work);
        built = look->gain;
    }
    *(bool *)state = look->gray;
    return changes != 0;
}

static void rows(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    unsigned int y, pairs = view->rect.width / 2u;
    bool gray = *(const bool *)state;
    for (y = 0; y < view->rect.height; ++y) {
        unsigned int *first = (void *)(view->pixels + y * view->stride);
        (gray ? film_toe_gray_pairs : film_toe_pairs)(first, first + pairs, &table);
    }
}
FM_CORE1_DISPATCH(rows);  /* toe_pairs.S */

static const FM_StillStage stages[] = {{.kind = FM_STILL_ROW_LOCAL, .per_pixel = true, .run.rows = rows}};
static const FM_StillPass pass = {
    .state_bytes = sizeof(bool), .state_alignment = __alignof__(bool),
    .stages = stages, .stage_count = 1,
    .active = active, .prepare = prepare,
};
FM_STILL_PASS(toe, FILM_TOE_OWNER, FM_LOOK_FILM_TOE, .pass = &pass, .latch = latch);
#endif
