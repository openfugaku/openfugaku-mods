#include "fm_stock_settings_xp4.h"

extern volatile unsigned char menu_open;
extern volatile unsigned char ui_mode;
extern unsigned int dispatch_current_task(void);
extern unsigned int setp_effective_get(unsigned int property);
extern int setp_check_dependencies(unsigned int level, unsigned int property, unsigned int row);
extern void menu_setparam(unsigned int property, unsigned int row, unsigned int flags);
extern void setp_apply_row(unsigned int property, unsigned int row);
extern void ui_exe_record(unsigned int command, unsigned int a, unsigned int b, unsigned int c, unsigned int d);
extern void ui_setp_publish_after_apply(void);
extern int rec_setparam(void) __attribute__((weak));
extern int rec_setparam_blocked(void) __attribute__((weak));

/* A body that has not located these routines has no checked bindings, so
 * nothing reaches an apply there; the guards only keep the image linkable. */
static bool publication_blocked(void) { return rec_setparam_blocked && rec_setparam_blocked(); }

/* The checked property getter (setp_effective_get) dispatches over the property ids its jump table
 * covers: `sub r3, r0, #0xe; cmp r3, #N; ldrls pc, ...` reaches ids 0xe..0xe + N, so a body names
 * 0xe + N + 1 in the target field setp_property_limit (X-T3 5.11 0x60f, X-S10 3.11 0x7bf). A body
 * that names none keeps 0x600, below every bound read so far. */
#ifndef __has_include
#define __has_include(header) 0
#endif
#if __has_include("stock_settings_xp4_target.generated.h")
#include "stock_settings_xp4_target.generated.h"
#endif
#ifndef STOCK_SETTINGS_XP4_SETP_PROPERTY_LIMIT
#define STOCK_SETTINGS_XP4_SETP_PROPERTY_LIMIT 0x600u
#endif

/* In REC the getter answers from stock's INPUT copy, and stock's row apply writes that byte for every
 * row but one: X-T3 5.11's DUAL DISPLAY SETTING, whose property a body names in the target field
 * dual_display_property, together with the byte's own setter. */
#ifdef STOCK_SETTINGS_XP4_DUAL_DISPLAY_PROPERTY
extern unsigned int setp_get(unsigned int property, unsigned int index);
extern unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int from, unsigned int to);
extern void ui_input_set_two_screens_type(unsigned int value);
#endif

/* X-T4 2.12: setp_apply_row copies the menu session flag into a bit of INPUT's power-save word, and a
 * publish carries it to the shooting task: a menu is open, so exposure stops following and the shutter
 * is ignored. Stock's menu clears the bit as it closes and publishes once more. A body names the bit in
 * the target field setp_menu_open_bit. */
#ifdef STOCK_SETTINGS_XP4_SETP_MENU_OPEN_BIT
extern volatile unsigned int input_power_save_timing;
extern void ui_input_set_power_save_timing(unsigned int word);
static void menu_bit_off(void)
{
    ui_input_set_power_save_timing(input_power_save_timing & ~(unsigned int)STOCK_SETTINGS_XP4_SETP_MENU_OPEN_BIT);
}
#else
static void menu_bit_off(void) {}
#endif

/* Hand the input settings to the shooting task: as the menu session closes, where the body names its
 * bit, unless stock's own menu holds the session. */
static bool published(unsigned char session)
{
    bool done;
#ifdef STOCK_SETTINGS_XP4_SETP_MENU_OPEN_BIT
    const unsigned char open = menu_open;
    menu_open = session;
    if (!session) menu_bit_off();
#endif
    done = rec_setparam && rec_setparam() == 0;
#ifdef STOCK_SETTINGS_XP4_SETP_MENU_OPEN_BIT
    menu_open = open;
#else
    (void)session;
#endif
    return done;
}

enum {
    STORED_COLUMN = 1, INPUT_COLUMN = 3, /* setp_conv_tables' columns: a row's stored and INPUT values */
    APPLY_FLAGS = 0xf000u, NO_STOCK_KEY = 0x7ffffffeu,
    PROPERTY_LIMIT = STOCK_SETTINGS_XP4_SETP_PROPERTY_LIMIT,
    /* Row keys of the buttons that share one property: L1 to R4 are 2 to 9, the X-S10's Fn
     * buttons 1 to 15. */
    BUTTONS = 32,
    /* The shared properties a body has: LARGE INDICATORS' L1 to R4 and FUNCTION (Fn) SETTING's
     * buttons. */
    SHARED_PROPERTIES = 4,
};

/* A property at or past the getter's bound is unresolved. The buttons of a shared
 * property have separate bits, per property, because they share its id. */
static unsigned char unresolved[(PROPERTY_LIMIT + 7) / 8];
static struct {
    unsigned int property;
    uint32_t buttons;
} unresolved_buttons[SHARED_PROPERTIES];

/* The button bits of `property`; with `claim`, a free entry when it has none. 0 when there is
 * none (or no entry is free). */
