/* SMILE MARK: a picture on the screen. */
#include "fm_action_declare.h"
#include "fm_choice_setting.h"
#include "fm_event.h"
#include "fm_fujimod_page.h"
#include "fm_json.h"
#include "fm_menu_declare.h"
#include "x70_screen_overlay.h"
#include "x70_osd_image.h"
#include "smile_mark_assets.h"

/* The setting. The camera saves it on the SD card, in FUJIMOD/SETTINGS.JSN. */
volatile int SmileMark_choice = 1;
static const struct FM_ActionChoice choices[] = {
    {"OFF", 0, 0, "off"},
    {"ON", 1, 0, "on"},
};
FM_CHOICE_SETTING(smile_setting, "smile_mark", SmileMark_choice, choices);

/* The menu row, on the FUJIMOD page. */
FM_ACTION(smile_mark, .label = "SMILE MARK", .value = &SmileMark_choice,
          FM_CHOICES(choices), .settings = &smile_setting);
FM_MENU(smile_mark, VALUE(smile_mark));
FM_MENU_ATTACH(smile_mark, IN(fujimod_page), ORDER(41));

/* The drawing. The camera calls it each time it draws the screen. */
static void draw(void)
{
    if (SmileMark_choice)
        x70_osd_asset(40, 90, &smile_mark_assets[SMILE_MARK_SMILE], 0, 0);
}

static void start(void)
{
    x70_screen_overlay_register(draw);
}
FM_ON(FM_BootScreenOn, start);
