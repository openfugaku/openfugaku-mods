/* lib/bindings on the X-Processor 4 bodies (X-T4 2.12, X-T30 2.01): the front command dial and the Fn1 button take
 * a mod setting or trigger. One backend shared by both bodies. The build selects the body's key map (xt4_controls.h
 * or xt30_controls.h) with -DBINDINGS_XP4_TARGET_XT4 or _XT30 from lib.json's xp4_targets. Only those key maps
 * differ; the store codec, action dispatch and press handling are here, so a fix reaches every body.
 * Same contract:
 * - the binding store is controls.dial in FUJIMOD/SETTINGS.JSN, version 3, with the shared control and action names;
 *   DEFAULT ("stock") keeps the control's stock behaviour. This body reads and writes its two controls and the
 *   version (a valid subset of the schema), with a small codec of its own;
 * - the key filter is lib/menu's, on the ui task; a bound control acts only on the REC screen with no menu, chooser,
 *   popup or Q screen up and no capture in progress, and stays stock everywhere else (menus, playback, a half-press);
 * - a button owns its whole press: when its press acted, its repeats and its release are taken too.
 * The X-T30 assigns its buttons natively (FUNCTION (Fn) SETTING): an active binding takes the event before that
 * assignment, DEFAULT gives it back. A mod action normally reaches Fn1 through the Fn list (lib/menu fn_action items);
 * this table is the other route, a row per control in SET UP > BUTTON/DIAL SETTING (decomp/mods/controls).
 *
 * Actions, in the X70's curated order (lib/bindings/curated_actions.def), each only when its mod is on the card:
 * ASPECT RATIO, SURROUND VIEW, the holds (SNAP FOCUS; Fn1 only), NEXT FRAMING GUIDELINE and RANDOM
 * EFFECTS, then HALATION, HALATION COLOR and HALATION SIZE (halation's menu items, whose names
 * this file adds to the SD card's vocabulary; not in the curated list, so after it). A setting steps to its next value per press, one value per detent either way
 * on the dial, wrapping; NEXT FRAMING GUIDELINE and RANDOM EFFECTS only ever advance. The setting's own set() applies
 * it and asks for its own section's save (halation's apply builds its tables on the UI task, as its menu row does).
 * A hold is a declared command whose mod takes the whole press (fm_control_hold.h). It is told of the press and its
 * release; this backend runs no timer, so it reports no HOLD. Its claims() is asked at each press: a press it does not
 * claim is stock's, with its repeats and release, as at DEFAULT.
 * Last come the other commands that mods declare for a control (FM_ASSIGN_CONTROL), Fn1 only too: SET HYPERFOCAL, RAW
 * VIEW ASSIST. A press runs one once; while it cannot run, the press is stock's.
 * Nothing here writes a stock setting, a settings bank or the flash: controls.dial lives on the card.
 *
 * Off (every control at DEFAULT, or its action not on the card): the key filter is not registered at all (it is
 * registered when a control is bound and removed when none is); no timer, no hook. */
#include "x70mod.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "xpp_settings.h"
#include "fujimod_bindings.h"
#include "fm_control_bindings.h"
#include "fm_control_hold.h"
#include "fm_action.h"
#include "fujimod_binding_provider.h"
#include "x70_json.h"

/* The body selects its key map; everything else is shared. */
#if defined(BINDINGS_XP4_TARGET_XT4)
#include "xt4_controls.h"
#define BINDINGS_KEY_FN1 XT4_KEY_FN1
#define BINDINGS_KEY_COMMAND_LEFT XT4_KEY_COMMAND_LEFT
#define BINDINGS_KEY_COMMAND_RIGHT XT4_KEY_COMMAND_RIGHT
#elif defined(BINDINGS_XP4_TARGET_XT30)
#include "xt30_controls.h"
#define BINDINGS_KEY_FN1 XT30_KEY_FN1
#define BINDINGS_KEY_COMMAND_LEFT XT30_KEY_COMMAND_LEFT
#define BINDINGS_KEY_COMMAND_RIGHT XT30_KEY_COMMAND_RIGHT
#else
#error "lib/bindings xp4: build with -DBINDINGS_XP4_TARGET_XT4 or _XT30"
#endif

#define WEAK __attribute__((weak))
extern const struct xpp_menu_item shape_aspect_item WEAK, shape_surround_item WEAK, shape_guideline_item WEAK,
    effects_shuffle_item WEAK, halation_strength_item WEAK, halation_color_item WEAK,
    halation_size_item WEAK;

