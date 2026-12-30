#include "api.h"
#include "x70mod.h"
#include "fm_event.h"
#include "fm_menu_stock.h"
#include "fm_menu_stock_choices.h"
#include "fm_playback_buttons.h"
#include "playback.h"

static void write_menu_setting(int setting, int option, int bank)
{
    /* X-E5 1.12: 0x0301d5a4 (0x97875875) calls 0x011f3778
     * (first word 0xa9bf7bfd). The consumer still runs its UI refresh. */
    FM_PlaybackButtons_writeMenuSetting(menu_cursor, setting, option, bank,
        (void (*)(int, int, int))(uintptr_t)XE5_MENU_SELECTION_STOCK_WRITE);
}
FM_HOOK_BL(XE5_MENU_SELECTION_STOCK_WRITE_SITE, write_menu_setting);

static struct fm_menu_node *enter(struct fm_menu_node *node, const struct fm_menu_node *active,
                                  const struct fm_menu_row *siblings)
{
    (void)siblings;
    return FM_PlaybackButtons_menuNode(node, active);
}

static const struct FM_MenuStockExtension menu = {
    .enter = enter,
    .map = FM_PlaybackButtons_menuNode,
    .list_info = FM_PlaybackButtons_listInfoNode,
};

static const struct FM_MenuStockChoiceExtension choices = {
    .choice = FM_PlaybackButtons_choice,
    .lookup = FM_PlaybackButtons_lookupNode,
};

static void install(void)
{
    FM_MenuStock_extend(&menu);
    FM_MenuStock_extendChoices(&choices);
}
FM_ON(FM_BootSettings, install);