static uint32_t *button_bits(unsigned int property, bool claim)
{
    unsigned int index;
    for (index = 0; index < SHARED_PROPERTIES; ++index)
        if (unresolved_buttons[index].buttons && unresolved_buttons[index].property == property)
            return &unresolved_buttons[index].buttons;
    if (!claim) return 0;
    for (index = 0; index < SHARED_PROPERTIES; ++index)
        if (!unresolved_buttons[index].buttons) {
            unresolved_buttons[index].property = property;
            return &unresolved_buttons[index].buttons;
        }
    return 0;
}

bool FM_StockSettingsXp4OnUiTask(void)
{
    /* X-T3 5.11's UI dispatcher runs posted menu work on task 1. */
    return dispatch_current_task() == 1u;
}

bool FM_StockSettingsXp4Unresolved(unsigned int property, unsigned int button)
{
    if (button) {
        const uint32_t *bits = button_bits(property, false);
        return button >= BUTTONS || (bits && (*bits & (1u << button))) ||
            (property < PROPERTY_LIMIT && (unresolved[property / 8] & (1u << (property % 8))));
    }
    return property >= PROPERTY_LIMIT || (unresolved[property / 8] & (1u << (property % 8)));
}

static void guard(unsigned int property, unsigned int button)
{
    uint32_t *bits = button && button < BUTTONS ? button_bits(property, true) : 0;
    if (bits)
        *bits |= 1u << button;
    else if (property < PROPERTY_LIMIT) /* a property's own row, or a button with no free entry left */
        unresolved[property / 8] |= 1u << (property % 8);
}

static void write_row(unsigned int property, unsigned int key)
{
    menu_setparam(property, key, APPLY_FLAGS);
    setp_apply_row(property, key);
}

static void finish_menu_apply(void)
{
    ui_exe_record(0, 0, 0, 0, 0);
    ui_setp_publish_after_apply();
}

/* A grouped row's parent reads back its own row key or the flat key of the child chosen: X-T3 5.11's
 * FILM SIMULATION (0x2fc) reads 0x11 after the ACROS row 0x10 and ACROS 0x11 (0x2fd) are written, the
 * flat keys 0x11..0x14 its Q table lists (menu-stock-choices/film-xt3/menu_tables.json). */
static unsigned int held_value(const struct FM_Xp4SettingRows *rows, unsigned int property)
{
    return rows->read ? rows->read(property) : setp_effective_get(property);
}

static bool parent_holds(const struct FM_Xp4SettingRows *rows, unsigned int key, unsigned int parent)
{
    unsigned int held = held_value(rows, rows->parent_property);
    return held == parent || held == key;
}

/* Hand the INPUT copy the stored value of the one property whose row apply does not. Never through
 * stock's input_sync_from_settings: that is the first step of a record mode change and also writes
 * defaults over the shooting settings, for the steps after it to derive again. Without those steps the
 * publish that follows gives the shooting side PROVIA, WB AUTO and base ISO until stock's next refresh,
 * and SHARPNESS 0 and NOISE REDUCTION 0 until the next record mode change. */
static void reflect_stored(unsigned int property)
{
#ifdef STOCK_SETTINGS_XP4_DUAL_DISPLAY_PROPERTY
    if (property == STOCK_SETTINGS_XP4_DUAL_DISPLAY_PROPERTY)
        ui_input_set_two_screens_type(
            conv_lookup(property, setp_get(property, 0), STORED_COLUMN, INPUT_COLUMN) & 0xffu);
#else
    (void)property;
#endif
}

static bool rows_hold(const struct FM_Xp4SettingRows *rows, unsigned int key, unsigned int parent)
{
    return held_value(rows, rows->property) == key && (!rows->grouped || parent_holds(rows, key, parent));
}

/* Whether the rows read back as `key`. A value stock refused or changed does not, and the caller restores it. */
static bool matches(const struct FM_Xp4SettingRows *rows, unsigned int key, unsigned int parent)
{
    reflect_stored(rows->property);
    return rows_hold(rows, key, parent);
}

/* Stock stores some row keys as another value of the property's conversion table, which its own
 * list reads back as the row (rows->shown_key). A grouped row keeps the parent check. */
static bool shown(const struct FM_Xp4SettingRows *rows)
{
    return rows->shown_key && !rows->grouped && rows->shown_key(rows->shown_table, rows->property) == rows->key;
}

/* The recipe's setup path writes the working stock values directly. It has
 * no REC handoff; do not report a successful write until both rows read back. */