/* The REC screen with nothing over it: stock's ui mode, the REC menu's open byte and the capture bytes lib/settings'
 * save gate reads. */
extern volatile unsigned char ui_mode, menu_open, ui_capture_state, ui_capture_block;
enum { MODE_REC = 3 };

static fujimod_binding_t configuration[FUJIMOD_CONTROL_COUNT];
static unsigned char held[FUJIMOD_CONTROL_COUNT];
X70_SHARED volatile int fujimod_bindings[FUJIMOD_CONTROL_COUNT];
X70_SHARED unsigned int bindings_hold_ms = 400, bindings_double_tap_ms = 300;
X70_SHARED volatile unsigned int bindings_xp4_counts[3];

/* KIND_ITEM: a menu item's choices stepped either way; KIND_NEXT_ITEM: the same, always forward (the X70's
 * operations NEXT FRAMING GUIDELINE and RANDOM EFFECTS). */
enum kind { KIND_ITEM, KIND_NEXT_ITEM };
/* The names of halation's settings, which join the SD card's vocabulary wherever this file is built; without halation
 * their items are absent and they are not offered. */
#define ENROLLED __attribute__((unused)) static const int
ENROLLED enrolled_strength = FM_READ_LEGACY_BINDING(HALATION_STRENGTH);
ENROLLED enrolled_color = FM_READ_LEGACY_BINDING(HALATION_COLOR);
ENROLLED enrolled_size = FM_READ_LEGACY_BINDING(HALATION_SIZE);

/* A binding is named by its saved name and looked up when asked: the generated fujimod_binding_t holds only the names
 * the card's vocabulary declares, so a constant for a mod that is not here (or not on this body) would not compile. An
 * unknown name resolves to -1 and the action is not offered. */
static int id_of(const char *name)
{
    unsigned int id = (unsigned int)fujimod_binding_from_name(name);
    return id < FUJIMOD_BINDING_COUNT ? (int)id : -1;
}

static const struct {
    const char *name;
    enum kind kind;
    const struct xpp_menu_item *item;
    const char *title;
} actions[] = {
    {"aspect_ratio", KIND_ITEM, &shape_aspect_item, "ASPECT RATIO"},
    {"surround_view", KIND_ITEM, &shape_surround_item, "SURROUND VIEW"},
    {"next_framing_guideline", KIND_NEXT_ITEM, &shape_guideline_item, "NEXT FRAMING GUIDELINE"},
    {"random_effects", KIND_NEXT_ITEM, &effects_shuffle_item, 0},
    {"halation_strength", KIND_ITEM, &halation_strength_item, "HALATION"},
    {"halation_color", KIND_ITEM, &halation_color_item, "HALATION COLOR"},
    {"halation_size", KIND_ITEM, &halation_size_item, "HALATION SIZE"},
};
enum { ACTIONS = sizeof actions / sizeof actions[0] };

static int available(unsigned int a)
{
    if (id_of(actions[a].name) < 0) return 0;      /* the card's vocabulary does not declare it */
    return actions[a].item && actions[a].item->dynamic_choices && actions[a].item->dynamic_choices->count &&
        actions[a].item->dynamic_choices->current && actions[a].item->dynamic_choices->apply;
}

static int action_of(int binding)
{
    unsigned int a;
    for (a = 0; a < ACTIONS; ++a)
        if (available(a) && id_of(actions[a].name) == binding) return (int)a;
    return -1;
}

/* The holds (fm_control_hold.h): listed after SURROUND VIEW (actions[1], the X70 curated order), offered on a button
 * only, when the card's vocabulary declares the action. */
enum { HOLDS_AFTER = 1 };
static struct FM_ControlHold *holds;
static const struct FM_ControlHold *hold_of(int binding)
{
    const struct FM_ControlHold *hold;
    if (binding < 0) return 0;
    for (hold = holds; hold; hold = hold->next)
        if (id_of(hold->action) == binding) return hold;
    return 0;
}
static int holds_offered(int control) { return control == FUJIMOD_CONTROL_FN1_BUTTON; }
static unsigned int holds_count(void)
{
    const struct FM_ControlHold *hold;
    unsigned int n = 0;
    for (hold = holds; hold; hold = hold->next) n += id_of(hold->action) >= 0;
    return n;
}

