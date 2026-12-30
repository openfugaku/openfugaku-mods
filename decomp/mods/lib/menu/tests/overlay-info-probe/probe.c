#include "api.h"
#include "x70_menu.h"
#include "x70_text.h"
#include "x70_screen_overlay.h"
#include "ui/render/command_views.h"

extern struct x70_menu_node ui_shooting_menu_node;
X70_SHARED unsigned int probe_flags = X70_MENU_OVERLAY_HIDE_INFO;
X70_SHARED unsigned int probe_draws, probe_keys;
X70_SHARED unsigned int probe_foreground_visible, probe_foreground_commands;
void probe_foreground_draw(void)
{
    probe_foreground_commands=ov48b_command_cache_view.count;
    /* The painter may collect its own outline after stock's are retired. */
    ov48b_command_cache_view.count=1;
}
int probe_foreground_is_visible(void){return probe_foreground_visible!=0;}

static void draw(const struct x70_menu_item *item)
{
    (void)item;
    ++probe_draws;
    /* Leave all shooting-information test regions uncovered. */
    x70_text_draw(20, 16, "OVERLAY", X70_TEXT_NAME, X70_TEXT_BLACK, 0, X70_TEXT_LEFT);
}
static int input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    (void)item; (void)phase;
    ++probe_keys;
    if (key == 9) { x70_menu_overlay_close(); return 1; }
    return -1;
}
const struct x70_menu_item probe_overlay = { .label = "OVERLAY", .draw = draw, .input = input };
static int activate(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event;
    x70_menu_overlay_open_flags(&probe_overlay, probe_flags);
    return X70_MENU_KEY_TO_STOCK(9);
}
X70_MENU_ITEM(probe_action, COMMAND) = {
    .parent = &ui_shooting_menu_node, .key = 0x190,
    .label = "OVERLAY INFO", .activate = activate,
};

__attribute__((section(".text.x70mod_runtime")))
int probe_anchor(int operation)
{
    if (operation == 0) return x70_menu_overlay_open(&probe_overlay);
    if (operation == 2) return x70_screen_overlay_register_foreground(probe_foreground_draw,probe_foreground_is_visible);
    if (operation == 3) return x70_screen_overlay_register(probe_foreground_draw);
    return x70_menu_overlay_active();
}
