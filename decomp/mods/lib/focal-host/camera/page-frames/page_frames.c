/* The frames part of a generation without a renderer of its own: the frames
 * provider the first page brings (struct FM_FocalFrames). */
#include "../../include/target/fm_focal_host_provider.h"

static const struct FM_FocalFrames *frames;
/* Before a page attached there is a closed display with nothing on it. */
#define CALL(member, ...) frames->member(frames->context, ##__VA_ARGS__)

int FM_FocalFrames_admit(const struct FM_FocalPage *page)
{
    const struct FM_FocalFrames *brought = page->frames;
    if (!brought) return frames ? 0 : FM_FOCAL_ERROR_INVALID_CONFIG;
    if (frames) return brought == frames ? 0 : FM_FOCAL_ERROR_INVALID_CONFIG;
    if (!brought->state || !brought->hidden || !brought->released || !brought->requestFrame ||
        !brought->storage || !brought->open || !brought->drawn || !brought->reset ||
        !brought->assets_arrived || !brought->layout_begin || !brought->layout_end)
        return FM_FOCAL_ERROR_INVALID_CONFIG;
    frames = brought;
    return 0;
}

enum FM_FocalDisplayState FM_FocalFrames_state(void)
{
    return frames ? CALL(state) : FM_FOCAL_DISPLAY_CLOSED;
}
int FM_FocalFrames_hidden(void) { return !frames || CALL(hidden); }
int FM_FocalFrames_released(void) { return !frames || CALL(released); }
unsigned int FM_FocalFrames_drawn(void) { return frames ? CALL(drawn) : 0u; }
void FM_FocalFrames_requestFrame(void) { if (frames) CALL(requestFrame); }
void FM_FocalFrames_invalidate(void) { if (frames && frames->invalidate) CALL(invalidate); }
void FM_FocalFrames_closing(void) { if (frames && frames->closing) CALL(closing); }

struct FM_GLDisplay *FM_FocalFrames_glDisplay(void) { return 0; }
int FM_FocalFrames_show(void) { return frames->show ? CALL(show) : 0; }
void FM_FocalFrames_hide(void) { if (frames->hide) CALL(hide); }
void FM_FocalFrames_close(void) { if (frames->close) CALL(close); }

int FM_FocalFrames_presentationTime(unsigned int periods_ahead, unsigned int *now)
{
    if (!frames->presentationTime) return 0;
    *now = CALL(presentationTime, periods_ahead);
    return 1;
}
void FM_FocalFrames_present(void) { if (frames->present) CALL(present); }
int FM_FocalFrames_error(void) { return frames->error ? CALL(error) : FM_FOCAL_ERROR_FAILED; }
int FM_FocalFrames_storage(unsigned int *width, unsigned int *height,
                           struct Focal_LayerLayoutHooks *hooks)
{
    return CALL(storage, width, height, hooks);
}
int FM_FocalFrames_releaseStorage(void) { return frames->release_storage ? CALL(release_storage) : 0; }
int FM_FocalFrames_open(void) { return CALL(open); }
void FM_FocalFrames_reset(void) { CALL(reset); }
int FM_FocalFrames_assetsArrived(void) { return CALL(assets_arrived); }
int FM_FocalFrames_layoutBegin(void) { return CALL(layout_begin); }
int FM_FocalFrames_layoutEnd(const struct FM_FocalLayout *layout) { return CALL(layout_end, layout); }
int FM_FocalFrames_animating(void) { return frames->animating && CALL(animating); }
void FM_FocalFrames_setScreenSize(unsigned int width, unsigned int height)
{
    if (frames->setScreenSize) CALL(setScreenSize, width, height);
}
int FM_FocalFrames_still(void) { return frames->still_frames; }
unsigned int FM_FocalFrames_bytes(enum FM_FocalBuffer buffer) { (void)buffer; return 0; }