/* The other commands the mods declare for a control, in declaration order: not a hold, and not a row above. */
static int listed(const char *name)
{
    unsigned int a;
    for (a = 0; a < ACTIONS; ++a) if (id_of(actions[a].name) == id_of(name)) return 1;
    return 0;
}
static FM_ActionId next_command(FM_ActionId after)
{
    static struct FM_Action command;
    FM_ActionId id = after;
    while ((id = FM_Action_nextAssignable(id, FM_ASSIGN_CONTROL)) != FM_ACTION_NONE)
        if (FM_Action_get(id, &command) == FM_Result_DONE && command.kind == FM_ActionKind_COMMAND &&
            command.name && id_of(command.name) >= 0 && !hold_of(id_of(command.name)) && !listed(command.name)) return id;
    return FM_ACTION_NONE;
}
static FM_ActionId command_of(int binding)
{
    FM_ActionId id = FM_ACTION_NONE;
    if (binding < 0 || binding == FUJIMOD_BINDING_STOCK) return FM_ACTION_NONE;
    while ((id = next_command(id)) != FM_ACTION_NONE)
        if (id_of(FM_Action_name(id)) == binding) return id;
    return FM_ACTION_NONE;
}
static unsigned int commands_count(void)
{
    unsigned int n = 0;
    FM_ActionId id = FM_ACTION_NONE;
    while ((id = next_command(id)) != FM_ACTION_NONE) ++n;
    return n;
}

unsigned int bindings_xp4_choice_count(int control)
{
    unsigned int a, n = 1;
    for (a = 0; a < ACTIONS; ++a) if (available(a)) ++n;
    return n + (holds_offered(control) ? holds_count() + commands_count() : 0);
}

int bindings_xp4_choice(int control, unsigned int index)
{
    unsigned int a;
    if (index == 0) return FUJIMOD_BINDING_STOCK;
    for (a = 0; a < ACTIONS; ++a) {
        if (available(a) && --index == 0) return id_of(actions[a].name);
        if (a == HOLDS_AFTER && holds_offered(control)) {
            const struct FM_ControlHold *hold;
            for (hold = holds; hold; hold = hold->next)
                if (id_of(hold->action) >= 0 && --index == 0) return id_of(hold->action);
        }
    }
    if (holds_offered(control)) {
        FM_ActionId id = FM_ACTION_NONE;
        while ((id = next_command(id)) != FM_ACTION_NONE)
            if (--index == 0) return id_of(FM_Action_name(id));
    }
    return -1;
}

const char *bindings_xp4_label(int binding)
{
    static struct FM_Action named;
    const struct FM_ControlHold *hold = hold_of(binding);
    int a = action_of(binding);
    const FM_ActionId id = hold ? FM_Action_find(hold->action) : command_of(binding);
    if (id != FM_ACTION_NONE && FM_Action_get(id, &named) == FM_Result_DONE)
        return named.label.utf8;
    if (binding == FUJIMOD_BINDING_STOCK || a < 0) return "DEFAULT";
    return actions[a].title ? actions[a].title : actions[a].item->label;
}

/* The controls' saved names (lib/settings controls_dial schema properties), in control order. */
static const char *const control_names[FUJIMOD_CONTROL_COUNT] = {"command_control", "fn1_button"};

static int filter(unsigned int code, unsigned int operation, unsigned int phase);
static int registered;
/* Whether a control may hold a binding. */
static int allowed(int binding, int control)
{
    return hold_of(binding) || command_of(binding) != FM_ACTION_NONE ? holds_offered(control) : action_of(binding) >= 0;
}

static int any_held(void)
{
    int control;
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control)
        if (held[control]) return 1;
    return 0;
}

static int any_bound(void)
{
    int control;
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control)
        if (READ(fujimod_bindings[control]) != FUJIMOD_BINDING_STOCK) return 1;
    return 0;
}

/* Register while a control is bound, and remove the filter only when nothing is bound and no owned press is still in
 * flight. An owned press keeps the filter until its release: unregistering clears the press from lib/menu's routing
 * (xpp/input.c), so the backend would never see the paired release. */
static void sync_filter(void)
{
    int bound = any_bound(), pressing = any_held();
    if (bound && !registered) registered = FM_Input_keyFilterRegister(filter) == 0;
    else if (!bound && registered && !pressing && FM_Input_keyFilterUnregister(filter) == 0)
        registered = 0;
}

