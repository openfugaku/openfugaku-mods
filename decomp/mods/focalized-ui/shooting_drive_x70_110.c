/* X70 drive modes as exposed by the shooting arrangement. The native DRIVE
 * row still owns the bracket step and all of its choices. */
#include "assets.h"
#include "Artwork.h"
#include "fm_event.h"
#include "menu_live_picker.h"
#include "fm_drive_picker.h"
#include "fm_work.h"
#include "fm_menu_declarations.h"
#include "fm_menu_events.h"
#include "fm_setting_applied.h"
#include "fm_menu.h"
#include "fm_action_declare.h"
#include "fm_stock_menu_native.h"
#include "fm_menu_declare.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "x70_action_resources.h"
#include "x70_menu.h"
#include "x70_menu_rows.h"
#include "x70_mod_settings.h"
#include "x70_stock_actions.h"
#include "x70_drive_modes.h"
#include "../lib/resources/qfn-stock/stock_actions.h"
#include "api.h"
#include "ui/record/ui_input_settings.h"
#include "session_internal.h"
#include "session_platform.h"
#include "shooting_shortcuts.h"
#include "stock_screen_facts.h"
#include "target_facts.generated.h"
#include <string.h>

enum {
    X70_DRIVE_AE_BRACKET = 4,
    X70_DRIVE_FILM_BRACKET = 5,
};

static const struct fujimod_action *drive_action(void)
{
    /* The catalog's drive action handles profile mapping and submodes.
     * Separate popup descriptors for the same setting lack that transaction. */
    for (unsigned int index = 0; index < qfn_stock_action_count; ++index) {
        const struct qfn_stock_action *drive = &qfn_stock_actions[index];
        if (drive->setting == FOCALIZED_SETP_CONTINUOUS && drive->apply == qfn_stock_drive_apply)
            return &drive->action;
    }
    return 0;
}

extern const struct x70_drive_mode *x70_drive_mode_for_key(unsigned int key)
    __attribute__((weak));
extern int software_nd_control_leave(void (*apply)(const void *, unsigned int),
    const void *context, unsigned int key) __attribute__((weak));
extern int software_nd_control_idle(void) __attribute__((weak));

/* Each extra mode has one vertical stop. Its horizontal selection only
 * belongs to the open picker until OK applies the mode. */
static X70_SHARED struct {
    unsigned int open;
    unsigned int staged[X70_DRIVE_MODE_LIMIT];
} drive_shortcut;

static void drive_notify(enum FM_DrivePickerPhase phase)
{
    const struct FM_DrivePickerChanged event = {.phase = phase};
    FM_DrivePickerChanged_emit(&event);
}

void Focalized_driveShortcutEnd(void)
{
    if (!drive_shortcut.open) return;
    drive_shortcut.open = 0;
    drive_notify(FM_DRIVE_PICKER_CLOSED);
}

static const struct x70_drive_mode *drive_virtual(unsigned int key)
{
    return x70_drive_mode_for_key ? x70_drive_mode_for_key(key) : 0;
}

static int drive_current(uint32_t item)
{
    (void)item;
    const struct x70_drive_mode *mode;
    for (unsigned int key = X70_DRIVE_VIRTUAL_KEY; (mode = drive_virtual(key)); ++key)
        if (mode->selected())
            return (int)((key << 16) |
                (mode->plain ? mode->first_key : x70_mod_setting_current(mode->setting)));
    return (int)x70_stock_action_native_ops.current(drive_action());
}

static unsigned int mode_choice(const struct x70_drive_mode *mode, unsigned int slot)
{
    /* Plain modes have no choices to stage. A SET-UP shortcut can
     * request one before the first DRIVE picker has initialized its slots. */
    if (mode->plain) return mode->first_key;
    const unsigned int current = x70_mod_setting_current(mode->setting);
    if (drive_shortcut.open && slot < X70_DRIVE_MODE_LIMIT && drive_shortcut.staged[slot] != FM_ACTION_NONE)
        return drive_shortcut.staged[slot];
    return current - mode->first_key < mode->count ? current : mode->first_key;
}

