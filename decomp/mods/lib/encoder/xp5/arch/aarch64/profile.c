#include "api.h"
#include "x70mod.h"
#include "fm_event.h"
#include "../../../include/fm_still_jpeg.h"
#include "fm_still_quality.h"
#include "encoder_xp5_target.generated.h"

FM_EVENT_DEFINE(FM_StillJpegFine);

/* Only the same ThreadX task can reach the stock profile call during
 * its lease. All other requests continue using the incoming dimensions. */
static void *window_owner;
static unsigned int original_width, original_height, cropped_width, cropped_height;

bool FM_StillJpeg_beginWindow(unsigned int width, unsigned int height,
                              unsigned int saved_width, unsigned int saved_height)
{
    if (!saved_width || !saved_height || saved_width > width || saved_height > height ||
        (saved_width == width && saved_height == height))
        return false;
    void *task = tx_thread_identify();
    void *empty = NULL;
    if (!task || !__atomic_compare_exchange_n(&window_owner, &empty, task, false,
                                              __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
        return false;
    original_width = width;
    original_height = height;
    cropped_width = saved_width;
    cropped_height = saved_height;
    return true;
}

void FM_StillJpeg_endWindow(void)
{
    __atomic_store_n(&window_owner, NULL, __ATOMIC_RELEASE);
}

/* The encoder publishes one limits pointer in its single job descriptor.
 * Lend it a row with the same lifetime. Never edit the shared stock tables. */
static struct FM_StillQualityLimits fine_limits;
_Static_assert(sizeof fine_limits == 20, "JPEG limits row");

static int select_profile(int kind, unsigned width, unsigned height, int format, int slot,
                          int arg5, struct FM_StillQualityLimits **limits, void *state, void *out)
{
    void *task = __atomic_load_n(&window_owner, __ATOMIC_ACQUIRE);
    if (task && format == 1 && task == tx_thread_identify() &&
        width == cropped_width && height == cropped_height) {
        width = original_width;
        height = original_height;
    }
    int result = jpeg_profile_select(kind, width, height, format, slot, arg5, limits, state, out);
    if (!result && limits && format == 1 && slot == ENCODER_XP5_JPEG_FINE_SLOT) {
        bool enabled = false;
        FM_StillJpegFine_emit(&(struct FM_StillJpegFine){&enabled});
        if (enabled && FM_StillQuality_fine(*limits, &fine_limits))
            *limits = &fine_limits;
    }
    return result;
}
FM_HOOK_CALL(still_jpeg_encode_start, jpeg_profile_select, 1, select_profile);
