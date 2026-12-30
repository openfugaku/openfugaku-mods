#ifndef FM_STILL_XP5_WINDOW_H
#define FM_STILL_XP5_WINDOW_H

#include "fm_still_frame.h"
#include <stddef.h>
#include "fm_crop_composition.h"
#include "fm_crop_preview.h"
#include "fm_capture_geometry.h"

typedef struct {
    struct FM_crop_preview_plane preview;
    uint32_t *saved;
    FM_StillXP5Frame frame;
    struct FM_CaptureFormatsGeometry selection;
    struct FM_crop_layout crop;
    uint8_t *source;
    size_t bytes;
    bool transform;
    _Alignas(8) uint8_t descriptor[48];
} FM_StillXP5View;

/* The linked plane owner qualifies a window before any descriptor edit. */
struct FM_StillXP5WindowRequest {
    const FM_StillXP5Frame *main;
    struct FM_crop_rect rect;
    FM_StillXP5Frame *out;
};
FM_EVENT(FM_StillXP5WindowRequest, FM_EVENT_TASK, "still processing", 0, 0);

FM_StillXP5Frame FM_StillXP5Decode(const uint8_t *params, const uint8_t *descriptor);
bool FM_StillXP5BeginWindow(const FM_StillXP5Frame *frame, const uint8_t *descriptor, FM_StillXP5View *view);
bool FM_StillXP5Transform(const FM_StillXP5View *view);
void FM_StillXP5Preview(const uint8_t *context, const FM_StillXP5Frame *preview,
                         FM_StillXP5View *view);
void FM_StillXP5RestorePreview(FM_StillXP5View *view);

#endif
