/* The color pass (fm_still_color.h) on two cores.
 *
 * It darkens saturated colors on the developed plane of a still's primary
 * JPEG encode, once per capture, before grain and before the glow. The rows
 * are shared between CPU0 and core 1 (rows.c), burst frames too.
 *
 * The law tables are leased from spare memory while a look needs them and
 * kept until the user selects another; a look with no tables (an ordinary
 * bank at OFF / OFF) releases them. They are built when a setting changes; a
 * shot whose film needs others builds its own. Cached: the still passes clean
 * and invalidate every cache around a shot, so core 1 reads what CPU0 built. */
#include "../include/fm_still_exr2.h"
#include "../include/target/fm_still_link.h"
#include "../include/target/fm_still_color_memory.h"
#include "../include/x70_still_passes.h"
#include "../../include/fm_still_color.h"
#include "fm_event.h"
#include "x70mod.h"
#include "fm_look_order.h"
#include "x70_color_chrome.h"
#include "x70_color_chrome_setting.h"
#include "x70_spare_memory.h"
#include "fm_mod_declarations.h"
#include "gen/still_passes_exr2_workers_target.generated.h"

#define PLANE_PITCH STILL_PASSES_EXR2_WORKERS_STILL_PLANE_MAX_PITCH

static struct x70_chrome_tables *tables FM_CROSS_CORE;
FM_CORE1_INPUT(tables, FM_StillRunRowStage);  /* the row stage reads the pointer on core 1 */
#define TABLES_BYTES FM_CROSS_CORE_LINES(sizeof(struct x70_chrome_tables))
FM_MEMORY_PLAN(tables_plan, "color-chrome/tables", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "color-chrome",
               FM_PLAN_CACHED, TABLES_BYTES, FM_CROSS_CORE_LINE, 1);

FM_EVENT_DEFINE(FM_StillColorFoldedAsked);

/* The last shot, for tests: status 0 applied with core 1,
 * 2 tables building, 3 applied on CPU0 alone, 4 applied after canceling
 * core 1 at the deadline, 5 engine refused (plane unchanged), 6 the plane
 * was already processed (a second encode of the same capture), 7 working memory refused. bank 0
 * ordinary, 1 REALA ACE; rebuilt 1 when the shot built its own tables. */
X70_SHARED unsigned int color_chrome_shots, color_chrome_last_status, color_chrome_last_bank;
X70_SHARED unsigned int color_chrome_last_rebuilt, color_chrome_last_core1_bands, color_chrome_last_width;
X70_SHARED volatile unsigned int color_chrome_building, color_chrome_applying, color_chrome_ready;

#define NO_MEMORY (-12)

/* Key of a table set: bank | effect << 4 | blue << 8 | family << 12 | 1 << 16; 0 for none. */
static unsigned int key(const FM_StillColorLook *look)
{
    return look->bank | (unsigned int)look->effect << 4 | (unsigned int)look->blue << 8 | look->family << 12 | 1u << 16;
}

static int build(const FM_StillColorLook *look)
{
    struct x70_chrome_config config;
    color_chrome_ready = 0;
    if (!tables && !(tables = FM_PLAN_RESERVE(tables_plan, TABLES_BYTES)))
        return NO_MEMORY;
    if (x70_chrome_setting(look->bank, x70_chrome_family_law(look->family), (unsigned int)look->effect,
                           (unsigned int)look->blue, &config) != 1 ||
        x70_chrome_prepare(&config, tables))
        return -22;
    color_chrome_ready = key(look);
    return 0;
}

/* Core 1 was abandoned inside a shot and may still read the tables. */
static bool retiring;

static void unpin(void)
{
    __asm__ volatile("dmb" ::: "memory");
    color_chrome_applying = 0;
    retiring = false;
}

static void retire(void)
{
    if (retiring && !FM_StillExr2RowsBusy())
        unpin();
}

