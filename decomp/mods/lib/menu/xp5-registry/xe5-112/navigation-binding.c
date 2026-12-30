#include "api.h"
#include "../navigation.h"
#include "fm_uilib_text.h"
#include "menu_xp5_registry_target.generated.h"
#include "x70mod.h"

struct fm_menu_node *FM_MenuStock_playbackMenu(void)
{
    return (struct fm_menu_node *)(uintptr_t)MENU_XP5_REGISTRY_MENU_PLAYBACK_PAGE;
}

struct fm_menu_node *FM_MenuStock_connectionMenu(unsigned int page)
{
    if (page >= MENU_XP5_REGISTRY_MENU_CONNECTION_PAGES_COUNT)
        return NULL;
    return (struct fm_menu_node *)(uintptr_t)MENU_XP5_REGISTRY_MENU_CONNECTION_PAGES[page];
}

unsigned int FM_MenuStock_cursorRow(void)
{
    /* The stock selection report loads the raw ordinal from this field. */
    return *(const volatile unsigned int *)(uintptr_t)MENU_XP5_REGISTRY_MENU_CURSOR_ROW;
}

int FM_MenuStock_selectedKey(void)
{
    int (*selected_key)(void) = (int (*)(void))(uintptr_t)MENU_XP5_REGISTRY_MENU_SELECTED_KEY;
    return selected_key();
}

unsigned int FM_MenuStock_publishCaptions(const uint16_t *const *captions, size_t count)
{
    return FM_UilibText_publish(captions, count);
}

static int print_selected(void)
{
    int (*stock_selected)(void) = (int (*)(void))(uintptr_t)MENU_XP5_REGISTRY_MENU_PRINT_SELECTED;
    int transport;
    if (FM_MenuStock_printRoute(menu_cursor, &transport))
        return 1;
    return stock_selected();
}

static void print_transport(int mode)
{
    void (*stock_transport)(int) = (void (*)(int))(uintptr_t)MENU_XP5_REGISTRY_MENU_PRINT_TRANSPORT;
    FM_MenuStock_printRoute(menu_cursor, &mode);
    stock_transport(mode);
}

/* Scene 0x3e tests the row before posting the confirmation that can
 * return 0x59 to the outer print handlers. The stock readiness test follows. */
FM_HOOK_BL(MENU_XP5_REGISTRY_MENU_PRINT_CONFIRM_FIRST_SITE, print_selected);
FM_HOOK_BL(MENU_XP5_REGISTRY_MENU_PRINT_CONFIRM_SECOND_SITE, print_selected);

/* The outer handlers test the same row again before choosing transport. */
FM_HOOK_BL(MENU_XP5_REGISTRY_MENU_PRINT_SELECTED_FIRST_SITE, print_selected);
FM_HOOK_BL(MENU_XP5_REGISTRY_MENU_PRINT_SELECTED_SECOND_SITE, print_selected);
FM_HOOK_BL(MENU_XP5_REGISTRY_MENU_PRINT_TRANSPORT_FIRST_SITE, print_transport);
FM_HOOK_BL(MENU_XP5_REGISTRY_MENU_PRINT_TRANSPORT_SECOND_SITE, print_transport);
