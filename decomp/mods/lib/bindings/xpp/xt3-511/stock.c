/* The X-T3 5.11 stock adapter of the XPP binding engine (bindings_stock.h):
 * stock pickers read the effective property, as lib/stock-settings/xp4 and
 * lib/menu-provider-stock/xt3-511 read it, and apply through
 * FM_StockSettingsXp4ApplyRows (REC readiness, readback, REC handoff and
 * rollback).
 *
 * A position control's unsaved notches take its own native values (the
 * catalog's declared defaults) while it is bound to that action, and spread
 * over the bound action's values otherwise. A remapped dial keeps stock's own
 * position read virtual at its checked key_is_set call (xt3-511.json
 * position_readers), so stock sees a neutral dial:
 * - bound to its own action, the notch where stock uses the stored value the
 *   action writes (EV C, ISO A, shutter T), or, without one (metering), the
 *   notch whose own value stock holds now;
 * - otherwise the EV dial reads 0, the drive dial S, the focus mode selector
 *   the notch of the native focus mode, and the other dials the notch they
 *   held when the remap took over.
 * A native notch (xt3-511.json native_positions: the drive dial's movie notch,
 * the ISO dial's L) has no saved position: while the dial rests there its event
 * has reached stock, which reads it, and a turn away from it hands stock the
 * dial's virtual notch again.
 *
 * Stock's key bitmap follows the key events it routes (0x1d181c8 clears the
 * control's keys and sets the event's on a press), so a remapped dial whose
 * turns the engine consumes leaves the bitmap at the last notch stock saw.
 * When a remap is published, the queued scheduling posts the virtual notch
 * (bindings_stock_remap_position) through xpp_stock_key_post, the event a
 * physical detent sends, and stock re-reads at once.
 *
 * APERTURE is a live action: its values are the attached lens' f-numbers (F x
 * 100, ascending), the list stock builds on lens attach (xt3-511.json
 * stock_value_sources). Stock sets the aperture by the 1-based step of a value
 * in that list, so a saved f-number applies as the step of the nearest value
 * the attached lens offers.
 *
 * ISO, EXPOSURE COMP. and SHUTTER SPEED write the value stock uses where their
 * dials rest while bound to them (A, C, T), each the way stock's own setter for
 * that store writes it. EXPOSURE COMP. and SHUTTER SPEED are settable only
 * while stock's reader of their dial names that notch (bindings_stock_settable),
 * as stock's command dial moves them only there:
 * - ISO writes the COMMAND ISO (UI_SETP_ISO_CUSTOM, rows shared with
 *   UI_SETP_ISO), which stock uses at A once ISO DIAL SETTING (A) is COMMAND,
 *   and sets that setting to COMMAND with it: setp_apply_row's ISO_CUSTOM case
 *   0x1d50560 stores the row through the movie selector 0xf23a08, as stock's
 *   PTP ISO set 0x1cf3a0c applies it, and the dial reader 0x1027f2c then reads
 *   it at A.
 * - EXPOSURE COMP. stores the compensation in the C store and the current one
 *   through their movie selectors, then applies UI_SETP_EXPOSURE, as stock's
 *   command dial does at C (0x1d4f0b4..0x1d4f118); the apply's INPUT recompute
 *   0x1029f14 reads the C store there (0x1024d70). Off C, stock's command dial
 *   step (0x1cbaf20) moves nothing: it records row 0 (0x1cbafb0), and the
 *   apply recomputes the compensation from the dial.
 * - SHUTTER SPEED is stock's absolute shutter set (shutter_code_set), which the
 *   rear dial records the same way only at T (0x1cbbe70..0x1cbbe80); on a
 *   numbered notch it records the code with its step offset from the notch
 *   (0x1cbbe84). The value stock shoots and shows, and the rear dial steps
 *   from, is the INPUT shutter (input_shutter_speed). */
