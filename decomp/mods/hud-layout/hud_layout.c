/* HUD LAYOUT (STOCK / PHONE): PHONE, the default, moves the shooting display's
 * battery to the top-right corner and the film icon and digital focal length
 * to the bottom-right corner (lib/stock-display's corners). Design and
 * evidence: README.md.
 *
 * A saved HUD LAYOUT changes where stock draws shooting display items, but
 * SETTINGS.JSN is read in REC, after stock has drawn and composed its first
 * frames. At screen-on the SD boot loader's copy of the file predicts the
 * saved layout (boot_copy.c), and stock draws with it from the first frame.
 * Without a usable copy stock's first frame is held until the first read has
 * been applied. A build whose profile hides HUD LAYOUT draws stock's own
 * layout from the first frame and holds nothing. */
#include "fm_action_declare.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_fujimod_page.h"
#include "fm_log.h"
#include "fm_menu_declare.h"
#include "fm_stock_display_corners.h"
#include "fm_stock_display_first_frame.h"
#include "x70_settings.h"
#include "hud_layout.h"

FM_FEATURE("HUD LAYOUT");

static bool phone(void) { return hud_layout_phone == HUD_LAYOUT_PHONE && !FM_FEATURE_HIDDEN(); }

static void start(void)
{
    int copy;
    FM_StockDisplay_cornersMove(phone);
    if (!FM_StockDisplay_firstFrameHolds()) return;
    copy = hud_layout_boot_copy();
    if (!copy) {
        FM_LOG_TEXT("hud-layout first frame: SD boot copy, no hold", hud_layout_phone);
        return;
    }
    /* ponytail: without a copy, the build's default only; a SETTINGS.JSN
     * that shows HUD LAYOUT again gets its saved layout at the settings read. */
    if (FM_FEATURE_HIDDEN_DEFAULT) {
        FM_LOG_TEXT("hud-layout first frame: no SD boot copy, hidden by default, no hold", copy);
        return;
    }
    FM_LOG_TEXT("hud-layout first frame: no SD boot copy, held until the settings read", copy);
    FM_StockDisplay_firstFrameHold();
}
FM_ON(FM_BootScreenOn, start);

static void settings_read(void) { FM_StockDisplay_firstFrameRelease(); }
FM_ON(FM_SettingsRead, settings_read);

#define HUD_LAYOUT_CHOICE(value, caption, saved, help) {caption, value, help},
static const struct FM_ActionChoiceDeclaration choices[] = { FM_HUD_LAYOUT_CHOICES(HUD_LAYOUT_CHOICE) };
#undef HUD_LAYOUT_CHOICE
FM_ACTION(hud_layout, .label = FM_HUD_LAYOUT_TITLE, .value = &hud_layout_phone,
          FM_CHOICES(choices), .settings = &hud_layout_settings, .assign = FM_ASSIGN_WORDED);
FM_MENU(hud_layout, VALUE(hud_layout));
#if defined(XP4_TARGET)
/* The X-S10's stock REC menu shows the I.Q. list flat, with no FUJIMOD page to open. */
FM_MENU_ATTACH(hud_layout, IN(shooting));
#elif defined(A7_CARD_TARGET)
FM_MENU_ATTACH(hud_layout, IN(screen_setup), ORDER(8));
#else
/* ORDER 8 is the row's old key on the FUJIMOD page. */
FM_MENU_ATTACH(hud_layout, IN(fujimod_page), ORDER(8));
#endif
