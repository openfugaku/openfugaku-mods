/* Runs the pass (pass.c) on a host picture, its rows offered in bands. */
#include <stdlib.h>

/* The feature registry is ARM-only; the pass needs no row here. */
#define FM_FEATURES_H
#define FM_FEATURE_HIDDEN() 0

#include "../pass.c"
#include "fm_still_negative_tables.h"

const struct FM_Negative_chroma *FM_StillBorderNegative(void)
{
    static struct FM_Negative_tables tables;
    static bool unpacked;
    if (!unpacked && FM_StillBorderUnpackNegative(&tables))
        abort();
    unpacked = true;
    return &tables.chroma;
}

volatile int borders_frame;

/* The settle result, or -1 when the pass refused the picture. */
int borders_shoot(const FM_BorderLook *look, unsigned char *pixels, unsigned int width, unsigned int height,
                  unsigned int stride, const unsigned int window[4], unsigned int band)
{
    const FM_StillPass *pass = &FM_BorderPass;
    const FM_StillShot shot = {.settings = look, .origin = FM_STILL_CAPTURE, .output = FM_STILL_JPEG,
                               .drive = FM_STILL_SINGLE};
    const FM_StillDescription desc = {.width = width, .height = height,
                                      .saved = {window[0], window[1], window[2], window[3]},
                                      .saved_scale_q12 = 4096};
    const FM_StillReadView whole = {.pixels = pixels, .stride = stride, .rect = {0, 0, width, height}};
    const FM_StillScratch scratch = {0};
    size_t bytes = 0;
    void *state = calloc(1, pass->state_bytes);
    int settled = -1;
    FM_BorderStartPicture();
    if (!state || !pass->active(NULL, &shot) || !pass->prepare(NULL, &shot, &desc, state, &bytes) || bytes)
        goto out;
    settled = pass->settle(NULL, state, &whole, scratch);
    if (settled == FM_STILL_APPLY) {
        for (unsigned int y = 0; y < height; y += band) {
            const unsigned int rows = height - y < band ? height - y : band;
            const FM_StillWriteView view = {.pixels = pixels + y * stride, .stride = stride,
                                            .rect = {0, y, width, rows}};
            pass->stages[0].run.rows(NULL, state, &view, scratch);
        }
        /* The sequential stage waits for the whole window. */
        FM_StillWriteView view = {.pixels = pixels, .stride = stride, .rect = {0, 0, width, 0}};
        FM_StillProgress progress;
        do {
            if (view.rect.height < height)
                view.rect.height = height - view.rect.height < band ? height : view.rect.height + band;
            progress = pass->stages[1].run.sequential(NULL, state, &view, scratch);
        } while (progress.action == FM_STILL_RETRY || view.rect.height < height);
    }
    pass->cleanup(NULL, state, FM_STILL_COMPLETED);
out:
    free(state);
    return settled;
}
