/* The effective-property stock adapter of the XPP binding engine
 * (bindings_stock.h), shared by the X-T20 2.11 and the X-T2 4.41: stock
 * pickers read the effective property, with ISO's AUTO rows read from the
 * mode's ISO profile, and apply through ui_apply_setting. Remapped dials keep
 * stock's own position reads virtual at their checked key_is_set call sites:
 * EV at its takeover key, the shutter dial at its pinned notch in REC, the
 * Auto lever (where the body has one) at MANUAL and the focus-mode selector at
 * the native focus mode in REC. Each body's position defaults
 * (bindings_stock_position_default) are its own unit, <body>/defaults.c. */
#include "api.h"
#include "x70mod.h"
#include <string.h>
#include "x70_menu.h"
#include "fm_hook.h"
#include "fujimod_bindings.h"
#include "fujimod_actions.h"
#include "fujimod_binding_actions.h"
#include "fujimod_binding_config.h"
#include "bindings_positions.h"
#include "bindings_stock.h"
#include "ui/record/ui_input_settings.h"

#define XPP_HAS_CONTROL(id) (FUJIMOD_CONTROL_##id < FUJIMOD_CONTROL_COUNT)

unsigned int ui_setting_current_value(unsigned int setting);
void ui_apply_setting(unsigned int setting, unsigned int value_code);
unsigned int iso_profile_current_row(unsigned int record_mode);
unsigned int exposure_compensation_current_key(void);
extern char exposure_ev_key_check_return[];
extern char shutter_dial_key_check_return[];
extern char auto_lever_key_check_return[];
extern char focus_mode_key_check_return[];

#if XPP_HAS_CONTROL(EXPOSURE_COMPENSATION_DIAL)
static volatile unsigned int ev_stock_key;
#endif
#if XPP_HAS_CONTROL(SHUTTER_SPEED_DIAL)
/* The shutter dial's stock notch while it is remapped: stock keeps reading the
 * notch the physical dial held when the remap took over, not later turns. */
static volatile int shutter_stock_position = -1;
#endif

static int stock_value_known(const struct fujimod_stock_action *entry, unsigned int key)
{
    unsigned int index;
    for (index = 0; index < entry->count; ++index)
        if (entry->values[index].key == key) return 1;
    return 0;
}

unsigned int bindings_stock_current(const struct fujimod_stock_action *entry)
{
    unsigned int effective = ui_setting_current_value(entry->setting);
    /* ISO-specific: AUTO1/2/3 collapse to metering codes in the effective
     * property, so read their selected row from the mode's ISO profile instead
     * (the stock ISO picker uses that same profile path). */
    if (entry->profile_row && !stock_value_known(entry, effective))
        return iso_profile_current_row(ui_input_settings.record_mode);
    return effective;
}

/* ui_apply_setting (setp_apply_row) reports no refusal, and whether the
 * effective read follows it at once is not checked on this body, so every key
 * counts as taken: a step never passes over a value. */
int bindings_stock_apply(const struct fujimod_stock_action *entry, unsigned int key)
{
    ui_apply_setting(entry->setting, key);
    return 1;
}

/* No action's refusal is checked on this body. */
int bindings_stock_settable(const struct fujimod_stock_action *entry)
{
    (void)entry;
    return 1;
}

#if XPP_HAS_CONTROL(EXPOSURE_COMPENSATION_DIAL)
/* Pin stock to the key it reported before takeover, including the C
 * position, where it still reads the native custom compensation value. */
static int controls_virtual_ev_key_is_set(unsigned int *args)
{
    if (READ(fujimod_bindings[FUJIMOD_CONTROL_EXPOSURE_COMPENSATION_DIAL]) ==
        FUJIMOD_BINDING_STOCK) return 0;
    args[0] = READ(ev_stock_key) == args[0];
    return 1;
}
#endif

#if XPP_HAS_CONTROL(AUTO_MODE_SELECTOR_LEVER)
/* The lever's stock reader also runs outside REC; a remapped lever reports
 * its MANUAL position in every mode so stock never selects AUTO. */
static int auto_lever_manual_key(void)
{
    static int key = -2;
    if (key == -2) {
        const struct fujimod_control *physical =
            &fujimod_controls[FUJIMOD_CONTROL_AUTO_MODE_SELECTOR_LEVER];
        unsigned int position;
        key = -1;
        for (position = 0; physical->positions && position < physical->count; ++position)
            if (!strcmp(physical->positions[position], "manual")) {
                key = (int)physical->keys[position];
                break;
            }
    }
    return key;
}

static int controls_virtual_auto_lever_key_is_set(unsigned int *args)
{
    int control = FUJIMOD_CONTROL_AUTO_MODE_SELECTOR_LEVER;
    int manual;
    if (READ(fujimod_bindings[control]) == FUJIMOD_BINDING_STOCK) return 0;
    manual = auto_lever_manual_key();
    if (manual < 0) return 0;
    args[0] = args[0] == (unsigned int)manual;
    return 1;
}
#endif

#if XPP_HAS_CONTROL(SHUTTER_SPEED_DIAL)
/* A remapped shutter dial keeps stock at the notch it held when the remap took
 * over, so turns change only the bound action and never the stock shutter. */
static int controls_virtual_shutter_key_is_set(unsigned int *args)
{
    int control = FUJIMOD_CONTROL_SHUTTER_SPEED_DIAL;
    int position;
    if (!x70_menu_rec_without_active_menu()) return 0;
    if (READ(fujimod_bindings[control]) == FUJIMOD_BINDING_STOCK) return 0;
    position = READ(shutter_stock_position);
    if (position < 0 || position >= (int)fujimod_controls[control].count) return 0;
    args[0] = (unsigned int)fujimod_controls[control].keys[position] == args[0];
    return 1;
}
#endif

