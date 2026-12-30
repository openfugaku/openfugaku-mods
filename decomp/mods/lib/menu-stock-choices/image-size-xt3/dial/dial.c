/* X-Pro3 2.00: ASPECT RATIO as a rear command dial function. SET UP > BUTTON/DIAL SETTING >
 * COMMAND DIAL SETTING gets an ASPECT RATIO row in the rear dial's list (dial_lists.c). As with every stock choice of
 * lib/menu-stock-choices, the stock setting underneath holds NONE (key 4), so no added value reaches a settings bank or
 * flash, and the choice is kept in FUJIMOD/SETTINGS.JSN `stock_choices` ("rear_command_dial": "aspect_ratio").
 *
 * Turning the rear dial in REC then steps through the ASPECT RATIO presets in list order (17:6 .. 1:1), wrapping at
 * both ends, as a cursor move in the ASPECT RATIO list applies a value.
 *
 * The stock dial handler ui_dial_dispatch (0x1e8155c) turns the dial's function mask into a function with
 * ui_dial_function (0xf243ec; 2 S.S., 1 aperture, 4 exposure, 8 ISO, else 0) and calls that function's handler; 0
 * does nothing. Its callers first ask the stock helper 0x1cf6ba4 for the mask; for the rear dial it calls
 * dial_rear_mask (0xf2466c, property 0x2ec) at 0x1cf6c00. A call hook there notes the rear dial, and a call hook on
 * the handler's BL (+0x4c) runs the stock conversion and, when it gives 0 and the rear dial is set to ASPECT RATIO,
 * steps the ratio: an even event code one step on, an odd one a step back (as 45x, #2103).
 *
 * The front dial is not offered: the same hooks on its helper call (0x1cf6c08) never stepped on the camera
 * (2026-12-04).
 *
 * A dial set to NONE changes nothing the stock screens draw: the step's change of the framing asks for the redraws
 * (lib/stock-display/xp4/framing/redraw.c). */
#include "x70mod.h"

#include "fm_action.h"
#include "fm_event.h"
#include "x70_mod_settings.h"
#include "xpp_menu_stock.h"

enum { KEY_NONE = 4, KEY_ASPECT = 5, REAR_DIAL = 0x2ec };

static volatile unsigned int chosen;              /* 1 while the rear dial's choice is ASPECT RATIO */
static volatile unsigned int rear_picked;         /* set by the rear mask call, read by the next handler call */
/* Steps taken and the enrollment result (0 when registered). aspect_dial_selftest: an
 * emulator test hook; a nonzero value makes the next handler call step forward as a turn would (the emulator cannot
 * turn the dials). It stays 0 on the camera. */
X70_SHARED volatile unsigned int aspect_dial_steps, aspect_dial_status, aspect_dial_selftest;

extern unsigned int ui_dial_function(unsigned int mask);
extern volatile unsigned int ui_dial_event[];
extern unsigned int dial_rear_mask(void);
extern char ui_dial_dispatch[];

static unsigned int current(void *unused)
{
    (void)unused;
    return chosen && x70_settings_current_stock(REAR_DIAL) == KEY_NONE ? KEY_ASPECT : X70_MOD_VALUE_NONE;
}
static void apply(void *unused, unsigned int key)
{
    (void)unused;
    if (key != KEY_ASPECT) return;
    x70_settings_apply_stock(REAR_DIAL, KEY_NONE);
    chosen = 1;
}
static void clear(void *unused, unsigned int key)
{
    (void)unused, (void)key;
    chosen = 0;
}

/* ASPECT RATIO's next option (direction > 0) or the one before it, wrapping at both ends. */
static void step(int direction)
{
    const FM_ActionId action = FM_Action_find("aspect_ratio");
    struct FM_Action state;
    struct FM_ActionOption option;
    int place;
    if (action == FM_ACTION_NONE || FM_Action_get(action, &state) != FM_Result_DONE || state.count <= 0) return;
    place = FM_Action_optionIndex(action, state.current);
    place = direction > 0 ? place + 1 : place - 1;
    place = place < 0 ? state.count - 1 : place % state.count;
    if (FM_Action_getOption(action, place, &option) == FM_Result_DONE) (void)FM_Action_apply(action, option.key);
}

XPP_MENU_TEXT(aspect_dial_text, "ASPECT RATIO");
XPP_MENU_TEXT(aspect_dial_help, "TURN THE DIAL TO CHANGE THE ASPECT RATIO");
static const unsigned int likes[] = { KEY_NONE };
static const struct xpp_menu_stock_label labels[] = { { &aspect_dial_text, &aspect_dial_help, 0 } };
static const char *const names[] = { "aspect_ratio" };
XPP_MENU_STOCK_ROWS(aspect_dial_rows, rear_command_dial, KEY_ASPECT, likes, labels);
X70_STOCK_CHOICE(aspect_dial_choice, REAR_DIAL, KEY_ASPECT, "rear_command_dial", names,
    .current = current, .apply = apply, .clear = clear);

unsigned int aspect_dial_rear_mask(void)
{
    rear_picked = 1;
    return dial_rear_mask();
}
FM_HOOK_BL(0x1cf6c00, aspect_dial_rear_mask);

unsigned int aspect_dial_function(unsigned int mask)
{
    unsigned int function = ui_dial_function(mask);
    unsigned int rear = rear_picked;
    rear_picked = 0;
    if (!function && rear && current(0) == KEY_ASPECT) {
        step(ui_dial_event[0] & 1 ? -1 : 1);
        ++aspect_dial_steps;
    } else if (aspect_dial_selftest) {
        --aspect_dial_selftest;
        step(1);
    }
    return function;                            /* 0 for NONE and ASPECT RATIO: the handler returns */
}
FM_HOOK_BL((unsigned int)ui_dial_dispatch + 0x4c, aspect_dial_function);

static void enroll(void) { aspect_dial_status = (unsigned int)aspect_dial_choice_register(); }
FM_ON(FM_BootSettings, enroll);