/* The binding in use: the saved one when its action is on the card, else DEFAULT (the saved name is kept).
 * The key filter is registered while some control is bound, and until an owned press ends. */
static void activate(void)
{
    int control;
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control) {
        int binding = (int)configuration[control], live = allowed(binding, control) ? binding : FUJIMOD_BINDING_STOCK;
        WRITE(fujimod_bindings[control], live);
    }
    sync_filter();
}

void fujimod_binding_set(int control, int binding)
{
    if (control < 0 || control >= FUJIMOD_CONTROL_COUNT ||
        (binding != FUJIMOD_BINDING_STOCK && !allowed(binding, control))) return;
    configuration[control] = (fujimod_binding_t)binding;
    activate();
}

/* The saved binding of a control. */
int bindings_xp4_configured(int control)
{
    return control >= 0 && control < FUJIMOD_CONTROL_COUNT ? (int)configuration[control] : FUJIMOD_BINDING_STOCK;
}

/* A saved binding to this action takes effect now that its hold is here. */
void FM_ControlHold_register(struct FM_ControlHold *hold)
{
    hold->next = holds;
    holds = hold;
    activate();
}
unsigned int FM_ControlHold_doubleTapMs(void) { return READ(bindings_double_tap_ms); }

/* The controls' rows (fm_control_bindings.h). The button row's caption names the button whose key the binding takes
 * (BINDINGS_KEY_FN1, stock's KEY_FUNCTION 0x21). On the X-T4 that is Fn1. A body where stock gives that key to its
 * movie button says so with the target define CONTROLS_FN1_KEY_IS_REC_BUTTON: on the X-S10 3.11 stock's own button
 * table maps event 0x21 to the row FUNCTION (Fn) SETTING captions REC (its Fn button is event 0x37). The saved name
 * stays fn1_button. */
#ifdef CONTROLS_FN1_KEY_IS_REC_BUTTON
#define FN1_BUTTON_LABEL "REC BUTTON"
#else
#define FN1_BUTTON_LABEL "FN1 BUTTON"
#endif
const struct FM_Control fujimod_control_catalog[] = {
    [FUJIMOD_CONTROL_COMMAND_CONTROL] = {"command_control", "COMMAND CONTROL", FM_ControlKind_TURNING, 0, 0},
    [FUJIMOD_CONTROL_FN1_BUTTON] = {"fn1_button", FN1_BUTTON_LABEL, FM_ControlKind_BUTTON, 0, 0},
};
const unsigned int fujimod_control_catalog_count = FUJIMOD_CONTROL_COUNT;
/* Each row's place in the catalog; the menu manifest reads it too (decomp/tools/mod_menu_control_rows.py). */
const unsigned char FM_controlRowCatalog[FUJIMOD_CONTROL_COUNT] = {
    FUJIMOD_CONTROL_COMMAND_CONTROL, FUJIMOD_CONTROL_FN1_BUTTON};
_Static_assert(FUJIMOD_CONTROL_COUNT <= FM_CONTROL_ROWS, "fm_control_limits.h: a body has more controls");

int FM_ControlBinding_count(void) { return FUJIMOD_CONTROL_COUNT; }

int FM_ControlBinding_control(int control, struct FM_Control *out)
{
    return control >= 0 && control < FUJIMOD_CONTROL_COUNT && FM_Control_get(FM_controlRowCatalog[control], out);
}

int FM_ControlBinding_functionCount(int control) { return (int)bindings_xp4_choice_count(control); }

int FM_ControlBinding_function(int control)
{
    int binding = bindings_xp4_configured(control), index;
    for (index = 0; bindings_xp4_choice(control, (unsigned int)index) >= 0; ++index)
        if (bindings_xp4_choice(control, (unsigned int)index) == binding) return index;
    return 0;
}

void FM_ControlBinding_functionCaption(int control, int function, struct FM_Text *out)
{
    int binding = function < 0 ? -1 : bindings_xp4_choice(control, (unsigned int)function);
    const char *label = binding < 0 ? "" : bindings_xp4_label(binding);
    unsigned int length;
    for (length = 0; label[length] && length + 1 < sizeof out->utf8; ++length) out->utf8[length] = label[length];
    out->utf8[length] = 0;
    out->resource = 0;
}

