/* STILL MENU RESET, MOVIE MENU RESET and SET-UP RESET, and INITIALIZE, which runs all three.
 *
 * ui_menu_settings_reset(menu) is stock's one routine for the first two: it writes the default into every setting of the menu.
 * A mod's value that stands on a stock default leaves stock nothing to change, and stock knows none of the rows mods
 * add. So once stock has written them all, the still menu's added rows and the mods' own keys of its settings go back
 * too, whichever mod they are from, and FM_StockMenuReset tells a mod that has more to do.
 *
 * ui_setup_settings_reset() is its routine for SET UP. Some rows there set up the mods themselves, so only those that
 * declare .set_up_reset go back with it. Stock then shows START, the language list, where lib/settings saves nothing (not
 * the shooting screen), and the camera may be switched off there. So their save runs under START: lib/settings' power
 * window is open until the save is over, SAVE_LIMIT_MS at most. Nothing waits for it. */
#include "x70mod.h"
#include "fm_hook.h"
#include "x70_lifetime.h"
#include "x70_settings.h"
#include "fm_menu_stock_events.h"
#include "xpp_menu_reset.h"
#include "xpp_menu_stock.h"
#include "../../resources/include/x70_mod_settings.h"

FM_EVENT_DEFINE(FM_StockMenuReset);

extern const struct x70_persistent_stock_choice *x70_stock_choices[];

void ui_menu_settings_reset_hook_stock(void);
void ui_setup_settings_reset_hook_stock(void);

static void still_menu_reset(void)
{
    unsigned int i;
    xpp_menu_still_rows_reset();
    for (i = 0; i < XPP_STOCK_CHOICES; ++i)
        if (x70_stock_choices[i] && xpp_menu_still_setting(x70_stock_choices[i]->setting))
            xpp_menu_stock_reset(x70_stock_choices[i]->setting);
}

int ui_menu_settings_reset_hook(unsigned int *args)
{
    const struct FM_StockMenuReset reset = { args[0] };
    FM_ENTRY_ARGS_STOCK(ui_menu_settings_reset_hook, void (unsigned int))(args[0]);
    if (reset.menu == FM_STOCK_MENU_STILL) still_menu_reset();
    FM_StockMenuReset_emit(&reset);
    return 1;
}
FM_HOOK_ENTRY_ARGS(ui_menu_settings_reset, ui_menu_settings_reset_hook);

enum { SAVE_POLL_MS = 100, SAVE_LIMIT_MS = 2000 };
static struct x70_timer save_timer;
static volatile unsigned int save_polls;

static void save_poll(void)
{
    if (--save_polls && FM_NativeSettingsSavePending()) return;
    (void)x70_timer_stop(&save_timer);
    __sync_synchronize();
    x70_settings_power_window = 0;      /* last: from here the next reset may open it */
}

/* A window that is open already has its own end. */
static void save_now(void)
{
    if (x70_settings_power_window || !FM_NativeSettingsSavePending()) return;
    save_polls = SAVE_LIMIT_MS / SAVE_POLL_MS;
    x70_settings_power_window = 1;
    if (x70_timer_start(&save_timer, X70_TIMER_PERIODIC, SAVE_POLL_MS, save_poll)) x70_settings_power_window = 0;
}

int ui_setup_settings_reset_hook(unsigned int *args)
{
    (void)args;
    FM_ENTRY_ARGS_STOCK(ui_setup_settings_reset_hook, void (void))();
    xpp_menu_set_up_rows_reset();
    save_now();
    return 1;
}
FM_HOOK_ENTRY_ARGS(ui_setup_settings_reset, ui_setup_settings_reset_hook);
