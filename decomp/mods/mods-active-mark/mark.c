/* MODS ACTIVE MARK: a small sign on the shooting display while the mods run.
 * A camera that starts its mods from an SD card is the stock camera after
 * any other start, and nothing else on the screen tells the two apart.
 *
 * The sign is drawn on stock's shooting overlay (lib/screen), so it is in the
 * viewfinder and on the rear screen, and not in a picture, in playback or
 * over stock's menus. It is painted under stock's own marks: where stock
 * draws, stock's mark wins. It is painted with the signs, ahead of the
 * overlay's other painters, so bars painted outside the picture do not cover
 * it. In the viewfinder's Classic Display it has the color of stock's own
 * indicators there. */
#include "fm_action_declare.h"
#include "fm_choice_setting.h"
#include "fm_features.h"
#include "fm_menu_declare.h"
#include "fm_screen_rows.h"
#include "fm_screen_sign.h"
#include "fm_stock_display_style.h"
#include "fm_json.h"

FM_FEATURE("MODS ACTIVE MARK");

/* The script F of the FujiMod wordmark, one cell for each of the wordmark's
 * own pixels (fujimod/assets/brand.png is drawn at two screen pixels to the
 * cell; tests/test_mark.py compares). To change the mark, change these rows. */
static const uint32_t mark_rows[] = {
    0x01ff, /* ....######### */
    0x0218, /* ...#....##... */
    0x0418, /* ..#.....##... */
    0x0030, /* .......##.... */
    0x0030, /* .......##.... */
    0x01f8, /* ....######... */
    0x0030, /* .......##.... */
    0x0060, /* ......##..... */
    0x0080, /* .....#....... */
    0x1080, /* #....#....... */
    0x0f00, /* .####........ */
};
static const struct FM_ScreenSign mark = {13, 11, mark_rows};

enum {
    WHITE = 0xffffffffu,
    SHADE = 0x000000b0u,
    /* The corner: so many thousandths of the display's width from its left
     * edge and of its height from its bottom edge to the sign's box. */
    LEFT_PER_MILLE = 14,
    BOTTOM_PER_MILLE = 20,
};

/* ON is the build default, also before SETTINGS.JSN is read: the mark is the
 * proof of the start, so it must not wait for the SD card. */
volatile int FM_ModsActiveMark_choice = 1;
static const struct FM_ActionChoiceDeclaration mark_options[] = {
    {"OFF", 0, 0, "off"},
    {"ON", 1, 0, "on"},
};
FM_CHOICE_SETTING(mark_setting, "mods_active_mark", FM_ModsActiveMark_choice, mark_options);
FM_ACTION(mods_active_mark, .label = "MODS ACTIVE MARK", .value = &FM_ModsActiveMark_choice,
          FM_CHOICES(mark_options), .settings = &mark_setting);
FM_MENU(mods_active_mark, VALUE(mods_active_mark));
FM_MENU_ATTACH(mods_active_mark, IN(fujimod_page), ORDER(40));

/* The display task serializes frame callbacks. Keep the place off its stack. */
static struct FM_ScreenSignPlace place;
/* Frames the mark was painted on and its color on the last, for checks and
 * emulator runs. */
volatile unsigned int FM_ModsActiveMark_painted;
volatile unsigned int FM_ModsActiveMark_color;

static unsigned int row(void *self, unsigned int y, struct osd_rle_span *spans)
{
    return FM_ScreenSign_row(self, y, spans);
}

static void draw(const struct FM_ScreenShootingSigns *signs)
{
    const struct FM_ScreenShootingOverlay *frame = signs->frame;
    if (FM_FEATURE_HIDDEN() || !__atomic_load_n(&FM_ModsActiveMark_choice, __ATOMIC_RELAXED))
        return;
    unsigned int scale = frame->height >= 720 ? 3 : 2;
    place.sign = &mark;
    place.scale = scale;
    struct FM_StockDisplayColor style = {0, 0, 0};
    int styled = FM_StockDisplay_styleColor(&style);
    place.color = FM_ScreenSign_color(WHITE, styled, style.red, style.green, style.blue);
    place.edge = SHADE;
    place.left = (int)(frame->width * LEFT_PER_MILLE / 1000u + scale);
    place.top = (int)frame->height - (int)(frame->height * BOTTOM_PER_MILLE / 1000u) -
                (int)((mark.height + 1u) * scale);
    if (!FM_ScreenSign_valid(&place))
        return;
    frame->paint(frame->surface, row, &place, 1);
    ++FM_ModsActiveMark_painted;
    FM_ModsActiveMark_color = place.color;
}
FM_ON(FM_ScreenShootingSigns, draw);