static int drive_count(uint32_t item)
{
    (void)item;
    unsigned int count = x70_stock_action_native_ops.count(drive_action());
    const struct x70_drive_mode *mode;
    for (unsigned int key = X70_DRIVE_VIRTUAL_KEY; (mode = drive_virtual(key)); ++key)
        ++count;
    return (int)count;
}

static void drive_release_plain_modes(const struct x70_drive_mode *keep)
{
    const struct x70_drive_mode *mode;
    for (unsigned int key = X70_DRIVE_VIRTUAL_KEY; (mode = drive_virtual(key)); ++key)
        if (mode != keep && mode->plain && mode->selected()) mode->stock_selected();
}

static void drive_activate_plain(const void *context, unsigned int key)
{
    const struct x70_drive_mode *mode = context;
    (void)key;
    drive_release_plain_modes(mode);
    mode->activate();
    ui_input_swap_state(0);
}

static int drive_accept_mode(const struct fujimod_action *drive, unsigned int key)
{
    const struct x70_drive_mode *mode = drive_virtual(key >> 16);
    if (mode) {
        const unsigned int choice = key & 0xffffu;
        if (choice - mode->first_key >= mode->count) return 0;
        if (mode->plain) {
            if (software_nd_control_leave)
                return software_nd_control_leave(drive_activate_plain, mode, choice) == 0;
            drive_activate_plain(mode, choice);
        } else {
            if (x70_mod_setting_availability(mode->setting, choice) >= 2) return 0;
            drive_release_plain_modes(0);
            x70_mod_setting_apply(mode->setting, choice);
        }
        return 1;
    }
    if (!x70_stock_action_native_ops.allowed(drive, key)) return 0;
    drive_release_plain_modes(0);
    /* Software ND drains its owner and restores record parameters before
     * calling the stock selector. It can be registered before or after a
     * plain virtual category. */
    for (unsigned int candidate = X70_DRIVE_VIRTUAL_KEY; (mode = drive_virtual(candidate)); ++candidate)
        if (mode->selected()) {
            mode->request_stock(drive, key);
            return 1;
        }
    x70_stock_action_native_ops.apply(drive, key);
    return 1;
}

/* The stock Q/Fn descriptors can use icon-only captions for these choices. */
static const struct {
    unsigned int key;
    const char *label;
} drive_labels[] = {
    {0, "STILL IMAGE"}, {1, "CONTINUOUS"}, {7, "AE BKT"}, {8, "ISO BKT"},
    {6, "FILM SIMULATION BKT"}, {9, "WHITE BALANCE BKT"}, {5, "DYNAMIC RANGE BKT"},
    {15u << 16, "MOTION PANORAMA"}, {(15u << 16) | 1, "MULTIPLE EXPOSURE"},
    {13, "ADVANCED FILTER"},
};

/* DRIVE's stock modes, for a list whose stock captions are icons alone. */
int Focalized_driveModeOption(unsigned int key, struct Focal_PickerOption *out)
{
    struct Focal_ResolvedArtwork artwork;
    for (unsigned int i = 0; i < sizeof drive_labels / sizeof drive_labels[0]; ++i) {
        if (drive_labels[i].key != key) continue;
        Focal_textSet(&out->name, drive_labels[i].label);
        Focalized_x70ResolveArtwork(FM_Drive_modeArtwork(key), &artwork);
        out->artwork = artwork.id;
        out->artwork_width = artwork.width;
        out->artwork_height = artwork.height;
        return 1;
    }
    return 0;
}

#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
enum { DRIVE_ROOT = 0x80, DRIVE_APPLY_TIMEOUT_MS = 2000 };

static struct {
    unsigned int mode, choice;
} drive_details[] = {
    {1, FM_ACTION_NONE}, {7, FM_ACTION_NONE}, {8, FM_ACTION_NONE}, {9, FM_ACTION_NONE},
};

static X70_SHARED struct {
    volatile unsigned int setting;
    unsigned int mode, choice, deadline;
} drive_commit;

extern int ui_apply_record_params_after_avout(void);

static const struct x70_menu_node *drive_detail(unsigned int mode, unsigned int *index)
{
    for (*index = 0; *index < sizeof drive_details / sizeof drive_details[0]; ++*index)
        if (drive_details[*index].mode == mode) break;
    if (*index == sizeof drive_details / sizeof drive_details[0]) return 0;

    const struct x70_menu_child *child;
    unsigned int raw = 0;
    while (x70_menu_child_next(menu_tree_roots[DRIVE_ROOT], &raw, &child, 0))
        if ((unsigned int)child->key == mode) return child->node;
    return 0;
}

