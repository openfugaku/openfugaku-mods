/* The menu footer hints of an X-Processor 4 body, from the parts stock draws.
 *
 * The UILIB draws a screen through uilib_screen_draw(screen, event), and each pass draws every part
 * of the screen again through uilib_part_draw(part) (target symbols; emulated X-T4 2.12: the I.Q.
 * menu page and the FILM SIMULATION chooser redraw all their parts about twice a second and on
 * every key, and no part was drawn outside a screen pass). A part record holds its x and y at
 * +0x10 and +0x12, the offset of its group at +0x14 and +0x16 and its width and height at +0x18
 * and +0x1a, in a 640x480 layout the rear screen shows stretched (720x480 on the X-T3, 900x600 on
 * the X-T4). A text part of zero width and height is sized by its string.
 *
 * The parts in the help bar are what a screen overlay must keep clear of: rows HELP_BAR_TOP to the
 * bottom, below the last menu row (404..436). The menu page draws BACK EXIT there (an icon at x 460
 * and text at 520), the chooser on a film with options (ACROS) its hint bar from x 90 to 446, and
 * the chooser's film list its cells at x 460..560 when they reach that far down. A part that
 * covers the whole help bar from above (the page background, the side panels) is not counted. A
 * text part of zero size is taken to reach the right edge, since its string's width is not known
 * here. After each pass the columns its parts covered in the help bar become the reported hints;
 * a pass that drew none there reports no hint, and a pass that drew no part at all keeps the last. */
#include "x70mod.h"
#include "fm_hook.h"
#include "x70_menu.h"
#include "x70_osd_frame.h"

enum {
    LAYOUT_WIDTH = 640,
    LAYOUT_HEIGHT = 480,
    HELP_BAR_TOP = 436,
    BAND_KNOWN = 1u << 31,      /* a pass drew help-bar parts; columns in bits 0..14 and 16..30 */
};

/* A UILIB part record, as far as the help bar needs it. */
struct uilib_part {
    unsigned char before[0x10];
    short x, y;
    short group_x, group_y;
    unsigned short width, height;
};

/* The pass being drawn: its depth (nested draws belong to the outermost), the parts it drew and the
 * help-bar columns they covered. Only the UI task draws screens. */
static unsigned int pass_depth, pass_parts;
static int pass_left, pass_right;
/* The columns of the latest pass that drew parts, BAND_KNOWN | right << 16 | left, or 0 for no
 * hint; one word, so the painters read a whole pass. */
volatile unsigned int menu_footer_hint_band;

/* One part uilib_part_draw is about to draw. */
void FM_MenuFooter_partDrawn(const struct uilib_part *part)
{
    int left, right, top, bottom;
    if (!pass_depth) return;
    pass_parts++;
    /* An icon or fill of zero width or height draws nothing. */
    if (!part->width != !part->height) return;
    left = (short)(part->x + part->group_x);
    top = (short)(part->y + part->group_y);
    bottom = top + part->height;
    if (top >= LAYOUT_HEIGHT || (part->height ? bottom <= HELP_BAR_TOP : top < HELP_BAR_TOP)) return;
    if (top <= HELP_BAR_TOP && bottom >= LAYOUT_HEIGHT) return;
    right = part->width ? left + part->width : LAYOUT_WIDTH;
    if (left < 0) left = 0;
    if (right > LAYOUT_WIDTH) right = LAYOUT_WIDTH;
    if (right <= left) return;
    if (pass_right <= pass_left) {
        pass_left = left;
        pass_right = right;
        return;
    }
    if (left < pass_left) pass_left = left;
    if (right > pass_right) pass_right = right;
}
void FM_MenuFooter_observePart(unsigned int record, unsigned int r1, unsigned int r2, unsigned int r3)
{
    (void)r1; (void)r2; (void)r3;
    FM_MenuFooter_partDrawn((const struct uilib_part *)record);
}
/* This hook owns the part draw's entry, as lib/menu owns osd_line_object_draw's on the X-Processor Pro:
 * after the observation the part goes down lib/stock-display's filter chain when a mod links it
 * (lib/stock-display xp4, whose last filter replays both displaced words), else to the stock body. */
FM_ARM32_LONG_ENTRY_ARGS_OBSERVER_CHAIN(uilib_part_draw, FM_MenuFooter_observePart, FM_STOCK_WORD(uilib_part_draw),
                                        FM_StockDisplay_draw);

void FM_MenuFooter_drawScreen_stock(void);
/* The UILIB screen of the pass being drawn, 0 outside a pass: a stock-display filter that matches
 * a part by screen reads it (hud-layout), as X-Processor Pro filters read stock's osd_current_screen. */
volatile unsigned int xp4_menu_drawn_screen;

int FM_MenuFooter_drawScreen(unsigned int *args)
{
    unsigned int outer = xp4_menu_drawn_screen;
    xp4_menu_drawn_screen = args[0];
    if (!pass_depth++) {
        pass_parts = 0;
        pass_left = pass_right = 0;
    }
    args[0] = FM_ENTRY_ARGS_STOCK(FM_MenuFooter_drawScreen, unsigned int (unsigned int, unsigned int))(args[0], args[1]);
    if (!--pass_depth && pass_parts)
        WRITE(menu_footer_hint_band, pass_right > pass_left
            ? BAND_KNOWN | (unsigned int)pass_right << 16 | (unsigned int)pass_left : 0);
    xp4_menu_drawn_screen = outer;
    return 1;
}
FM_ARM32_LONG_ENTRY_ARGS(uilib_screen_draw, FM_MenuFooter_drawScreen);

/* In LCD pixels of the layout the painters draw in (x70_osd_frame_layout): the menu screen's. */
int x70_menu_footer_hints(int *left, int *right)
{
    unsigned int band = READ(menu_footer_hint_band), width = x70_osd_frame_layout_width();
    if (!(band & BAND_KNOWN) || !width) return 0;
    *left = (int)((band & 0x7fffu) * width / LAYOUT_WIDTH);
    *right = (int)(((band >> 16 & 0x7fffu) * width + LAYOUT_WIDTH - 1) / LAYOUT_WIDTH);
    return 1;
}
