#ifndef FOCAL_FLUID_PREVIEW_SLIDER_H
#define FOCAL_FLUID_PREVIEW_SLIDER_H

#include "focal_gesture.h"
#include <math.h>
#include <stdio.h>

enum { MAX_MERGE = 56, TRACK_WIDTH = 156, TRACK_MARGIN = 8 };

struct fluid_preview_slider {
    int value, maximum;
    char caption[32];
};

static int adjust_preview_slider(void *context, const struct Focal_Gesture *gesture)
{
    struct fluid_preview_slider *slider = context;
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE:
    case FOCAL_GESTURE_SHOULD_BEGIN:
        return 1;
    case FOCAL_GESTURE_BEGAN:
    case FOCAL_GESTURE_CHANGED:
    case FOCAL_GESTURE_RECOGNIZED: {
        const float fraction = (gesture->local_x - TRACK_MARGIN) / (TRACK_WIDTH - 2 * TRACK_MARGIN);
        slider->value = (int)roundf(slider->maximum * fminf(1, fmaxf(0, fraction)));
        Focal_invalidateCurrent();
        return 1;
    }
    default:
        return 0;
    }
}

static int preview_slider_key(void *context, uint16_t layer, const struct Focal_Event *event)
{
    struct fluid_preview_slider *slider = context;
    (void)layer;
    int step;
    if (event->kind == FOCAL_ADJUST) step = event->amount;
    else if (event->kind == FOCAL_MOVE && event->direction == FOCAL_LEFT) step = -1;
    else if (event->kind == FOCAL_MOVE && event->direction == FOCAL_RIGHT) step = 1;
    else return 0;
    slider->value = (int)fminf(slider->maximum, fmaxf(0, slider->value + step));
    Focal_invalidateCurrent();
    return 1;
}

static inline void fluid_preview_slider(struct fluid_preview_slider *state, const char *label,
                                        const char *unit, float caption_width,
                                        Clay_FloatingElementConfig position)
{
    const Clay_ElementId slider = FOCAL_ID("slider");
    const int length = snprintf(state->caption, sizeof state->caption, "%s %d%s", label, state->value, unit);
    CLAY(FOCAL_ID("slider controls"), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(36)},
                   .childGap = 16, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .floating = position,
    }) {
        CLAY(FOCAL_ID("caption"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(caption_width), CLAY_SIZING_FIXED(36)},
                .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        }) {
            CLAY_TEXT(((Clay_String){.length = length, .chars = state->caption}), CLAY_TEXT_CONFIG({
                .fontSize = 18, .textColor = {215, 223, 235, 255}, .wrapMode = CLAY_TEXT_WRAP_NONE,
            }));
        }
        FOCAL_LAYER(slider,
            .layout = {.sizing = {CLAY_SIZING_FIXED(TRACK_WIDTH), CLAY_SIZING_FIXED(36)},
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .interactive = true, .focusable = true) {
            CLAY(FOCAL_ID("track"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(TRACK_WIDTH), CLAY_SIZING_FIXED(4)}},
                .backgroundColor = {87, 101, 123, 255}, .cornerRadius = CLAY_CORNER_RADIUS(2),
            }) {}
            CLAY(FOCAL_ID("thumb"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(16), CLAY_SIZING_FIXED(16)}},
                .backgroundColor = {108, 191, 255, 255}, .cornerRadius = CLAY_CORNER_RADIUS(8),
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                    .offset = {state->value * (TRACK_WIDTH - 2 * TRACK_MARGIN) / (float)state->maximum, 10}},
            }) {}
        }
    }
    Focal_Gesture_attach(slider.id, FOCAL_GESTURE_PAN, 0, adjust_preview_slider, state);
    Focal_Gesture_attach(slider.id, FOCAL_GESTURE_TAP, 0, adjust_preview_slider, state);
    Focal_own(slider.id, preview_slider_key, 0, 0, state);
}

/* Merge-distance controls use the range of the upstream dock playground. */
static inline void fluid_merge_slider(struct fluid_preview_slider *state, float x, float y)
{
    state->maximum = MAX_MERGE;
    fluid_preview_slider(state, "Merge distance", "", 152, (Clay_FloatingElementConfig){
        .attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y},
    });
}

#endif