static unsigned int drive_detail_choice(const struct x70_menu_node *node, unsigned int index)
{
    const unsigned int choice = drive_details[index].choice;
    return choice != FM_ACTION_NONE ? choice :
        (unsigned int)ui_setting_current_value(x70_menu_node_setting(node));
}

static void drive_detail_caption(unsigned int mode, struct FM_Text *caption)
{
    static const char *const exposure_steps[] = {"±1/3", "±2/3", "±1"};
    static const char *const white_balance_steps[] = {"±1", "±2", "±3"};
    unsigned int index;
    const struct x70_menu_node *node = drive_detail(mode, &index);
    if (!node) return;
    const unsigned int key = drive_detail_choice(node, index);
    const int raw = x70_menu_node_option_shown(node, key);
    if (raw < 0) return;

    /* DRIVE's primary choice records are glyph-only. Continuous has
     * localized HIGH/LOW text in the next word. Brackets use Fuji's
     * plus-minus, fraction and numeral glyphs, written here as text. */
    const char *detail;
    if (mode == 1)
        detail = x70_action_resource_caption((unsigned int)node->records_1c[raw].word[2], 0);
    else if (key < sizeof exposure_steps / sizeof exposure_steps[0])
        detail = (mode == 9 ? white_balance_steps : exposure_steps)[key];
    else
        return;

    const unsigned int used = strlen(caption->utf8);
    const unsigned int length = strlen(detail);
    if (length && used + length + 2u < sizeof caption->utf8) {
        caption->utf8[used] = ' ';
        caption->utf8[used + 1] = ' ';
        memcpy(caption->utf8 + used + 2, detail, length + 1u);
    }
}

static const FM_Work drive_commit_work;
static void drive_finish_commit(void)
{
    const unsigned int setting = drive_commit.setting;
    if (!setting) return;
    /* Software ND uses Continuous underneath, so mode readback can match
     * even while the backend is still restoring and publishing settings. */
    if ((!software_nd_control_idle || software_nd_control_idle()) &&
        (unsigned int)drive_current(0) == drive_commit.mode &&
        !ui_record_parameter_has_pending_change(0)) {
        ui_apply_setting(setting, drive_commit.choice);
        ui_input_swap_state(0);
        ui_apply_record_params_after_avout();
        drive_commit.setting = 0;
        FM_MenuChanged_emit();
    } else if ((int)(FM_FocalHost_timestampMs() - drive_commit.deadline) >= 0 ||
               FM_Work_scheduleAfter(&drive_commit_work, 10) < 0) {
        drive_commit.setting = 0;
    }
}
FM_WORK_DEFINE(drive_commit_work, drive_finish_commit, FM_PHASE_MAIN);
#endif

static void drive_virtual_caption(struct FM_Text *caption, const struct x70_drive_mode *mode,
                                  unsigned int index)
{
    unsigned int used = 0;
    const char *label = mode->label;
    while (*label && used + 1u < sizeof caption->utf8) caption->utf8[used++] = *label++;
    if (!mode->plain && used + 1u < sizeof caption->utf8) {
        caption->utf8[used++] = ' ';
        label = mode->labels[index];
        while (*label && used + 1u < sizeof caption->utf8) caption->utf8[used++] = *label++;
    }
    caption->utf8[used] = 0;
}