#include "x70mod.h"
#include <string.h>
#include "fm_hook.h"
#include "fujimod_bindings.h"
#include "fujimod_actions.h"
#include "fujimod_binding_actions.h"
#include "fm_stock_settings_xp4.h"
#include "xpp_stock_ui.h"
#include "../bindings_stock.h"
#include "ui/record/ui_input_settings.h"

extern unsigned int setp_effective_get(unsigned int property);
extern unsigned int setp_get(unsigned int property, unsigned int bank);
extern void setp_set(unsigned int property, unsigned int value, unsigned int bank);
extern unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int in, unsigned int out);
extern void ui_exe_record(unsigned int command, unsigned int a, unsigned int b, unsigned int c,
                          unsigned int d);
extern void setp_apply_row(unsigned int property, unsigned int row);
extern volatile unsigned char info_rec_is_movie;
extern unsigned int exposure_c_property(unsigned int is_movie);
extern unsigned int exposure_property(unsigned int is_movie);
extern unsigned int shutter_offset_property(unsigned int is_movie, unsigned int program);
extern unsigned char shutter_code_lowest(void);
extern unsigned char shutter_code_highest(void);
extern volatile int input_shutter_speed;
extern int shutter_dial_read(void);
extern unsigned int exposure_dial_read(void);
extern char exposure_ev_key_check_return[];
extern char iso_dial_key_check_return[];
extern char shutter_dial_key_check_return[];
extern char metering_dial_key_check_return[];
extern char focus_mode_key_check_return[];
extern char drive_dial_key_check_return[];
extern char drive_bracket_key_check_return[];
extern char drive_bracket_alternate_key_check_return[];
extern char drive_refresh_key_check_return[];

/* The notch each remapped dial held when the remap took over, plus one (0: none). */
static volatile unsigned char takeover_notch[FUJIMOD_CONTROL_COUNT];

/* The X-T3 5.11 settings these actions write, ISO DIAL SETTING (A)'s COMMAND
 * row, UI_EXE_SETPARAM, and its argument that makes setp_apply_row's
 * SHUTTER_SPEED case (0x1d52178) store the code as the T code (0x1d52234). */
enum {
    UI_SETP_ISO = 0x38e, UI_SETP_ISO_CUSTOM = 0x39e, UI_SETP_ISO_DIAL_A = 0x1aa, ISO_DIAL_COMMAND = 1,
    UI_SETP_EXPOSURE = 0x46f, UI_SETP_EXPOSURE_C = 0x470,
    UI_SETP_SHUTTER_SPEED = 0x488, UI_SETP_PROGRAM = 0x458,
    UI_EXE_SETPARAM = 0x2f, SHUTTER_CODE_SET = 2,
};

/* Stock's command dial at C (setp_apply_row case 0x46f, 0x1d4f0b4..0x1d4f118):
 * the row's INPUT compensation (word 3) stored as its UI_SETP_EXPOSURE_C row
 * value in the C store and as its UI_SETP_EXPOSURE row value in the current
 * one, each through its movie selector. The apply follows and recomputes the
 * INPUT compensation from the dial, which reads the C store at C. */
static int exposure_c_store(unsigned int *args)
{
    unsigned int is_movie = info_rec_is_movie;
    int compensation = (signed char)conv_lookup(UI_SETP_EXPOSURE, args[1], 0, 3);
    setp_set(exposure_c_property(is_movie), conv_lookup(UI_SETP_EXPOSURE_C, (unsigned int)compensation, 3, 1), 0);
    setp_set(exposure_property(is_movie), conv_lookup(UI_SETP_EXPOSURE, (unsigned int)compensation, 3, 1), 0);
    return 0;
}

/* Stock's absolute shutter set (the PTP handler 0x1ceeb34): UI_EXE_SETPARAM on
 * UI_SETP_SHUTTER_SPEED with the code, the stored step offset of the current
 * program (kept) and 2, which setp_apply_row then applies: the code becomes the
 * T code (0x1d52234) and the INPUT shutter (0x1026cc4). The code was checked
 * against stock's range before the apply (bindings_stock_apply). */
