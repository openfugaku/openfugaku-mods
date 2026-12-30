#include "../../include/target/fm_screen_live_stretch_provider.h"
#include "fm_hook.h"

#include <stdint.h>
#pragma GCC target("general-regs-only")

/* The simple and explicit forms of the native video scaler packet.
 * The explicit form lets output placement and source sampling start at
 * different rows. Field evidence is in README.md. */
struct video_scale {
    uint16_t x, y;
    uint16_t source_width, source_height;
    uint16_t output_width, output_height;
    uint16_t width_limit;
    uint8_t mode, opacity;
};

struct video_scale_explicit {
    uint32_t source_width, source_height;
    uint32_t extra_source_width;
    uint32_t output_x, output_y;
    uint32_t step_x, step_y;
    uint32_t phase_x, phase_y;
    uint32_t source_x, source_y;
    uint32_t final_step_x, final_step_y;
};

extern volatile unsigned char ui_mode;
extern int lv_display_scale_explicit(unsigned int handle,
                                     const struct video_scale_explicit *scale);

/* Whether the corrected picture replaces the stock scale, and the packet that shows it. */
static int stretched(const struct video_scale *stock, unsigned int ratio,
                     struct video_scale_explicit *scale)
{
    enum { UNITY = 4096 };
    if (ratio <= 100 || ratio > 200 || stock->mode != 0 || stock->opacity != 128 || stock->x != 0 ||
        stock->source_width != stock->output_width ||
        stock->source_height != stock->output_height ||
        stock->width_limit != stock->source_width ||
        !((stock->source_width == 720 && stock->source_height == 480 && stock->y == 0) ||
          (stock->source_width == 1024 && stock->source_height == 682 && stock->y == 43)))
        return 0;

    /* Fit the corrected picture to the stock width. Compressing only the
     * height preserves the whole field of view and centers the letterbox
     * within the stock video rectangle, including the EVF's native margin. */
    unsigned int height = stock->source_height;
    unsigned int output_height = (height * 100 + ratio / 2) / ratio;
    unsigned int step_y = height * UNITY / output_height;
    /* Same phase law as the simple native scaler's vertical reduction. */
    unsigned int phase_y = ((height - 1) * UNITY - (output_height - 1) * step_y) >> 5;
    *scale = (struct video_scale_explicit){
        .source_width = stock->source_width,
        .source_height = height,
        .output_y = stock->y + (height - output_height) / 2,
        .step_x = UNITY,
        .step_y = step_y,
        .phase_y = phase_y & 255,
        .final_step_x = UNITY,
        .final_step_y = UNITY,
    };
    return 1;
}

int FM_ScreenXpp_stretchLive(unsigned int *args)
{
    enum { REC = 3 };
    struct video_scale_explicit scale;
    if (ui_mode != REC || args[-1] != XPP_LIVE_VIDEO_SCALE_RETURN ||
        !stretched((const struct video_scale *)(uintptr_t)args[1], FM_Screen_liveStretch(), &scale))
        return 0;
    args[0] = lv_display_scale_explicit(args[0], &scale);
    return 1;
}

FM_HOOK_ENTRY_ARGS(lv_display_scale, FM_ScreenXpp_stretchLive);