static void drive_option(uint32_t item, int index, struct FM_ActionOption *out)
{
    const struct fujimod_action *drive = drive_action();
    (void)item;
    const unsigned int native_count = x70_stock_action_native_ops.count(drive);
    /* Only the display order changes. Keep virtual keys and staging slots
     * in registration order, even when a mode moves ahead of AE BKT. */
    const unsigned int first_bracket = 2; /* STILL IMAGE, CONTINUOUS */
    unsigned int appended = native_count;
    unsigned int bracket = first_bracket;
    const struct x70_drive_mode *mode;
    for (unsigned int virtual_key = X70_DRIVE_VIRTUAL_KEY;
         (mode = drive_virtual(virtual_key)); ++virtual_key) {
        if (mode->lead_brackets) ++appended;
    }
    for (unsigned int virtual_key = X70_DRIVE_VIRTUAL_KEY;
         (mode = drive_virtual(virtual_key)); ++virtual_key) {
        unsigned int row = mode->lead_brackets ? bracket++ : appended++;
        if ((unsigned int)index != row) continue;
        const unsigned int choice = mode_choice(mode, virtual_key - X70_DRIVE_VIRTUAL_KEY);
        out->key = (virtual_key << 16) | choice;
        out->allowed = mode->plain || x70_mod_setting_availability(mode->setting, choice) < 2;
        const unsigned int icon = x70_action_resource_artwork(mode->icon);
        if (icon) out->artwork = (struct FM_Icon){FM_IconKind_ARTWORK, icon};
        drive_virtual_caption(&out->caption, mode, choice - mode->first_key);
        return;
    }
    if (index >= (int)bracket) index -= (int)(bracket - first_bracket);
    if ((unsigned int)index >= native_count) {
        out->key = FM_ACTION_NONE;
        return;
    }
    const unsigned int key = x70_stock_action_native_ops.key(drive, (unsigned int)index);
    const unsigned int icon = FM_Drive_modeArtwork(key);
    out->key = key;
    out->allowed = x70_stock_action_native_ops.allowed(drive, key);
    x70_stock_action_native_ops.caption(drive, key, out->caption.utf8, sizeof out->caption.utf8);
    /* Stock DRIVE descriptor_selection.c uses a different packet for each
     * mode than the Q/Fn artwork returned by the generic action. */
    for (unsigned int i = 0; i < sizeof drive_labels / sizeof drive_labels[0]; ++i) {
        if (drive_labels[i].key != key) continue;
        const char *label = drive_labels[i].label;
        memcpy(out->caption.utf8, label, strlen(label) + 1);
        break;
    }
    if (icon) out->artwork = (struct FM_Icon){FM_IconKind_ARTWORK, icon};
#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
    drive_detail_caption(key, &out->caption);
#endif
}

static enum FM_Result drive_apply(uint32_t item, int key)
{
    (void)item;
    const struct fujimod_action *drive = drive_action();
#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
    unsigned int index;
    const struct x70_menu_node *node = drive_detail((unsigned int)key, &index);
    unsigned int choice = node ? drive_details[index].choice : FM_ACTION_NONE;
    if (choice != FM_ACTION_NONE) {
        const unsigned int setting = x70_menu_node_setting(node);
        if (drive_commit.setting || ui_record_parameter_has_pending_change(0) ||
            x70_menu_node_option_shown(node, choice) < 0 ||
            ui_setting_availability(setting, choice) >= 2 || !drive_accept_mode(drive, (unsigned int)key))
            return FM_Result_REJECTED;
        /* Selecting the base mode first gives its native setter the right
         * record context. Leaving Software ND can finish asynchronously. */
        drive_commit.mode = (unsigned int)key;
        drive_commit.choice = choice;
        drive_commit.deadline = FM_FocalHost_timestampMs() + DRIVE_APPLY_TIMEOUT_MS;
        drive_commit.setting = setting;
        drive_notify(FM_DRIVE_PICKER_APPLIED);
        drive_finish_commit();
        return FM_Result_DONE;
    }
#endif
    if (!drive_accept_mode(drive, (unsigned int)key)) return FM_Result_REJECTED;
    drive_notify(FM_DRIVE_PICKER_APPLIED);
    return FM_Result_DONE;
}

FM_ACTION(focalized_drive_mode, .label = "DRIVE", .read = drive_current, .write = drive_apply,
    .count = drive_count, .option = drive_option, .option_limit = 20);
FM_MENU(focalized_drive_picker, VALUE(focalized_drive_mode), INTERFACE);

