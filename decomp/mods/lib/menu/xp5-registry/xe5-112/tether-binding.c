#include "x70mod.h"
#include "api.h"
#include "fm_event.h"
#include "fm_menu_stock.h"
#include "tether.h"

/* X-E5 1.12 CONNECTION MODE picker and its parent page. */
static const struct fm_menu_tether_occurrence tether = {
    .picker = (struct fm_menu_node *)(uintptr_t)0x01901da0u,
    .parent = (const struct fm_menu_node *)(uintptr_t)0x01909c80u,
    .index = 135,
    .setting = 0x209,
    .parent_key = 590,
};

static struct fm_menu_node *enter(struct fm_menu_node *node, const struct fm_menu_node *active,
                                  const struct fm_menu_row *siblings)
{
    return node == tether.picker ? fm_menu_tether_open(node, active, siblings, &tether) : node;
}

static struct fm_menu_node *draw(int index, struct fm_menu_node *registered,
                                 const struct fm_menu_node *active)
{
    return index == tether.index ? fm_menu_tether_draw_parent(registered, active, &tether) : registered;
}

static const struct fm_menu_node *list_info(int index, int setting)
{
    if (index != tether.index || setting != tether.setting ||
        !fm_menu_tether_parent_matches(menu_cursor, &tether))
        return NULL;
    struct fm_menu_node *parent = (struct fm_menu_node *)tether.parent;
    return fm_menu_tether_draw_parent(parent, parent, &tether);
}

static const struct FM_MenuStockExtension extension = {
    .enter = enter, .draw = draw, .list_info = list_info,
};

static void install(void)
{
    FM_MenuStock_extend(&extension);
}
FM_ON(FM_BootSettings, install);
