/* lib/menu on the X-Pro3 2.00: the Fn buttons whose stock key handler skips fn_button_press.
 *
 * FUNCTION (Fn) SETTING lets a mod row be assigned to every Fn button, but some buttons' presses never reach
 * fn_button_press, so the row's chooser never opened: on the owner's camera (2026-12-12) the button of Fn index 11
 * (property 0x3c6) took a mod row six times and its presses left fn_button_press's count unchanged; in the emulator
 * AF-L does the same, while Fn1, Fn2, Fn3 and the rear button reach it. Stock's key handlers turn a key into its
 * button with fn_key_button_id (0xf242bc: table 0x12a7458, key -> id 1..22, 23 none) and fn_conv_lookup(27, id, 0, 1)
 * (the Fn index), then call fn_button_press; some handlers skip that for some buttons.
 *
 * So in REC with no menu open, a press of one of those keys whose button holds a mod row goes to stock as an Fn1
 * press (FUNCTION, event 33) with xpp_menu_fn_virtual_entry set to that row: the Fn path (fn_button_press, the
 * dispatch, fn_open_chooser) then opens the row's choices, whatever Fn1 holds. lib/menu sends the press's repeats and
 * release on as Fn1's too. A button holding a stock function is not touched, and any other key's press clears the
 * entry. The keys are the ones of fn_key_button_id's table (ids 2..11; id 1 is FUNCTION itself). */
#include "x70mod.h"
#include "fm_event.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "xpp_menu_entries.h"

enum { KEY_FUNCTION = 33, MODE_REC = 3, FN_BUTTON_TABLE = 27, FN_BUTTON_NONE = 23 };

extern unsigned int fn_key_button_id(unsigned int code);
extern unsigned int fn_conv_lookup(unsigned int table, unsigned int value, unsigned int a, unsigned int b);
extern volatile unsigned char ui_mode, menu_open;

static const unsigned short fn_keys[] = {8252, 55, 0xa09e, 0xa09f, 0xa0a0, 0xa0a1, 8228, 36, 43};

static int filter(unsigned int code, unsigned int argument, unsigned int phase)
{
    unsigned int k, id;
    int e;
    (void)argument;
    if (phase != X70_MENU_KEY_PRESS) return 0;
    xpp_menu_fn_virtual_entry = -1;
    for (k = 0; k < sizeof fn_keys / sizeof fn_keys[0] && fn_keys[k] != code; ++k) {}
    if (k == sizeof fn_keys / sizeof fn_keys[0] || ui_mode != MODE_REC || menu_open) return 0;
    id = fn_key_button_id(code);
    if (!id || id >= FN_BUTTON_NONE) return 0;
    e = xpp_menu_fn_index_owner(fn_conv_lookup(FN_BUTTON_TABLE, id, 0, 1));
    if (e < 0) return 0;
    xpp_menu_fn_virtual_entry = e;
    return X70_MENU_KEY_TO_STOCK(KEY_FUNCTION);
}

static void init(void) { (void)FM_Input_keyFilterRegister(filter); }
FM_ON(FM_BootSettings, init);
