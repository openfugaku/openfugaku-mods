/* The still pass that fits a photograph inside a border: the whole developed picture is scaled down inside its own
 * canvas (lib/matte/inset). The saved JPEG keeps the stock size and proportions.
 *
 * It waits for the whole picture and then works in batches of BATCH_ROWS rows, so the chain can rest and check the
 * picture between them. A picture takes 1.3 to 1.7 s. */
#include "../../include/fm_picture_canvas.h"
#include "fm_matte_frame.h"
#include "fm_matte_inset.h"

#define BATCH_ROWS 8u            /* under 0.8 million instructions, 3 ms */

volatile unsigned int FM_PictureShape_fitStatus;

typedef struct {
    uint32_t raster_height;
    uint32_t step;               /* the next of FM_Matte_insetRows' steps */
    unsigned char luma;
} FitShot;
static struct FM_MatteInset inset;      /* the shot's: the chain runs on one still at a time and keeps 64 bytes for a pass */

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->settings != NULL;
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *description, void *state,
                    size_t *scratch_bytes)
{
    (void)self;
    FitShot *run = state;
    const struct FM_PictureFit *fit = shot->settings;
    FM_StillRect saved = description->saved;
    struct FM_crop_rect canvas = {saved.x, saved.y, saved.width, saved.height};
    struct FM_crop_layout layout;
    if (!FM_MatteFrame_canvas(canvas, fit->border, &layout) ||
        !FM_Matte_insetPlan(layout, &FM_Matte_bilinear, &inset)) {
        FM_PictureShape_fitStatus = 1;
        return false;
    }
    run->raster_height = description->height;
    run->luma = (unsigned char)fit->luma;
    scratch_bytes[0] = FM_Matte_insetScratch(&inset);
    FM_PictureShape_fitStatus = 2;
    return true;
}

static FM_StillProgress fit_batch(void *self, void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    FitShot *run = state;
    if (view->rect.y + view->rect.height < run->raster_height)
        return (FM_StillProgress){FM_STILL_WAIT, view->rect.y};
    if (!run->step)
        FM_Matte_insetBegin(view->pixels, view->stride, &inset, scratch.slots[0]);
    FM_Matte_insetRows(view->pixels, view->stride, &inset, run->luma, scratch.slots[0], run->step, BATCH_ROWS);
    run->step += BATCH_ROWS;
    if (run->step < FM_Matte_insetSteps(&inset))
        return (FM_StillProgress){FM_STILL_RETRY, view->rect.y};
    FM_PictureShape_fitStatus = 0;
    return (FM_StillProgress){FM_STILL_DONE, run->raster_height};
}

static const FM_StillScratchSpec lines[] = {{0, 8, {FM_STILL_CHANGE, 0}, {FM_STILL_CHANGE, 0}, false}};
static const FM_StillStage stages[] = {{.kind = FM_STILL_SEQUENTIAL, .run.sequential = fit_batch}};
const FM_StillPass FM_PictureShape_fitPass = {
    .state_bytes = sizeof(FitShot), .state_alignment = __alignof__(FitShot),
    .scratch = lines, .scratch_count = 1,
    .stages = stages, .stage_count = 1, .active = active, .prepare = prepare,
};
