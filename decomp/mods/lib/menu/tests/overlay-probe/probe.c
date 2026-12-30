/* lib/menu overlay fixture (tests/test_overlay.py). */
#include "api.h"
#include "x70_menu.h"
extern struct x70_menu_node ui_shooting_menu_node;

X70_SHARED unsigned int probe_draws, probe_keys, probe_last_key, probe_last_phase;
X70_SHARED unsigned int probe_observed[3];
static void observe(unsigned int key, unsigned int identity, unsigned int phase)
{
    probe_observed[0] = key; probe_observed[1] = identity; probe_observed[2] = phase;
}

static void probe_draw(const struct x70_menu_item *item)
{
    (void)item;
    probe_draws += 1;
}

static int probe_input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    (void)item;
    probe_keys += 1;
    probe_last_key = key;
    probe_last_phase = phase;
    return key <= 9 || key == 0x211 ? 1 : -1; /* include extended AE/AF-LOCK */
}

static int probe_open(const struct x70_menu_item *item, int event);
X70_MENU_ITEM(probe_overlay, COMMAND) = {
    .parent = &ui_shooting_menu_node, .key = 0x180,
    .label = "OVERLAY PROBE", .draw = probe_draw, .input = probe_input,
    .activate = probe_open,
};
static int probe_open(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event;
    return x70_menu_overlay_open(&probe_overlay) == 0 ? X70_MENU_KEY_TO_STOCK(9) : 1;
}

/* Kept section (as film-probe's runtime entry): anchors the overlay API and
 * the fixture item for the test, which calls the API directly. */
__attribute__((section(".text.x70mod_runtime")))
int probe_anchor(int operation)
{
    if (operation == 0) return x70_menu_overlay_open(&probe_overlay);
    if (operation == 1) { x70_menu_overlay_close(); return 0; }
    if (operation == 3) { x70_menu_input_observer = observe; return 0; }
    return x70_menu_overlay_active();
}
