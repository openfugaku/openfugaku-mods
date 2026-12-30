/* A stretched still's preview frame: which rows are averaged and where they go, checked on the host
 * (tests/preview_check.c). */
#ifndef FM_XP4_STRETCHED_PREVIEW_H
#define FM_XP4_STRETCHED_PREVIEW_H

#include "../include/fm_still_preview_frame.h"
#include "fm_crop_rows.h"
#include "fm_crop_window.h"

/* The FPXR preview frame letterboxes the 3:2 picture. Playback cuts it back out of a 640x480 frame at rows
 * 27..452 (X-T3 0x021053c8, X-S10 0x024f13a8: the window {0, 27, 640, 426} for a 3:2 file), and a smaller
 * frame holds the same rows scaled: 13..225 of the X-T3's 320x240 frame, as measured there. */
enum { STRETCH_PREVIEW_WIDTH = XP4_STILL_PREVIEW_WIDTH, STRETCH_PREVIEW_HEIGHT = XP4_STILL_PREVIEW_HEIGHT,
       STRETCH_PREVIEW_ACTIVE_Y = 27 * XP4_STILL_PREVIEW_WIDTH / 640,
       STRETCH_PREVIEW_ACTIVE_HEIGHT = 426 * XP4_STILL_PREVIEW_WIDTH / 640,
       STRETCH_PREVIEW_CROPPED_MIN = 80 };

/* The rows of a preview window that become `output` rows; output 0 leaves the preview stock. */
struct stretch_preview {
    unsigned int top, height, output;
    int framed;                     /* the whole letterboxed frame, not a window the still crop narrowed */
};

/* `window` is the encoder descriptor's pitch, x, y, width and height, `ratio` the factor in hundredths. */
static inline struct stretch_preview stretch_preview_plan(const unsigned int *window, unsigned int ratio,
                                                              int native_3_2)
{
    struct stretch_preview plan = {window[2], window[4], 0, 0};
    plan.framed = !window[1] && !window[2] && window[4] == STRETCH_PREVIEW_HEIGHT;
    if (plan.framed) {
        if (!native_3_2) return plan;
        plan.top = STRETCH_PREVIEW_ACTIVE_Y;
        plan.height = STRETCH_PREVIEW_ACTIVE_HEIGHT;
    } else if (window[1] || plan.height < STRETCH_PREVIEW_CROPPED_MIN || plan.top > STRETCH_PREVIEW_HEIGHT ||
               plan.height > STRETCH_PREVIEW_HEIGHT - plan.top) {
        return plan;
    }
    plan.output = FM_crop_reduced_height(plan.height, ratio, !plan.framed);
    return plan;
}

/* Averages the rows of the plan in place. A whole frame keeps its window, the picture centered between black
 * bars; a cropped window takes the reduced height. 1 when the rows were rewritten. */
static inline int stretch_preview_apply(unsigned char *plane, unsigned int *window, struct stretch_preview plan,
                                          unsigned int order)
{
    unsigned int stride = window[0] * 2u, packed;
    if (!plan.output || !FM_crop_reduce_rows(plane + plan.top * stride, stride, STRETCH_PREVIEW_WIDTH,
                                             plan.height, plan.output))
        return 0;
    if (!plan.framed) {
        window[4] = plan.output;
        return 1;
    }
    packed = (STRETCH_PREVIEW_HEIGHT - plan.output) / 2u;
    FM_crop_move_rows(plane, window[0], 0, plan.top, packed, STRETCH_PREVIEW_WIDTH, plan.output);
    FM_crop_clear_bars(plane, window[0], STRETCH_PREVIEW_WIDTH, STRETCH_PREVIEW_HEIGHT, 0, packed,
                       STRETCH_PREVIEW_WIDTH, plan.output, order);
    return 1;
}

#endif
