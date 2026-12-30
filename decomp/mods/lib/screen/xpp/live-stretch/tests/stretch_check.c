/* Every anamorphic factor over the two stock video layouts: the whole field of view at the stock
 * width, shortened by the factor and centered, and the layouts that keep stock's scale. */
#define XPP_LIVE_VIDEO_SCALE_RETURN 0x1234u
#include "../live_stretch.c"
#include <assert.h>

volatile unsigned char ui_mode = 3;
unsigned int FM_Screen_liveStretch(void) { return 100; }
int lv_display_scale_explicit(unsigned int handle, const struct video_scale_explicit *scale)
{ (void)handle; (void)scale; return 0; }

int main(void)
{
    static const unsigned int factors[] = {125, 133, 150, 160, 180, 200};
    static const struct video_scale layouts[] = {
        {0, 0, 720, 480, 720, 480, 720, 0, 128},
        {0, 43, 1024, 682, 1024, 682, 1024, 0, 128},
    };
    struct video_scale_explicit scale;
    for (unsigned int l = 0; l < 2; ++l) {
        const struct video_scale *stock = &layouts[l];
        for (unsigned int i = 0; i < sizeof factors / sizeof *factors; ++i) {
            const unsigned int height = (stock->source_height * 100u + factors[i] / 2) / factors[i];
            assert(stretched(stock, factors[i], &scale));
            assert(scale.source_width == stock->source_width && scale.source_height == stock->source_height);
            assert(scale.output_x == 0 && scale.output_y == stock->y + (stock->source_height - height) / 2);
            assert(scale.step_x == 4096 && scale.step_y == stock->source_height * 4096u / height);
            assert(((height - 1) * scale.step_y >> 12) < stock->source_height);
            assert(scale.phase_y < 256 && !scale.source_x && !scale.source_y);
        }
        assert(!stretched(stock, 100, &scale) && !stretched(stock, 201, &scale));
    }
    struct video_scale other = layouts[0];
    other.output_height = 400; assert(!stretched(&other, 133, &scale));
    other = layouts[0]; other.y = 1; assert(!stretched(&other, 133, &scale));
    other = layouts[0]; other.opacity = 64; assert(!stretched(&other, 133, &scale));
    unsigned int args[] = {0, 0, 0};
    assert(!FM_ScreenXpp_stretchLive(args + 1));
    return 0;
}
