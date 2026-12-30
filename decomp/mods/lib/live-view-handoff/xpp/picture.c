/* Where the picture lies in a completed live-view slot. See FM_XppLiveView_picture. Interrupt context. */
#pragma GCC target("general-regs-only")   /* no NEON/VFP registers in the interrupt */
#include "../include/xpp_live_view_handoff.h"

enum { LCD_WIDTH = 720, EVF_WIDTH = 1024, MIN_ROWS = 16, LINE = 64 };

int FM_XppLiveView_picture(const struct FM_XppLiveViewFrame *frame, struct FM_XppLiveViewPicture *picture)
{
    unsigned int width = frame->kind, rows = frame->extent & ~1u;
    unsigned int top = frame->horizontal & 0xffffu, bottom = frame->horizontal >> 16;
    unsigned int left = frame->vertical & 0xffffu, right = frame->vertical >> 16;

    if ((width != LCD_WIDTH && width != EVF_WIDTH) || rows < MIN_ROWS || rows > width * 3u / 4u) return 0;
    if (frame->stride != width || frame->offset) return 0;
    if ((frame->address & (LINE - 1u)) || frame->address < 0x03000000u ||
        frame->address > 0x20000000u - width * rows * 2u) return 0;   /* cached bank 0 */
    if (top + bottom > frame->width / 2u || left + right > frame->height / 2u) return 0;

    if (frame->width == frame->extent) {                /* the slot fills the window: the crop hides rows of it */
        picture->top = top;
        picture->bottom = frame->extent - bottom < rows ? frame->extent - bottom : rows;
    } else if (frame->extent + top + bottom == frame->width) {   /* the slot is the visible part */
        picture->top = 0;
        picture->bottom = rows;
    } else {
        return 0;
    }
    if (frame->height == width) {
        picture->left = (left + 1u) & ~1u;
        picture->right = (width - right) & ~1u;
    } else if (width + left + right == frame->height) {
        picture->left = 0;
        picture->right = width;
    } else {
        return 0;
    }
    picture->slot_width = width;
    picture->slot_rows = rows;
    return 1;
}