#if XPP_HAS_CONTROL(FOCUS_MODE_SELECTOR)
/* A remapped focus-mode selector keeps stock's own selector read on the native
 * focus mode, as the X70 port does: manual focus is the M notch, the AF-S group
 * S and the AF-C group C. Stock's next REC entry compares that read with the
 * applied focus mode and reposts a change when they differ, so a
 * fixed notch would keep reasserting a mode the camera is not in. */
static int focus_selector_key(void)
{
    const struct fujimod_control *physical = &fujimod_controls[FUJIMOD_CONTROL_FOCUS_MODE_SELECTOR];
    unsigned int mode = *(volatile unsigned char *)&input_focus_mode;
    const char *name = mode == 0 ? "M" : mode <= 4 ? "S" : "C";
    unsigned int position;
    for (position = 0; physical->positions && position < physical->count; ++position)
        if (!strcmp(physical->positions[position], name)) return (int)physical->keys[position];
    return -1;
}

static int controls_virtual_focus_key_is_set(unsigned int *args)
{
    int control = FUJIMOD_CONTROL_FOCUS_MODE_SELECTOR;
    int key;
    if (!x70_menu_rec_without_active_menu()) return 0;
    if (READ(fujimod_bindings[control]) == FUJIMOD_BINDING_STOCK) return 0;
    key = focus_selector_key();
    if (key < 0) return 0;
    args[0] = args[0] == (unsigned int)key;
    return 1;
}
#endif

#if FUJIMOD_BINDING_POSITION_COUNT
/* One key_is_set entry hook serves the EV dial, the shutter dial, the Auto
 * lever and the focus-mode selector; each answers only its own checked call
 * site. */
int controls_virtual_key_is_set(unsigned int *args)
{
    (void)args;
#if XPP_HAS_CONTROL(EXPOSURE_COMPENSATION_DIAL)
    if (args[-1] == (unsigned int)&exposure_ev_key_check_return)
        return controls_virtual_ev_key_is_set(args);
#endif
#if XPP_HAS_CONTROL(SHUTTER_SPEED_DIAL)
    if (args[-1] == (unsigned int)&shutter_dial_key_check_return)
        return controls_virtual_shutter_key_is_set(args);
#endif
#if XPP_HAS_CONTROL(AUTO_MODE_SELECTOR_LEVER)
    if (args[-1] == (unsigned int)&auto_lever_key_check_return)
        return controls_virtual_auto_lever_key_is_set(args);
#endif
#if XPP_HAS_CONTROL(FOCUS_MODE_SELECTOR)
    if (args[-1] == (unsigned int)&focus_mode_key_check_return)
        return controls_virtual_focus_key_is_set(args);
#endif
    return 0;
}
FM_HOOK_ENTRY_ARGS(key_is_set, controls_virtual_key_is_set);
#endif

int bindings_stock_position(int control)
{
#if FUJIMOD_BINDING_POSITION_COUNT
    /* The physical notch the stock flag bitmap still names. Called before the
     * dial read is virtualized, so it sees the takeover notch, not a later turn. */
    const struct fujimod_control *physical = &fujimod_controls[control];
    unsigned int position;
    for (position = 0; position < physical->count; ++position)
        if (FM_ENTRY_ARGS_STOCK(controls_virtual_key_is_set, int (unsigned int))(physical->keys[position]))
            return (int)position;
#else
    (void)control;
#endif
    return -1;
}

#if XPP_HAS_CONTROL(SHUTTER_SPEED_DIAL)
static void note_shutter_stock_position(void)
{
    int control = FUJIMOD_CONTROL_SHUTTER_SPEED_DIAL;
    int position;
    if (READ(fujimod_bindings[control]) == FUJIMOD_BINDING_STOCK) {
        WRITE(shutter_stock_position, -1);
        return;
    }
    position = bindings_stock_position(control);
    if (position < 0) position = READ(bindings_control_positions[control]);
    if (position >= 0 && position < (int)fujimod_controls[control].count)
        WRITE(shutter_stock_position, position);
}
#endif

/* A remapped dial's virtual readers hold what stock last read, so nothing is
 * re-read on a remap. */
int bindings_stock_remap_position(int control)
{
    (void)control;
    return -1;
}

int bindings_stock_takeover(int control, int position)
{
    (void)position;
#if XPP_HAS_CONTROL(EXPOSURE_COMPENSATION_DIAL)
    if (control == FUJIMOD_CONTROL_EXPOSURE_COMPENSATION_DIAL)
        WRITE(ev_stock_key, exposure_compensation_current_key());
#else
    (void)control;
#endif
    return -1;
}

void bindings_stock_turn(int control)
{
#if XPP_HAS_CONTROL(SHUTTER_SPEED_DIAL)
    /* A boot scan that could not name the shutter notch leaves the pin
     * open; the first remapped turn pins the stock-flagged notch (the
     * dial's position before this turn) once. */
    if (control == FUJIMOD_CONTROL_SHUTTER_SPEED_DIAL &&
        READ(fujimod_bindings[control]) != FUJIMOD_BINDING_STOCK &&
        READ(shutter_stock_position) < 0)
        note_shutter_stock_position();
#else
    (void)control;
#endif
}

void bindings_stock_bindings_changed(int control)
{
#if XPP_HAS_CONTROL(SHUTTER_SPEED_DIAL)
    if (control < 0 || control == FUJIMOD_CONTROL_SHUTTER_SPEED_DIAL)
        note_shutter_stock_position();
#else
    (void)control;
#endif
}