enum FM_Result FM_ControlBinding_setFunction(int control, int function)
{
    int binding = function < 0 ? -1 : bindings_xp4_choice(control, (unsigned int)function);
    if (binding < 0) return FM_Result_REJECTED;
    fujimod_binding_set(control, binding);
    FM_NativeSettingsRequestSave(&fujimod_bindings_settings, 0);
    return FM_Result_DONE;
}

/* No control here has positions. */
int FM_ControlBinding_valueCount(int control) { (void)control; return 0; }
int FM_ControlBinding_value(int control, int position) { (void)control; (void)position; return -1; }
void FM_ControlBinding_valueCaption(int control, int value, struct FM_Text *out)
{
    (void)control;
    (void)value;
    out->resource = 0;
    out->utf8[0] = 0;
}
enum FM_Result FM_ControlBinding_setValue(int control, int position, int value)
{
    (void)control;
    (void)position;
    (void)value;
    return FM_Result_REJECTED;
}

static int rec_screen(void)
{
    unsigned int capture = READ(ui_capture_state);
    return READ(ui_mode) == MODE_REC && !READ(menu_open) && (capture <= 2) && !READ(ui_capture_block);
}

static const struct xpp_menu_item *stepping_item;
static int item_allowed(unsigned int index)
{
    const struct xpp_menu_choices *choices = stepping_item->dynamic_choices;
    return !choices->allowed || choices->allowed(stepping_item, index);
}

/* One step: the setting moves to its next (direction 1) or previous value, wrapping; a refused value is skipped. */
static void step(int binding, int direction)
{
    int a = action_of(binding), shown;
    unsigned int count, index, tries;
    if (a < 0) return;
    if (actions[a].kind == KIND_NEXT_ITEM) direction = 1;
    stepping_item = actions[a].item;
    count = stepping_item->dynamic_choices->count(stepping_item);
    if (!count) return;
    shown = stepping_item->dynamic_choices->current(stepping_item);
    index = shown >= 0 && (unsigned int)shown < count ? (unsigned int)shown : 0;
    for (tries = count; tries--;) {
        index = direction > 0 ? (index + 1) % count : (index + count - 1) % count;
        if (item_allowed(index)) {
            /* A staged row (lib/still-passes/xpp xp4_fe_rows.h: RANDOM EFFECTS) applies only at its commit, as MENU/OK does. */
            if (stepping_item->dynamic_choices->commit) stepping_item->dynamic_choices->commit(stepping_item, index);
            else stepping_item->dynamic_choices->apply(stepping_item, index);
            ++bindings_xp4_counts[0];
            return;
        }
    }
}

/* A button: its press acts (one step forward, or its hold's PRESS) on the REC screen and owns its repeats and release;
 * a press that went to stock (also one its hold does not claim) leaves them to stock. A new press while one is still owned (its
 * release never came) starts over. */
static int button(int control, unsigned int phase)
{
    static const struct FM_ControlHold *pressed[FUJIMOD_CONTROL_COUNT];
    int binding = READ(fujimod_bindings[control]);
    const struct FM_ControlHold *hold;
    FM_ActionId command;
    if (phase == X70_MENU_KEY_RELEASE) {
        if (!held[control]) return 0;
        held[control] = 0;
        if (pressed[control])
            pressed[control]->phase(rec_screen() ? X70_TRIGGER_RELEASE : X70_TRIGGER_CANCEL, BINDINGS_KEY_FN1);
        ++bindings_xp4_counts[1];
        sync_filter();
        return 1;
    }
    if (phase != X70_MENU_KEY_PRESS) return held[control] ? (++bindings_xp4_counts[1], 1) : 0;
    held[control] = 0;
    if (binding == FUJIMOD_BINDING_STOCK) return 0;
    hold = hold_of(binding);
    command = command_of(binding);
    if (!rec_screen() || (hold && hold->claims && !hold->claims()) ||
        (command != FM_ACTION_NONE && !FM_Action_isEnabled(command))) { ++bindings_xp4_counts[2]; return 0; }
    held[control] = 1;
    pressed[control] = hold;
    if (hold) {
        hold->phase(X70_TRIGGER_PRESS, BINDINGS_KEY_FN1);
        ++bindings_xp4_counts[0];
    } else if (command != FM_ACTION_NONE) {
        (void)FM_Action_apply(command, FM_ACTION_NONE);
        ++bindings_xp4_counts[0];
    } else step(binding, 1);
    ++bindings_xp4_counts[1];
    return 1;
}

