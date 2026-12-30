#include <assert.h>
#include <string.h>

#include "record.h"
#include "scenes.h"

int main(void)
{
    /* Every width a 640-unit screen can ask for ends within half a space of the
     * box, and small ones are exact. */
    for (int width = 3; width <= 640; ++width) {
        const struct FM_StockScreensXp5_Run run = FM_StockScreensXp5_run(width);
        const int got = run.spaces * (run.font_width / 2 + 2), miss = got > width ? got - width : width - got;
        assert(run.spaces >= 1 && run.spaces <= FM_STOCK_SCREENS_XP5_SPACES && run.font_width > 0);
        assert(width < 20 ? miss == 0 : miss <= 4);
    }

    struct FM_StockScreensXp5_Record record;
    memset(&record, 0xff, sizeof record);
    FM_StockScreensXp5_record(&record, -5, 60, "A", 26, 40);
    assert(record.x == -5 && record.y == 60 && record.kind == 0x11 && record.layer == 1);
    assert(record.font_width == 26 && record.font_height == 40 && record.line_height == 40);
    assert(record.resource == 0 && record.text_alpha == 0 && record.back_alpha == 0 && record.angle == 0 && record.unused_5c[2] == 0);

    memset(&record, 0xff, sizeof record);
    FM_StockScreensXp5_labelRecord(&record, 787, 488, "3", 14, 30);
    assert(record.x == 787 && record.y == 488 && record.kind == 0 && record.layer == 1);
    assert(record.scale_x == 100 && record.scale_y == 100 && record.outline_alpha == 80);
    assert(record.outline_red == 0 && record.back_alpha == 0 && record.font_width == 0);
    FM_StockScreensXp5_labelRecord(&record, 0, 0, "3", 22, 48);
    assert(record.scale_x == 160 && record.scale_y == 160 && record.width == 22);

    /* Turned: the cell's center stays put, so a 14 by 30 cell with its left edge at 741
     * and its lower end at 91 covers 741 to 771 and 77 to 91. */
    FM_StockScreensXp5_labelRecord(&record, 741, 91, "3", 14, 30);
    assert(record.angle == 0);
    FM_StockScreensXp5_turn(&record, 741, 91, 14, 30);
    assert(record.angle == 270 && record.x == 749 && record.y == 69);
    assert(record.x + 14 / 2 == (741 + 771) / 2 && record.y + 30 / 2 == (77 + 91) / 2);
    assert(record.kind == 0 && record.scale_x == 100 && record.outline_alpha == 80 && record.unused_5a == 0);

    /* Every upright shooting screen comes as a rear screen and a viewfinder id;
     * still ones come turned too. No id with the readouts off or after a shot has a
     * name. */
    int movie = 0, still = 0, turned = 0;
    for (int scene = 0; scene <= 0xffff; ++scene) {
        const int name = FM_StockScreensXp5_shooting((uint16_t)scene);
        movie += name == FM_STOCK_SCREEN_SHOOTING_MOVIE;
        still += name == FM_STOCK_SCREEN_SHOOTING_STILL;
        if (FM_StockScreensXp5_turned((uint16_t)scene)) {
            /* Stock numbers a turned screen right after its upright one. */
            assert(name == FM_STOCK_SCREEN_SHOOTING_STILL);
            assert(FM_StockScreensXp5_shooting((uint16_t)(scene - 1)) == name && !FM_StockScreensXp5_turned((uint16_t)(scene - 1)));
            ++turned;
        }
    }
    assert(movie == 10 && still == 20 && turned == 10);
    static const uint16_t unnamed[] = {0x03, 0x04, 0x31, 0x34, 0x3a, 0x3b, 0x3c, 0x3d, 0x64, 0xd0, 0xd2, 0xe6, 0x207};
    for (size_t i = 0; i < sizeof unnamed / sizeof unnamed[0]; ++i)
        assert(FM_StockScreensXp5_shooting(unnamed[i]) == 0);
    int standby = 0;
    for (int scene = 0; scene <= 0xffff; ++scene)
        if (FM_StockScreensXp5_stillStandby((uint16_t)scene)) {
            assert(FM_StockScreensXp5_shooting((uint16_t)scene) == FM_STOCK_SCREEN_SHOOTING_STILL);
            assert(!FM_StockScreensXp5_turned((uint16_t)scene));
            ++standby;
        }
    assert(standby == 2);
    return 0;
}
