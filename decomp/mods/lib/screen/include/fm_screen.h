#ifndef FM_SCREEN_H
#define FM_SCREEN_H

#include <stdbool.h>
#include <stdint.h>

#include "fm_event.h"

typedef enum {
    FM_SCREEN_LCD,
    FM_SCREEN_EVF,
    FM_SCREEN_HDMI,
    FM_SCREEN_OUTPUTS
} FM_ScreenOutput;

/* What a provider can do. An output can exist without a free layer, and a
 * body without readback still takes and shows a session. */
typedef struct FM_ScreenCapabilities {
    uint32_t outputs;
    uint32_t active;
    uint32_t layers;
    uint32_t readback;
    uint32_t present;
    uint32_t session;
    bool hdmi_connected;
} FM_ScreenCapabilities;

typedef struct FM_ScreenOutputs {
    uint32_t present;
    uint32_t active;
    bool hdmi_connected;
} FM_ScreenOutputs;

/* What the outputs are now. The revision advances when one appears, goes
 * away or the active output moves; FM_ScreenChanged tells subscribers to
 * read it on the emitting task. */
typedef struct FM_ScreenState {
    FM_ScreenOutputs outputs;
    uint32_t revision;
} FM_ScreenState;

/* A picture reached an output: the caller's frame id and where it arrived. */
typedef struct FM_ScreenPresented {
    uint32_t frame;
    uint32_t output;
} FM_ScreenPresented;

FM_STATE_EVENT(FM_ScreenChanged, FM_EVENT_TASK, "emitter locks", 0, 0, FM_screenState);
FM_EVENT(FM_ScreenPresented, FM_EVENT_TASK, "emitter locks", 0, 0);
FM_ScreenState FM_screenState(void);

/* An exclusive hold on one output; the provider defines its storage. */
typedef struct FM_ScreenSession FM_ScreenSession;

typedef struct FM_ScreenLayer {
    uint32_t id, x, y, width, height;
    uint8_t opacity;
} FM_ScreenLayer;

typedef struct FM_ScreenRect {
    int32_t x, y;
    uint32_t width, height;
} FM_ScreenRect;

typedef struct FM_ScreenFrame {
    uint32_t id, width, height, pitch;
    const void *pixels;
} FM_ScreenFrame;

typedef struct FM_ScreenReadback {
    uint32_t width, height, pitch;
    void *pixels;
} FM_ScreenReadback;

bool FM_Screen_capabilities(FM_ScreenCapabilities *out);
bool FM_Screen_outputs(FM_ScreenOutputs *out);
FM_ScreenSession *FM_Screen_take(FM_ScreenOutput output);
void FM_Screen_give(FM_ScreenSession *session);
bool FM_Screen_show(FM_ScreenSession *session, const FM_ScreenLayer *layer,
                    const void *pixels);
bool FM_Screen_hide(FM_ScreenSession *session, uint32_t layer);
/* The output still scans out these pixels: a hidden layer's storage is free
 * to reuse once this is false. */
bool FM_Screen_scanningOut(const void *pixels);
bool FM_Screen_opacity(FM_ScreenSession *session, uint8_t percent);
bool FM_Screen_present(FM_ScreenSession *session, const FM_ScreenFrame *frame,
                       uint32_t *reached);
bool FM_Screen_readback(FM_ScreenReadback *out);
bool FM_Screen_freeze(FM_ScreenSession *session);
void FM_Screen_unfreeze(FM_ScreenSession *session);

#endif