#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
static void drive_choices(unsigned int key, struct Focal_RailChoices *out)
{
    const struct x70_drive_mode *extra = drive_virtual(key >> 16);
    const unsigned int capacity = sizeof out->items / sizeof out->items[0];
    if (extra) {
        if (extra->plain || extra->count > capacity) return;
        out->title = extra->label;
        for (unsigned int i = 0; i < extra->count; ++i) {
            unsigned int choice = extra->first_key + i;
            if (x70_mod_setting_availability(extra->setting, choice) >= 2) continue;
            if ((uint16_t)key == choice) out->selected = out->count;
            out->items[out->count++].label = extra->labels[i];
        }
        return;
    }
    unsigned int index;
    const struct x70_menu_node *node = drive_detail(key, &index);
    if (!node) return;
    unsigned int current = drive_detail_choice(node, index);
    unsigned int count = x70_menu_node_option_count(node);
    if (count > capacity) return;
    for (unsigned int i = 0; i < sizeof drive_labels / sizeof drive_labels[0]; ++i)
        if (drive_labels[i].key == key) out->title = drive_labels[i].label;
    for (unsigned int i = 0; i < count; ++i) {
        unsigned int choice = x70_menu_node_option_key(node, i);
        if (choice == FM_ACTION_NONE || ui_setting_availability(x70_menu_node_setting(node), choice) >= 2)
            continue;
        if (choice == current) {
            out->selected = out->count;
            if (key == 1) out->title = i ? "CL LOW SPEED BURST" : "CH HIGH SPEED BURST";
        }
        out->items[out->count++].artwork = FM_Drive_choiceArtwork(key, choice, i);
    }
}

static void drive_adjust(unsigned int mode, int direction)
{
    const unsigned int slot = (mode >> 16) - X70_DRIVE_VIRTUAL_KEY;
    const struct x70_drive_mode *extra = drive_virtual(mode >> 16);
    if (extra && slot < X70_DRIVE_MODE_LIMIT) {
        if (extra->plain) return;
        unsigned int at = (uint16_t)mode - extra->first_key;
        const unsigned int step = direction > 0 ? 1 : extra->count - 1;
        for (unsigned int n = 1; n < extra->count; ++n) {
            at = (at + step) % extra->count;
            if (x70_mod_setting_availability(extra->setting, extra->first_key + at) >= 2) continue;
            drive_shortcut.staged[slot] = extra->first_key + at;
            FM_MenuChanged_emit();
            break;
        }
        return;
    }
    unsigned int index;
    const struct x70_menu_node *node = drive_detail(mode, &index);
    if (!node || !x70_stock_action_native_ops.allowed(drive_action(), mode)) return;
    const unsigned int setting = x70_menu_node_setting(node);
    const unsigned int count = x70_menu_node_option_count(node);
    if (count < 2) return;

    const unsigned int current = drive_detail_choice(node, index);
    unsigned int at = 0;
    while (at < count && x70_menu_node_option_key(node, at) != current) ++at;
    const unsigned int step = direction > 0 ? 1u : count - 1u;
    const unsigned int attempts = at == count ? count : count - 1u;
    if (at == count) at = direction > 0 ? count - 1u : 0u;
    for (unsigned int offset = 0; offset < attempts; ++offset) {
        at = (at + step) % count;
        const unsigned int next = x70_menu_node_option_key(node, at);
        if (next == FM_ACTION_NONE || ui_setting_availability(setting, next) >= 2) continue;
        drive_details[index].choice = next;
        FM_MenuChanged_emit();
        break;
    }
}

static void drive_visual(FM_MenuId row, const struct FM_ActionOption *option,
                         struct Focal_PickerOption *out)
{
    (void)row;
    Focal_textSet(&out->name, option->caption.utf8);
    out->artwork = option->artwork.value;
    /* Added modes supply their own square badges without stock's padding. */
    out->symbol = !drive_virtual(option->key >> 16);
}

static const struct Focalized_LiveRail drive_rail = {
    .choices = drive_choices, .adjust = drive_adjust,
};
const struct Focalized_MenuLivePickerBody Focalized_drivePicker = {
    .choice = drive_visual, .rail = &drive_rail, .interaction = FOCALIZED_SHORTCUT_CONFIRM,
};

void Focalized_openDriveShortcut(void)
{
    if (!drive_action() || drive_commit.setting ||
        Focalized_SessionState() != FOCALIZED_SESSION_CLOSED) return;
    /* Left and Right stage a value for the focused mode. Opening a fresh
     * picker reads the committed values again, including after Back. */
    for (unsigned int index = 0; index < sizeof drive_details / sizeof drive_details[0]; ++index)
        drive_details[index].choice = FM_ACTION_NONE;
    for (unsigned int i = 0; i < X70_DRIVE_MODE_LIMIT; ++i)
        drive_shortcut.staged[i] = FM_ACTION_NONE;
    if (Focalized_openShootingPicker(FM_MENU_focalized_drive_picker)) {
        drive_shortcut.open = 1;
        drive_notify(FM_DRIVE_PICKER_OPENED);
    }
}
#endif

