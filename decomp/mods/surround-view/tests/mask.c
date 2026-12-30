#include <assert.h>
#include "mask.h"
#include "fm_capture_formats.h"

int main(void)
{
    struct FM_SurroundMask m;
    struct FM_CaptureFormatsGeometry saved = {.zoom = 100};
    struct osd_rle_span spans[2];
    const unsigned int zoom[] = {100, 125, 140, 160, 200};
    const unsigned int colors[] = {255, 128, 0xffffffd0u};
    assert(!FM_Surround_plan(&m, 960, 640, FM_SURROUND_AUTO_ASPECT + 1, 100, FM_SURROUND_BLACK, &saved));
    for (unsigned int z = 0; z < 5; ++z)
        for (unsigned int ratio = 0; ratio <= FM_CAPTURE_CUSTOM; ++ratio)
            for (unsigned int style = 0; style < 3; ++style) {
                int active = FM_Surround_plan(&m, 960, 720, ratio, zoom[z], style, &saved);
                assert(active == (ratio || z ? 1 : 0));
                if (!active) continue;
                unsigned int painted = 0;
                for (unsigned int y = 0; y < 720; ++y) {
                    unsigned int n = FM_Surround_row(&m, y, spans);
                    assert(n <= 2);
                    if (y < 40 || y >= 680) assert(!n);
                    for (unsigned int i = 0; i < n; ++i) {
                        assert(spans[i].color == colors[style]);
                        assert(spans[i].x0 < spans[i].x1 && spans[i].x1 <= 960);
                        if (i) assert(spans[i-1].x1 <= spans[i].x0);
                        painted += spans[i].x1 - spans[i].x0;
                    }
                }
                if (style != FM_SURROUND_LINE)
                    assert(painted == 960 * 640 - m.picture.width * m.picture.height);
                else {
                    unsigned int rows = m.picture.height < 640 ? 4 : 0;
                    unsigned int cols = m.picture.width < 960 ? 4 : 0;
                    assert(painted == 960 * rows + (640 - rows) * cols);
                }
            }
    assert(FM_Surround_plan(&m, 960, 640, 0, 200, FM_SURROUND_DIM, &saved));
    assert(FM_Surround_row(&m, 160, spans) == 2);
    assert(spans[0].x1 == 240 && spans[1].x0 == 720);
    FM_CaptureFormats_custom((unsigned short[2]){250, 100});
    assert(FM_Surround_plan(&m, 960, 640, FM_CAPTURE_CUSTOM, 100, FM_SURROUND_DIM, &saved));
    assert(m.picture.top == 128 && m.picture.height == 384);
    assert(!FM_Surround_plan(&m, 960, 640, FM_SURROUND_AUTO_ASPECT, 0, FM_SURROUND_DIM, &saved));
    saved = (struct FM_CaptureFormatsGeometry){.aspect_width = 250, .aspect_height = 100, .zoom = 200};
    assert(FM_Surround_plan(&m, 960, 640, FM_SURROUND_AUTO_ASPECT, 0, FM_SURROUND_DIM, &saved));
    assert(m.picture.width == 480 && m.picture.height == 192);
    assert(FM_Surround_plan(&m, 960, 640, 0, 0, FM_SURROUND_DIM, &saved));
    assert(m.picture.width == 480 && m.picture.height == 320);
    assert(FM_Surround_plan(&m, 960, 640, FM_SURROUND_AUTO_ASPECT, 100, FM_SURROUND_DIM, &saved));
    assert(m.picture.width == 960 && m.picture.height == 384);
    return 0;
}
