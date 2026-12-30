#include "x70_menu.h"
#include "x70_text.h"

extern struct x70_menu_node ui_shooting_menu_node;
X70_SHARED unsigned int probe_draws, probe_keys, probe_last_key, probe_last_phase;
X70_SHARED unsigned int probe_activations, probe_inputs, probe_events;
X70_SHARED unsigned int probe_observed[3];
X70_SHARED int probe_result = X70_MENU_KEY_TO_STOCK(9);
X70_SHARED unsigned int probe_open_overlay = 1;

static void observe(unsigned int key, unsigned int identity, unsigned int phase)
{
    probe_observed[0] = key;
    probe_observed[1] = identity;
    probe_observed[2] = phase;
}

static void draw(const struct x70_menu_item *item)
{
    (void)item;
    ++probe_draws;
    x70_text_draw(320, 240, "LIVE VIEW", X70_TEXT_NAME, X70_TEXT_BLACK, 0, X70_TEXT_CENTER);
}

static int overlay_input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    (void)item;
    ++probe_keys;
    probe_last_key = key;
    probe_last_phase = phase;
    return 1;
}

const struct x70_menu_item probe_overlay = {
    .label = "REWRITE OVERLAY", .draw = draw, .input = overlay_input,
};

static int activate(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event;
    ++probe_activations;
    if (READ(probe_open_overlay)) x70_menu_overlay_open(&probe_overlay);
    return READ(probe_result);
}

static int input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    (void)item; (void)key; (void)phase;
    ++probe_inputs;
    return READ(probe_result);
}

static int event(const struct x70_menu_item *item, int code)
{
    (void)item; (void)code;
    ++probe_events;
    return 0;
}

X70_MENU_ITEM(probe_item, COMMAND) = {
    .parent = &ui_shooting_menu_node, .key = 0x185,
    .label = "LIVE VIEW", .rows = 1, .activate = activate,
    .input = input, .event = event,
};

/* Anchor the overlay APIs used by inherited routing cases and install the
 * observer exercised by their notification contract. */
__attribute__((section(".text.x70mod_runtime")))
int probe_anchor(unsigned int operation)
{
    if (operation == 3) {
        x70_menu_input_observer = observe;
        return 0;
    }
    if (operation == 1) {
        x70_menu_overlay_close();
        return 0;
    }
    return x70_menu_overlay_active();
}
