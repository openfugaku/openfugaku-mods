/* A feature's counter and notice on the shooting display (../../include/
 * fm_stock_display_notes.h), drawn by a screen overlay on the overlay task. */
#include "x70mod.h"
#include "api.h"
#include "x70_menu.h"
#include "x70_osd_image.h"
#include "x70_screen_overlay.h"
#include "x70_spare_memory.h"
#include "display_notes_assets.h"
#include "../../include/fm_stock_display_notes.h"

/* 720x480 LCD pixels. The counter sits below the stock top row (frames
 * left, size and quality, battery at x 682..712, y 15..42) and left of the
 * right-hand icon column (x >= 678), so it never covers stock symbols. */
enum {
    SCREEN_WIDTH = 720, GLYPH_HEIGHT = 21, PAD = 6,
    COUNTER_RIGHT = 664, COUNTER_TOP = 52, NOTICE_TOP = 96,
    REDRAW = 2,
};

static void (*reader)(struct FM_StockDisplayNotes *);

/* The font tinted into spare memory, held while there is something to show. */
static struct x70mod_image font;

FM_MEMORY_PLAN(font_plan, "stock-display/notes-font", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "display-notes",
               FM_PLAN_DEVICE, 4 * DISPLAY_NOTES_COV_FONT_SIZE, 16, 1);

static const struct x70mod_image *held_font(void)
{
    unsigned char *pixels;
    if (font.pixels == 0 && (pixels = FM_PLAN_RESERVE(font_plan, 4 * DISPLAY_NOTES_COV_FONT_SIZE)) != 0) {
        if (x70_osd_tint(pixels, display_notes_cov_font_lz4, DISPLAY_NOTES_COV_FONT_LZ4, DISPLAY_NOTES_COV_FONT_SIZE,
                         DISPLAY_NOTES_FONT_RGB)) {
            x70_spare_memory_release(pixels);
            return 0;
        }
        font = display_notes_assets[DISPLAY_NOTES_FONT];
        font.pixels = pixels;
    }
    return font.pixels ? &font : 0;
}

static void release_font(void)
{
    if (font.pixels)
        x70_spare_memory_release((void *)font.pixels);
    font.pixels = 0;
}

static int text_width(const char *text)
{
    return x70_osd_text_width(display_notes_glyphs, DISPLAY_NOTES_GLYPH_COUNT, text);
}

/* Text at (x, y) on a dark plate. The plate asset is one solid row, and stock
 * draws a kind-2 image at its source width: a plate wider than the row is
 * stretched (drawn size), never read past the end of the row. That read the
 * glyph sheet stored after it and striped every notice and the counter. */
static void plate_text(int x, int y, const char *text)
{
    const struct x70mod_image *plate = &display_notes_assets[DISPLAY_NOTES_PLATE];
    int width = text_width(text) + 2 * PAD;
    x70_osd_image_scaled(x - PAD, y - PAD / 2, plate->pixels, plate->width, 1, plate->stride,
                         (unsigned int)width, GLYPH_HEIGHT + PAD);
    x70_osd_text(x, y, held_font(), display_notes_glyphs, DISPLAY_NOTES_GLYPH_COUNT, text);
}

static void draw(void)
{
    struct FM_StockDisplayNotes notes = {{0}, false, {0}};
    reader(&notes);
    if (!notes.counter[0] && !notes.notice[0]) {
        release_font();
        return;
    }
    if (!x70_menu_rec_without_active_menu())
        return;
    if (notes.counter[0])
        plate_text(COUNTER_RIGHT - text_width(notes.counter), COUNTER_TOP, notes.counter);
    if (notes.notice[0])
        plate_text((SCREEN_WIDTH - text_width(notes.notice)) / 2, NOTICE_TOP, notes.notice);
}

int FM_StockDisplay_showNotes(void (*read)(struct FM_StockDisplayNotes *out))
{
    if (!read || reader) return -22;
    reader = read;
    __sync_synchronize();
    return x70_screen_overlay_register(draw);
}

static void redraw(void) { playback_post_event_41e9(REDRAW); }
void FM_StockDisplay_notesChanged(void) { (void)x70_menu_post(redraw); }
