/* What MATTE says at every start of the X-T4: who answers for the border, and how large its files get. The second does not
 * depend on any setting: files that were saved with a border around the photograph are on the card whatever is chosen now. */
#include <assert.h>
#include <stdio.h>
#include "../../lib/picture-shape/xp4/scaled-canvas/include/target/fm_picture_canvas_facts.h"
#include "../scaled.c"

int feature_hidden;
static unsigned int shown, enrolled;
static uint32_t shown_width, shown_height;
static FM_PictureBorderAsked answers;

void FM_PlaybackLargePhoto_show(uint32_t width, uint32_t height)
{
    ++shown;
    shown_width = width;
    shown_height = height;
}
void FM_PictureShape_setBorder(FM_PictureBorderAsked asked)
{
    ++enrolled;
    answers = asked;
}

int main(void)
{
    static const int borders[] = {0, MATTE_BORDER_PERCENT + 1, MATTE_BORDER_5_PERCENT, MATTE_BORDER_25_PERCENT, MATTE_BORDER_64_PX};
    static const int shares[] = {-1, 1, 5, 25, -1};
    unsigned int starts = 0;
    for (int set = 0; set < 2 * 2 * 2 * 3 * 5 * 3; ++set) {
        const int size = set / 24 % 5, on = set & 1;
        struct FM_PictureBorder border = {0};
        Matte_enabled = on;
        Matte_shrinkSetting = set >> 1 & 1;
        feature_hidden = set >> 2 & 1;
        Matte_colorSetting = set / 8 % 3;
        Matte_borderSetting = borders[size];
        Matte_ratioKind = set / 120;
        Matte_ratioWidth = Matte_ratioHeight = Matte_ratioKind == MATTE_RATIO_FIXED;
        shown_width = shown_height = 0;
        FM_Event_dispatchState(__start_fm_ev_FM_BootSettings, __stop_fm_ev_FM_BootSettings);
        ++starts;
        assert(shown == starts && shown_width == 7200 && shown_height == 4800);
        assert(enrolled == starts && answers);
        assert(answers(&border) == (on && !feature_hidden && shares[size] > 0));
        if (on && !feature_hidden && shares[size] > 0)
            assert((int)border.percent == shares[size] && border.around == !Matte_shrinkSetting);
    }
    puts("ok");
    return 0;
}
