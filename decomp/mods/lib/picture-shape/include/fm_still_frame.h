#ifndef FM_STILL_FRAME_H
#define FM_STILL_FRAME_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint64_t plane, second_plane;
    uint32_t bytes, width_bytes, height, stride, flags;
    uint32_t primary_selector, secondary_selector;
    /* The job context's word at heif_output_offset (1 selects the HEIF encode).
     * Only the still-pass call ring records it. */
    uint32_t heif_output;
} FM_StillXP5Frame;

/* The format decoder checks bits 16..23 and 0..11. Stock may set
 * independent usage flags on a preview copy of the same format. */
static inline bool FM_StillXP5Packed422(uint32_t flags)
{
    return ((flags >> 16) & 255) == 0x10 && (flags & 0xfff) == 0x402;
}

/* Descriptor arithmetic only. Callers that edit primary pixels must also
 * qualify their own allocation and establish cache ownership. */
static inline bool FM_StillXP5Subview(const FM_StillXP5Frame *frame, uint32_t x, uint32_t y,
                                      uint32_t w, uint32_t h, FM_StillXP5Frame *out)
{
    if (frame->primary_selector || frame->secondary_selector || frame->second_plane ||
        !frame->plane || frame->plane > UINT32_MAX - frame->bytes ||
        !FM_StillXP5Packed422(frame->flags) || (frame->width_bytes & 3) ||
        frame->stride < frame->width_bytes)
        return false;
    const uint32_t width = frame->width_bytes / 2, height = frame->height;
    if ((frame->plane & 63) || (frame->stride & 127) || (uint64_t)frame->stride * height > frame->bytes ||
        !w || (w & 1) || (x & 63) || (y & 1) ||
        !h || (h & 7) || w > width || h > height ||
        x > width - w || y > height - h)
        return false;

    /* Qualify the parent once. The view starts partway along its first
     * row, so the final row only needs the active bytes at that offset. */
    uint32_t offset = y * frame->stride + x * 2;
    FM_StillXP5Frame view = *frame;
    view.plane += offset;
    view.bytes -= offset;
    view.width_bytes = w * 2;
    view.height = h;
    *out = view;
    return true;
}
#endif