/* When a setting changes or loads; never during a shot. */
void FM_StillColorChosen(const FM_StillColorLook *look)
{
    const bool none = !x70_chrome_applies(look->bank, look->effect, look->blue);
    if (none && !tables)
        return;
    color_chrome_building = 1;
    __asm__ volatile("dmb" ::: "memory");
    if (!color_chrome_applying) {
        if (!none) {
            (void)build(look);
        } else {
            color_chrome_ready = 0;
            x70_spare_memory_release(tables);
            tables = 0;
        }
    }
    __asm__ volatile("dmb" ::: "memory");
    color_chrome_building = 0;
}

/* ---- The shot. ---- */

typedef struct {
    bool pinned;
} ColorShot;

bool FM_StillColorTakes(const FM_StillShot *shot)
{
    const struct x70_still_plane *plane = FM_StillExr2Plane(shot);
    retire();
    if ((plane->address & 3) || (plane->pitch & 3) || (plane->width & 1) || plane->pitch > PLANE_PITCH)
        return false;
    if (plane->repeat)
        color_chrome_last_status = 6;
    return !plane->repeat;
}

/* A film's table composed with the look, which its pass has just prepared. */
static bool folded(const FM_StillShot *shot)
{
    bool carried = false;
    FM_StillColorFoldedAsked_emit(&(struct FM_StillColorFoldedAsked){shot, &carried});
    return carried;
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
    (void)scratch_bytes;
    const FM_StillColorLook *look = shot->settings;
    ColorShot *run = state;
    if (folded(shot))
        return false;
    run->pinned = true;
    color_chrome_applying = 1;
    __asm__ volatile("dmb" ::: "memory");
    ++color_chrome_shots;
    color_chrome_last_bank = look->bank == X70_CHROME_REALA_ACE || look->bank == X70_CHROME_REALA_ACE_WORKING;
    color_chrome_last_width = description->width;
    color_chrome_last_rebuilt = 0;
    if (color_chrome_building) {
        color_chrome_last_status = 2;
        return false;
    }
    if (color_chrome_ready != key(look)) {
        color_chrome_last_rebuilt = 1;
        int built = build(look);
        if (built) {
            color_chrome_last_status = built == NO_MEMORY ? 7 : 5;
            return false;
        }
    }
    color_chrome_last_status = 7;
    return true;
}

FM_CORE1_DISPATCH(x70_chrome_rows);  /* its two row kernels */

static FM_StillSettle settle(void *self, void *state, const FM_StillReadView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)state;
    (void)view;
    (void)scratch;
    return FM_STILL_APPLY;
}

static void rows(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)state;
    (void)scratch;
    (void)x70_chrome_rows(tables, view->pixels, view->rect.width / 2u, view->rect.height, view->stride);
}

static void cleanup(void *self, void *state, FM_StillOutcome outcome)
{
    (void)self;
    const ColorShot *run = state;
    if (!run->pinned)
        return;
    if (outcome == FM_STILL_COMPLETED) {
        color_chrome_last_core1_bands = 0;
        color_chrome_last_status = 3;
    }
    if (FM_StillExr2RowsBusy())
        retiring = true;
    else
        unpin();
}

void FM_StillColorRunFinished(const struct FM_StillRunFinished *run)
{
    struct x70_still_fused by;
    (void)run;
    if (FM_StillExr2Traversal(FM_LOOK_COLOR, &by) && by.status < 3) {
        color_chrome_last_core1_bands = by.core1_rows;
        color_chrome_last_status = by.status == 0 ? 0 : by.status == 1 ? 3 : 4;
    }
}

static const FM_StillStage stages[] = {{.kind = FM_STILL_ROW_LOCAL, .per_pixel = true, .run.rows = rows}};
const FM_StillPass FM_StillColorPass = {
    .state_bytes = sizeof(ColorShot), .state_alignment = __alignof__(ColorShot),
    .stages = stages, .stage_count = 1, .active = active,
    .prepare = prepare, .settle = settle, .cleanup = cleanup,
};