static int filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    int binding;
    (void)operation;
    switch (code) {
    case BINDINGS_KEY_COMMAND_LEFT:
    case BINDINGS_KEY_COMMAND_RIGHT:
        binding = READ(fujimod_bindings[FUJIMOD_CONTROL_COMMAND_CONTROL]);
        if (binding == FUJIMOD_BINDING_STOCK || phase != X70_MENU_KEY_PRESS) return 0;
        if (!rec_screen()) { ++bindings_xp4_counts[2]; return 0; }
        step(binding, code == BINDINGS_KEY_COMMAND_LEFT ? 1 : -1);
        ++bindings_xp4_counts[1];
        return 1;
    case BINDINGS_KEY_FN1: return button(FUJIMOD_CONTROL_FN1_BUTTON, phase);
    default: return 0;
    }
}

static int same(const char *a, const char *b)
{
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}

/* The schema's other properties (the X70's controls and timing): accepted and left alone. */
static int known_property(const char *key)
{
    static const char *const others[] = {"exposure_compensation_dial", "control_ring", "auto_mode_selector_lever",
        "shutter_speed_dial", "aperture_ring", "focus_mode_selector", "af_ae_lock_button", "ae_lock_button",
        "af_lock_button", "command_control_press", "hold_ms", "double_tap_ms", "command_dial", "command_dial_press",
        "drive_dial", "drive_button", "quick_menu_button", "selector_up_button", "selector_right_button",
        "selector_down_button", "selector_left_button"};
    unsigned int i;
    for (i = 0; i < sizeof others / sizeof others[0]; ++i)
        if (same(others[i], key)) return 1;
    return 0;
}

static int control_of(const char *key)
{
    int control;
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control)
        if (same(control_names[control], key)) return control;
    return -1;
}

/* controls.dial, version 3 only. A function this build does not have leaves its own control to stock and the others as
 * they are saved. Anything else refuses the section (<0) and leaves the live bindings as they are; the next save writes
 * over it. Runs on lib/settings' timer. */
static int decode(const char *text, int length)
{
    static jsmntok_t tokens[64] X70_JSON_SCRATCH(bindings_tokens);
    struct x70_json json;
    char key[32], name[64];
    fujimod_binding_t fresh[FUJIMOD_CONTROL_COUNT];
    int k, t, control, version = 0, action;
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control) fresh[control] = FUJIMOD_BINDING_STOCK;
    if (x70_json_parse(&json, text, length, tokens, (int)(sizeof tokens / sizeof tokens[0])) < 0 ||
        tokens[0].type != JSMN_OBJECT) return -22;
    for (k = 0, t = 1; k < tokens[0].size; ++k, t = x70_json_next(&json, t + 1)) {
        if (x70_json_string(&json, t, key, sizeof key) < 0) return -22;
        if (same(key, "version")) {
            if (x70_json_integer(&json, t + 1, &version) < 0) return -22;
        } else if ((control = control_of(key)) >= 0) {
            if (tokens[t + 1].type != JSMN_OBJECT || tokens[t + 1].size != 1 ||
                x70_json_string(&json, t + 2, key, sizeof key) < 0 || !same(key, "action") ||
                x70_json_string(&json, t + 3, name, sizeof name) < 0) return -22;
            action = (int)fujimod_binding_from_name(name);
            if (action >= FUJIMOD_BINDING_COUNT) action = FUJIMOD_BINDING_STOCK;  /* a function this build lacks */
            fresh[control] = (fujimod_binding_t)action;
        } else if (!known_property(key)) return -22;
    }
    if (version != 3) return -22;
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control) configuration[control] = fresh[control];
    activate();
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    int control;
    x70_json_text(writer, "{\"version\":3");
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control) {
        x70_json_text(writer, ",");
        x70_json_quote(writer, control_names[control], 32);
        x70_json_text(writer, ":{\"action\":");
        x70_json_quote(writer, fujimod_binding_name(configuration[control]), 64);
        x70_json_text(writer, "}");
    }
    x70_json_text(writer, "}");
    return writer->error ? -28 : 0;
}

X70_SHARED struct x70_settings_file fujimod_bindings_settings =
    X70_SETTINGS_SECTION("controls.dial", decode, encode, 0, 0, 0);
XPP_SETTINGS_FILE(fujimod_bindings_settings);

static void initialize(void) { activate(); }
FM_ON(FM_BootSettings, initialize);