static struct FM_Xp4SettingResult apply_setup(const struct FM_Xp4SettingRows *rows)
{
    unsigned int previous = setp_effective_get(rows->property);
    unsigned int parent = rows->grouped ? setp_effective_get(rows->parent_property) : 0;
    unsigned char mode = ui_mode;
    if (previous >= NO_STOCK_KEY || parent >= NO_STOCK_KEY)
        return (struct FM_Xp4SettingResult){.admission = FM_SETTING_REFUSED, .reason = FM_SETTING_PUBLICATION_BLOCKED};
    struct FM_Xp4SettingResult result = {.admission = FM_SETTING_ACCEPTED, .completion = FM_SETTING_FAILED,
        .failure = FM_SETTING_UNRESOLVED};
    if (rows->grouped) setp_apply_row(rows->parent_property, rows->parent_key);
    setp_apply_row(rows->property, rows->key);
    if (ui_mode == mode && rows_hold(rows, rows->key, rows->parent_key)) {
        result.completion = FM_SETTING_COMMITTED;
        result.failure = FM_SETTING_UNCHANGED;
        return result;
    }
    if (ui_mode == mode) {
        setp_apply_row(rows->property, previous);
        if (rows->grouped) setp_apply_row(rows->parent_property, parent);
        if (rows_hold(rows, previous, parent))
            result.failure = FM_SETTING_RESTORED;
    }
    if (result.failure == FM_SETTING_UNRESOLVED) {
        guard(rows->property, rows->button);
        if (rows->grouped) guard(rows->parent_property, 0);
    }
    return result;
}

struct FM_Xp4SettingResult FM_StockSettingsXp4ApplyRows(const struct FM_Xp4SettingRows *rows)
{
    if (!FM_StockSettingsXp4OnUiTask())
        return (struct FM_Xp4SettingResult){.admission = FM_SETTING_REFUSED, .reason = FM_SETTING_BUSY};
    if (FM_StockSettingsXp4Unresolved(rows->property, rows->button) ||
        (rows->grouped && FM_StockSettingsXp4Unresolved(rows->parent_property, 0)))
        return (struct FM_Xp4SettingResult){.admission = FM_SETTING_REFUSED, .reason = FM_SETTING_GROUP_UNRESOLVED};
    if (rows->direct_setup && ui_mode >= 4 && ui_mode <= 6)
        return apply_setup(rows);
    /* Stock's UI_EXE_SETPARAM executer (X-T3 5.11 0x1ba60f4) stores the row before it asks the
     * dependency levels, which only choose what follows: level 3 publishes to the shooting task,
     * and a row no level names (AREA SETTING 0x6a) is stored and announced without a publish.
     * Whether a choice may be taken is menucom_request's answer, which the callers check. */
    bool child_shooting = setp_check_dependencies(3u, rows->property, rows->native_key) != 0;
    bool parent_shooting = rows->grouped && setp_check_dependencies(3u, rows->parent_property, rows->parent_key);
    bool shooting = child_shooting || parent_shooting;
    if (shooting && publication_blocked())
        return (struct FM_Xp4SettingResult){.admission = FM_SETTING_REFUSED, .reason = FM_SETTING_PUBLICATION_BLOCKED};

    unsigned int previous = held_value(rows, rows->property);
    unsigned int previous_parent = rows->grouped ? held_value(rows, rows->parent_property) : 0;
    unsigned char session = menu_open;
    struct FM_Xp4SettingResult result = {.admission = FM_SETTING_ACCEPTED, .completion = FM_SETTING_FAILED,
        .failure = FM_SETTING_UNRESOLVED};
    menu_open = 1;
    if (rows->grouped) {
        write_row(rows->parent_property, rows->parent_key);
        if (rows->group_held) *rows->group_held = setp_effective_get(rows->property);
    }
    menu_setparam(rows->property, rows->native_key, APPLY_FLAGS);
    unsigned int args[2] = {rows->property, rows->key};
    bool handled = rows->apply_extension && rows->apply_extension(args);
    bool projected = args[0] != rows->property || args[1] != rows->key;
    if (!handled) {
        if (projected && rows->apply_forwarded) rows->apply_forwarded(args[0], args[1]);
        else setp_apply_row(args[0], args[1]);
    }
    finish_menu_apply();
    if (handled || projected) {
        /* The extension owns the logical value, including a forwarded apply
         * with a different stock destination or a native stand-in. */
        result.extension_owns_result = !shooting || published(session);
    } else if ((matches(rows, rows->key, rows->parent_key) || shown(rows)) && (!shooting || published(session))) {
        result.completion = FM_SETTING_COMMITTED;
        result.failure = FM_SETTING_UNCHANGED;
    } else if (previous < NO_STOCK_KEY && previous_parent < NO_STOCK_KEY &&
               (!shooting || !publication_blocked())) {
        write_row(rows->property, previous);
        if (rows->grouped)
            write_row(rows->parent_property, previous_parent);
        finish_menu_apply();
        if (matches(rows, previous, previous_parent) && (!shooting || published(session)))
            result.failure = FM_SETTING_RESTORED;
    }
    if (!result.extension_owns_result && result.failure == FM_SETTING_UNRESOLVED) {
        guard(rows->property, rows->button);
        if (rows->grouped)
            guard(rows->parent_property, 0);
        if (!handled && args[0] != rows->property)
            guard(args[0], 0);
    }
    menu_open = session;
    if (!session) menu_bit_off();
    return result;
}