enum FM_MenuStatus Focalized_aeBracketStatus(void)
{
    return ui_input_settings.cont_mode == X70_DRIVE_AE_BRACKET ?
        FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}

enum FM_MenuStatus Focalized_filmBracketStatus(void)
{
#ifdef FM_MENU_custom_settings_bkt
    extern enum FM_MenuStatus CustomSettingsBkt_status(void);
    if (CustomSettingsBkt_status() != FM_MenuStatus_HIDDEN) return FM_MenuStatus_HIDDEN;
#endif
    return ui_input_settings.cont_mode == X70_DRIVE_FILM_BRACKET ?
        FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}

static const struct x70_menu_node *Focalized_aeBracketOptions(void)
{
    return FM_StockMenu_anchor(FM_STOCK_MENU_PLACE_AE_BKT_DRIVE);
}

/* Only a body that names the AE BKT row in DRIVE has a STEP to show here;
 * elsewhere the group lists the AE BKT SETTING mod's page. */
enum FM_MenuStatus Focalized_aeBracketPageStatus(void)
{
    return Focalized_aeBracketOptions() ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}

static int Focalized_aeBracketRead(uint32_t item)
{
    const struct x70_menu_node *options = Focalized_aeBracketOptions();
    (void)item;
    return options ? ui_setting_current_value(x70_menu_node_setting(options)) : -1;
}

static int Focalized_aeBracketCount(uint32_t item)
{
    (void)item;
    return (int)x70_menu_node_option_count(Focalized_aeBracketOptions());
}

static void Focalized_aeBracketOption(uint32_t item, int index, struct FM_ActionOption *out)
{
    const struct x70_menu_node *options = Focalized_aeBracketOptions();
    (void)item;
    const uint32_t key = x70_menu_node_option_key(options, (unsigned int)index);
    out->key = key;
    if (!options || key == FM_ACTION_NONE) return;
    out->allowed = ui_setting_availability(x70_menu_node_setting(options), key) < 2;
    x70_menu_node_option_caption(options, key, 0, out->caption.utf8,
                                 sizeof out->caption.utf8);
}

static enum FM_Result Focalized_aeBracketWrite(uint32_t item, int key)
{
    const struct x70_menu_node *options = Focalized_aeBracketOptions();
    (void)item;
    if (!options || Focalized_aeBracketStatus() == FM_MenuStatus_HIDDEN)
        return FM_Result_REJECTED;
    const struct qfn_stock_action stock = {
        .setting = x70_menu_node_setting(options),
        .popup_children = options->children_18, .popup_records = options->records_1c,
    };
    if (x70_menu_node_option_shown(options, (unsigned int)key) < 0 ||
        ui_setting_availability(stock.setting, (unsigned int)key) >= 2)
        return FM_Result_REJECTED;
    qfn_stock_menu_apply(&stock, (unsigned int)key);
    return FM_Result_DONE;
}

FM_ACTION(focalized_ae_bracket_step, .label = "STEP",
    .read = Focalized_aeBracketRead, .write = Focalized_aeBracketWrite,
    .count = Focalized_aeBracketCount, .option = Focalized_aeBracketOption,
    .option_limit = 3);

/* The AE BKT SETTING page shows its STEP setting's artwork. */
void Focalized_aeBracketPageIcon(struct FM_Icon *out)
{
    struct FM_Action action;
    if (FM_Action_get(FM_Id_make(FM_ACTION_focalized_ae_bracket_step, 0), &action) == FM_Result_DONE)
        *out = action.icon;
}

/* The menu can be mounted and kept warm while stock commits a DRIVE choice.
 * The stock setting event is delivered after the change is visible. */
static void Focalized_shootingSettingApplied(const struct FM_SettingApplied *event)
{
    (void)event;
    FM_MenuChanged_emit();
}

FM_ON(FM_SettingApplied, Focalized_shootingSettingApplied);