static int shutter_code_set(unsigned int *args)
{
    unsigned int program = conv_lookup(UI_SETP_PROGRAM, setp_get(UI_SETP_PROGRAM, 0), 1, 0) & 0xff;
    unsigned int offset = setp_get(shutter_offset_property(info_rec_is_movie, program), 0);
    ui_exe_record(UI_EXE_SETPARAM, args[0], args[1], offset, SHUTTER_CODE_SET);
    setp_apply_row(args[0], args[1]);
    return 1;
}

/* The shutter codes stock's absolute set accepts now (0x1ceecdc): from
 * 0x101d7ec to 0x101d9a4, signed; B (code -1, key 255) is not one. */
static int shutter_code_allowed(unsigned int key)
{
    int code = (signed char)key;
    return key <= 0xff && shutter_code_lowest() <= code && code <= shutter_code_highest();
}

/* A stock action's key is word 0 of a conversion row, the value stock stores
 * (conv_lookup column 1), where setp_effective_get and setp_apply_row name a
 * row by its index (column 0): setp_effective_get converts the INPUT byte,
 * which holds word 2, to the row (conv_lookup(property, byte, 3, 0), 0x1d588c0).
 * Only the ISO action carries word 0 keys; the other actions' keys are rows. */
static unsigned int iso_key_of_row(unsigned int row)
{ return conv_lookup(UI_SETP_ISO, row, 0, 1); }

static unsigned int iso_row_of_key(unsigned int key)
{ return conv_lookup(UI_SETP_ISO, key, 1, 0); }

/* ISO reads as setp_effective_get(UI_SETP_ISO_CUSTOM) (0x1d588e4): the INPUT
 * ISO's UI_SETP_ISO row, or for an INPUT ISO under AUTO (INPUT codes 1..6, 0xf23f84)
 * the mode's AUTO row (0x10311e4), where UI_SETP_ISO's own case (0x1d588c0)
 * answers the bare INPUT row, which no ISO value names. Both are rows; the
 * action's key is that row's word 0. The shutter speed is
 * the INPUT shutter's code byte (B, -1, is key 255): setp_effective_get
 * (UI_SETP_SHUTTER_SPEED) answers property 0x488, which only a menu apply
 * writes and stock's own shutter paths leave stale. */
unsigned int bindings_stock_current(const struct fujimod_stock_action *entry)
{
    if (entry->setting == UI_SETP_SHUTTER_SPEED) return (unsigned char)input_shutter_speed;
    if (entry->setting == UI_SETP_ISO) return iso_key_of_row(setp_effective_get(UI_SETP_ISO_CUSTOM));
    return setp_effective_get(entry->setting);
}

/* Whether stock's reader of control, called as stock calls it (a remapped
 * dial answers its virtual notch), names the notch where stock uses the value
 * the control's own action stores (xt3-511.json position_defaults
 * stock_position: EV C, shutter T). */
static int stock_reads_stored_notch(int control, unsigned int key)
{
    int notch = fujimod_control_stock_positions[control];
    return notch >= 0 && key == fujimod_controls[control].keys[notch];
}

int bindings_stock_settable(const struct fujimod_stock_action *entry)
{
    if (entry->setting == UI_SETP_EXPOSURE)
        return stock_reads_stored_notch(FUJIMOD_CONTROL_EXPOSURE_COMPENSATION_DIAL, exposure_dial_read());
    if (entry->setting == UI_SETP_SHUTTER_SPEED)
        return stock_reads_stored_notch(FUJIMOD_CONTROL_SHUTTER_SPEED_DIAL, (unsigned int)shutter_dial_read());
    return 1;
}

/* FM_StockSettingsXp4ApplyRows reads the value back before it returns, so a
 * key stock refused leaves the current value as it was. */
