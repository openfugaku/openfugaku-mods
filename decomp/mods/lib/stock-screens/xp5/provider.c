/* X-Processor 5 stock screens (NOTES.md). Stock's display task runs the current
 * screen's draw callback and its own overlays, then takes a lock through
 * uilib_present_lock to turn the queued records into a picture. That function has
 * no other caller, so its lock call is the last point where more records join the
 * same picture. It is in the main image, not in the overlay that draws. */
#include "api.h"
#include "fm_event.h"
#include "fm_hook.h"
#include "../include/fm_stock_screens.h"
#include "record.h"
#include "scenes.h"

enum { SCREEN_BATTERY_CHECK = 0x207, FRAME_MODE_REC = 3, TAG_PIXELS = -1, REDRAW_CURRENT = 2 };

FM_EVENT_DEFINE(FM_StockScreenDrawn)

static void ink(struct FM_StockScreensXp5_Record *record, uint32_t rgb)
{
    record->text_alpha = 100;
    record->text_red = (uint8_t)(rgb >> 16);
    record->text_green = (uint8_t)(rgb >> 8);
    record->text_blue = (uint8_t)rgb;
}

void FM_StockScreens_text(int x, int y, const char *text, int cellWidth, int cellHeight, uint32_t rgb)
{
    struct FM_StockScreensXp5_Record record;
    FM_StockScreensXp5_record(&record, x, y, text, cellWidth, cellHeight);
    ink(&record, rgb);
    uilib_draw_widget(&record);
}

void FM_StockScreens_textTurned(int x, int y, const char *text, int cellWidth, int cellHeight, uint32_t rgb)
{
    int length = 0;
    while (text[length])
        ++length;
    struct FM_StockScreensXp5_Record record;
    FM_StockScreensXp5_record(&record, x, y, text, cellWidth, cellHeight);
    FM_StockScreensXp5_turn(&record, x, y, length * (cellWidth / 2 + 2), cellHeight);
    ink(&record, rgb);
    uilib_draw_widget(&record);
}

void FM_StockScreens_box(int x, int y, int width, int height, uint32_t rgb)
{
    static const char spaces[FM_STOCK_SCREENS_XP5_SPACES + 1] = "                                                  ";
    if (width < 3 || height <= 0)
        return;
    const struct FM_StockScreensXp5_Run run = FM_StockScreensXp5_run(width);
    for (int done = 0; done < height; done += FM_STOCK_SCREENS_XP5_RUN_HEIGHT) {
        const int left = height - done;
        struct FM_StockScreensXp5_Record record;
        FM_StockScreensXp5_record(&record, x, y + done, spaces + FM_STOCK_SCREENS_XP5_SPACES - run.spaces,
                                  run.font_width,
                                  left > FM_STOCK_SCREENS_XP5_RUN_HEIGHT ? FM_STOCK_SCREENS_XP5_RUN_HEIGHT : left);
        record.back_alpha = 100;
        record.back_red = (uint8_t)(rgb >> 16);
        record.back_green = (uint8_t)(rgb >> 8);
        record.back_blue = (uint8_t)rgb;
        uilib_draw_widget(&record);
    }
}

void FM_StockScreens_label(int x, int y, const char *text, int cellWidth, int cellHeight, uint32_t rgb)
{
    for (; *text; ++text, x += cellWidth) {
        const char character[2] = {*text, 0}; /* the draw copies it */
        struct FM_StockScreensXp5_Record record;
        FM_StockScreensXp5_labelRecord(&record, x, y, character, cellWidth, cellHeight);
        ink(&record, rgb);
        uilib_draw_widget(&record);
    }
}

void FM_StockScreens_labelTurned(int x, int y, const char *text, int cellWidth, int cellHeight, uint32_t rgb)
{
    for (; *text; ++text, y -= cellWidth) {
        const char character[2] = {*text, 0}; /* the draw copies it */
        struct FM_StockScreensXp5_Record record;
        FM_StockScreensXp5_labelRecord(&record, x, y, character, cellWidth, cellHeight);
        FM_StockScreensXp5_turn(&record, x, y, cellWidth, cellHeight);
        ink(&record, rgb);
        uilib_draw_widget(&record);
    }
}

/* The shooting screen that is up, or 0: another screen, a menu over it, or an
 * external display, whose size stock does not use for shooting. */
static int shooting(uint16_t scene)
{
    if (uilib_text_ready != 1 || ui_frame_mode != FRAME_MODE_REC || fuji_native_menu_active() != 0)
        return 0;
    return FM_StockScreensXp5_shooting(scene);
}

int FM_StockScreens_stillStandby(void)
{
    const uint16_t scene = movie_shutter_scene;
    return shooting(scene) && FM_StockScreensXp5_stillStandby(scene);
}

void FM_StockScreens_redrawShooting(void)
{
    if (shooting(movie_shutter_scene))
        uilib_request_redraw(REDRAW_CURRENT);
}

static void drawn(void)
{
    const uint16_t scene = movie_shutter_scene;
    const int name = shooting(scene);
    if (name) {
        const struct FM_StockScreenDrawn event = {
            (enum FM_StockScreen)name, uilib_screen_width, uilib_screen_height, FM_StockScreensXp5_turned(scene),
        };
        if (event.width != 900 && event.width != 1600)
            return;
        uilib_set_tag(TAG_PIXELS); /* records keep their numbers as pixels */
        FM_StockScreenDrawn_emit(&event);
        uilib_clear_tag();
    } else if (movie_shutter_scene == SCREEN_BATTERY_CHECK && uilib_text_ready == 1 && fuji_native_menu_active() == 1) {
        const struct FM_StockScreenDrawn event = {
            FM_STOCK_SCREEN_BATTERY_AGE, uilib_layout_width, uilib_layout_height, 0,
        };
        if (event.width && event.height)
            FM_StockScreenDrawn_emit(&event);
    }
}

static int present_lock(unsigned lock, int wait)
{
    drawn();
    return fc_graphics_lock(lock, wait);
}
FM_HOOK_CALL(uilib_present_lock, fc_graphics_lock, 1, present_lock);