int bindings_stock_apply(const struct fujimod_stock_action *entry, unsigned int key)
{
    unsigned int before = bindings_stock_current(entry);
    struct FM_Xp4SettingRows rows = {.property = entry->setting, .key = key, .native_key = key};
    if (!bindings_stock_settable(entry)) return 0;
    if (entry->setting == UI_SETP_ISO) {
        rows.key = rows.native_key = iso_row_of_key(key);
        rows.property = UI_SETP_ISO_CUSTOM;
        rows.grouped = true;
        rows.parent_property = UI_SETP_ISO_DIAL_A;
        rows.parent_key = ISO_DIAL_COMMAND;
    } else if (entry->setting == UI_SETP_EXPOSURE) {
        rows.apply_extension = exposure_c_store;
    } else if (entry->setting == UI_SETP_SHUTTER_SPEED) {
        if (!shutter_code_allowed(key)) return 0;
        rows.apply_extension = shutter_code_set;
    }
    (void)FM_StockSettingsXp4ApplyRows(&rows);
    return bindings_stock_current(entry) != before;
}

unsigned int bindings_stock_position_default(int control, unsigned int position, int binding,
                                             const struct fujimod_action *action)
{
    unsigned int count = action_count(action);
    unsigned int positions = fujimod_controls[control].count;
    if (fujimod_control_defaults[control] && fujimod_control_default_bindings[control] == binding)
        return fujimod_control_defaults[control][position];
    return action_key(action, count < positions ? position * count / positions : position);
}

static int named_notch(int control, const char *name)
{
    const struct fujimod_control *physical = &fujimod_controls[control];
    unsigned int position;
    for (position = 0; physical->positions && position < physical->count; ++position)
        if (!strcmp(physical->positions[position], name)) return (int)position;
    return -1;
}

/* The notch a remapped control's stock readers report, or -1 (DEFAULT, or no
 * notch known). */
static int remapped_notch(int control)
{
    int binding = READ(fujimod_bindings[control]);
    if (binding == FUJIMOD_BINDING_STOCK) return -1;
    if (binding == fujimod_control_default_bindings[control]) {
        unsigned int current, position;
        if (fujimod_control_stock_positions[control] >= 0)
            return fujimod_control_stock_positions[control];
        current = action_current(bindings_action(binding));
        for (position = 0; position < fujimod_controls[control].count; ++position)
            if (fujimod_control_defaults[control][position] == current) return (int)position;
    }
    if (control == FUJIMOD_CONTROL_EXPOSURE_COMPENSATION_DIAL) return named_notch(control, "0");
    if (control == FUJIMOD_CONTROL_DRIVE_DIAL) return named_notch(control, "S");
    if (control == FUJIMOD_CONTROL_FOCUS_MODE_SELECTOR) {
        /* Stock's next REC entry compares this read with the applied focus
         * mode and reposts a change when they differ, so the selector reads
         * the native mode: manual focus M, the AF-C group C, otherwise S. */
        unsigned int mode = *(volatile unsigned char *)&input_focus_mode;
        return named_notch(control, mode == 0 ? "M" : mode - 5u <= 3u ? "C" : "S");
    }
    return (int)READ(takeover_notch[control]) - 1;
}

/* Whether the control declares native notches (native_positions) and the stock
 * key bitmap now names none of its saved notches: the dial rests on one. */
static int on_native_notch(int control)
{
    return fujimod_control_native_counts[control] && bindings_stock_position(control) < 0;
}

/* The notch stock's readers report for a control, or -1 to let them read the
 * physical notch: DEFAULT, or a dial resting on a native notch (the drive
 * dial's movie notch, the ISO dial's L). */
static int virtual_notch(int control)
{
    int notch = remapped_notch(control);
    if (notch >= 0 && on_native_notch(control)) return -1;
    return notch;
}

static int call_control(unsigned int back)
{
    if (back == (unsigned int)exposure_ev_key_check_return)
        return FUJIMOD_CONTROL_EXPOSURE_COMPENSATION_DIAL;
    if (back == (unsigned int)iso_dial_key_check_return) return FUJIMOD_CONTROL_SENSITIVITY_DIAL;
    if (back == (unsigned int)shutter_dial_key_check_return) return FUJIMOD_CONTROL_SHUTTER_SPEED_DIAL;
    if (back == (unsigned int)metering_dial_key_check_return) return FUJIMOD_CONTROL_METERING_DIAL;
    if (back == (unsigned int)focus_mode_key_check_return) return FUJIMOD_CONTROL_FOCUS_MODE_SELECTOR;
    /* The drive reader's list walk and its direct BKT tests, and the drive
     * refresh, which reposts the key its walk finds. */
    if (back == (unsigned int)drive_dial_key_check_return ||
        back == (unsigned int)drive_bracket_key_check_return ||
        back == (unsigned int)drive_bracket_alternate_key_check_return ||
        back == (unsigned int)drive_refresh_key_check_return) return FUJIMOD_CONTROL_DRIVE_DIAL;
    return -1;
}

/* One key_is_set entry hook serves every remapped dial; each answers only its
 * reader's checked call, and every other key_is_set call runs stock. */
int controls_virtual_key_is_set(unsigned int *args)
{
    int control = call_control(args[-1]);
    int notch;
    if (control < 0) return 0;
    notch = virtual_notch(control);
    if (notch < 0 || notch >= (int)fujimod_controls[control].count) return 0;
    args[0] = fujimod_controls[control].keys[notch] == args[0];
    return 1;
}
FM_HOOK_ENTRY_ARGS(key_is_set, controls_virtual_key_is_set);

int bindings_stock_position(int control)
{
    /* The physical notch the stock key bitmap names, read past the hook. */
    const struct fujimod_control *physical = &fujimod_controls[control];
    unsigned int position;
    for (position = 0; position < physical->count; ++position)
        if (FM_ENTRY_ARGS_STOCK(controls_virtual_key_is_set, int (unsigned int))(physical->keys[position]))
            return (int)position;
    return -1;
}

static void pin_notch(int control, int position)
{
    if (position >= 0 && position < (int)fujimod_controls[control].count)
        WRITE(takeover_notch[control], (unsigned char)(position + 1));
}

int bindings_stock_takeover(int control, int position)
{
    int flagged = bindings_stock_position(control);
    pin_notch(control, flagged >= 0 ? flagged : position);
    return flagged;
}

void bindings_stock_turn(int control)
{
    int notch;
    if (READ(fujimod_bindings[control]) == FUJIMOD_BINDING_STOCK) return;
    /* A takeover that could not name the notch leaves the pin open; the first
     * remapped turn pins the notch the bitmap still names. */
    if (!READ(takeover_notch[control])) pin_notch(control, bindings_stock_position(control));
    /* Leaving a native notch: stock still holds it, and the engine consumes
     * this turn, so stock is handed the dial's virtual notch as the detent it
     * would have seen. */
    if (on_native_notch(control) && (notch = remapped_notch(control)) >= 0)
        (void)xpp_stock_key_post(fujimod_controls[control].keys[notch], 0);
}

int bindings_stock_remap_position(int control)
{
    int read = bindings_stock_position(control);
    int notch = virtual_notch(control);
    return notch >= 0 && read >= 0 && notch != read ? notch : -1;
}

void bindings_stock_bindings_changed(int control)
{
    int first = control < 0 ? 0 : control, last = control < 0 ? FUJIMOD_CONTROL_COUNT - 1 : control;
    for (control = first; control <= last; ++control) {
        if (fujimod_controls[control].kind != FUJIMOD_CONTROL_POSITION) continue;
        if (READ(fujimod_bindings[control]) == FUJIMOD_BINDING_STOCK) WRITE(takeover_notch[control], 0);
        else if (!READ(takeover_notch[control])) pin_notch(control, bindings_stock_position(control));
    }
}
