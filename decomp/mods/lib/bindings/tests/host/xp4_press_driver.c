/* Host driver for the shared XP4 bindings backend: the key filter must survive until an owned press's release even
 * when the last binding is removed while that press is held. Compiled with -DBINDINGS_XP4_TARGET_XT30=1. */
#include <assert.h>
#include "x70mod.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "xpp_settings.h"
#include "fujimod_bindings.h"
#include "fm_control_bindings.h"
#include "fm_control_hold.h"
#include "fm_action.h"
#include "x70_json.h"
#include "xt30_controls.h"

volatile unsigned char ui_mode = 3, menu_open, ui_capture_state, ui_capture_block;

static int aspect_value, aspect_sets;
static unsigned int aspect_count(const struct xpp_menu_item *item) { (void)item; return 3; }
static int aspect_current(const struct xpp_menu_item *item) { (void)item; return aspect_value; }
static void aspect_apply(const struct xpp_menu_item *item, unsigned int value)
{
    (void)item;
    aspect_value = (int)value;
    ++aspect_sets;
}
static const struct xpp_menu_choices aspect_choices = {
    .count = aspect_count, .current = aspect_current, .apply = aspect_apply,
};
const struct xpp_menu_item shape_aspect_item = {.label = "ASPECT RATIO", .dynamic_choices = &aspect_choices};

/* A hold: it claims a press while `snap_live`, its mod's answer at that moment. */
static int snap_live, snaps, releases, cancels;
static int snap_claims(void) { return snap_live; }
static void snap_phase(enum x70_trigger_phase phase, unsigned int key)
{
    assert(key == XT30_KEY_FN1);
    if (phase == X70_TRIGGER_PRESS) ++snaps;
    else if (phase == X70_TRIGGER_RELEASE) ++releases;
    else { assert(phase == X70_TRIGGER_CANCEL); ++cancels; }
}
static struct FM_ControlHold snap_hold = {.action = "snap_focus", .phase = snap_phase, .claims = snap_claims};

/* What the mods declare for a control, in declaration order. */
static const struct { const char *name, *label; enum FM_ActionKind kind; } declared[] = {
    {"snap_focus", "SNAP FOCUS", FM_ActionKind_COMMAND},
    {"set_hyperfocal", "SET HYPERFOCAL", FM_ActionKind_COMMAND},
    {"surround_view", "SURROUND VIEW", FM_ActionKind_CHOICE},
    {"random_effects", "RANDOM EFFECTS", FM_ActionKind_COMMAND},    /* a row of the backend */
    {"not_on_this_card", "NOT ON THIS CARD", FM_ActionKind_COMMAND},
    {"raw_view", "RAW VIEW ASSIST", FM_ActionKind_COMMAND},
};
enum { DECLARED = sizeof declared / sizeof declared[0], HYPERFOCAL = 3, RAW_VIEW = 7 };
static unsigned int declarations = 1;   /* only the hold's at first */
static int ready = 1, runs[DECLARED];
static int same(const char *a, const char *b);
FM_ActionId FM_Action_find(const char *name)
{
    unsigned int i;
    for (i = 0; i < DECLARED; ++i) if (same(declared[i].name, name)) return i;
    return FM_ACTION_NONE;
}
FM_ActionId FM_Action_nextAssignable(FM_ActionId after, unsigned int assign)
{
    const FM_ActionId id = after == FM_ACTION_NONE ? 1 : after + 1;
    assert(assign == FM_ASSIGN_CONTROL);
    return id < declarations ? id : FM_ACTION_NONE;
}
const char *FM_Action_name(FM_ActionId id) { return declared[id].name; }
bool FM_Action_isEnabled(FM_ActionId id) { (void)id; return ready; }
enum FM_Result FM_Action_apply(FM_ActionId id, uint32_t key)
{
    assert(key == FM_ACTION_NONE);
    ++runs[id];
    return FM_Result_DONE;
}
enum FM_Result FM_Action_get(FM_ActionId id, struct FM_Action *out)
{
    unsigned int i;
    assert(id < DECLARED);
    for (i = 0; declared[id].label[i]; ++i) out->label.utf8[i] = declared[id].label[i];
    out->label.utf8[i] = 0;
    out->kind = declared[id].kind;
    out->name = declared[id].name;
    return FM_Result_DONE;
}

static FM_InputKeyFilterFn captured;
static int register_calls, unregister_calls;

int FM_Input_keyFilterRegister(FM_InputKeyFilterFn filter)
{
    captured = filter;
    ++register_calls;
    return 0;
}

int FM_Input_keyFilterUnregister(FM_InputKeyFilterFn filter)
{
    assert(filter == captured);
    captured = 0;
    ++unregister_calls;
    return 0;
}

void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket)
{
    (void)file; (void)ticket;
}

int FM_Control_get(unsigned int index, struct FM_Control *out)
{
    if (index >= fujimod_control_catalog_count) return 0;
    *out = fujimod_control_catalog[index];
    return 1;
}

static int same(const char *a, const char *b)
{
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}

unsigned int fujimod_binding_from_name(const char *name)
{
    static const struct { const char *name; unsigned int binding; } vocabulary[] = {
        {"aspect_ratio", 1}, {"snap_focus", 2}, {"set_hyperfocal", 3},
        {"surround_view", 4}, {"next_framing_guideline", 5}, {"random_effects", 6}, {"raw_view", RAW_VIEW},
    };
    unsigned int i;
    for (i = 0; i < sizeof vocabulary / sizeof vocabulary[0]; ++i)
        if (same(vocabulary[i].name, name)) return vocabulary[i].binding;
    return same(name, "stock") ? FUJIMOD_BINDING_STOCK : FUJIMOD_BINDING_COUNT;    /* as gen_catalog.py writes it */
}

const char *fujimod_binding_name(fujimod_binding_t binding)
{
    return binding == 1 ? "aspect_ratio" : "stock";
}

int x70_json_parse(struct x70_json *doc, const char *text, int length, jsmntok_t *tokens, int count)
{
    jsmn_parser parser;
    jsmn_init(&parser);
    int parsed = jsmn_parse(&parser, text, (size_t)length, tokens, (unsigned int)count);
    if (parsed < 0)
        return -22;
    doc->text = text;
    doc->length = length;
    doc->tokens = tokens;
    doc->count = parsed;
    return 0;
}

static void event(unsigned int code, unsigned int phase)
{
    assert(captured);
    assert(captured(code, 0, phase) == 1);
}

/* One Fn1 event that stock must get. */
static void stock_event(unsigned int phase)
{
    assert(captured);
    assert(captured(XT30_KEY_FN1, 0, phase) == 0);
}

/* The provider's answer at the press decides, with nothing in between to tell the backend that it changed. */
static void trigger(void)
{
    volatile unsigned char *const covers[] = {&menu_open, &ui_capture_block};
    unsigned int i;

    /* Offered on the button only, and only once its mod registered it. */
    assert(bindings_xp4_choice_count(FUJIMOD_CONTROL_FN1_BUTTON) == 2);
    FM_ControlHold_register(&snap_hold);
    assert(bindings_xp4_choice_count(FUJIMOD_CONTROL_FN1_BUTTON) == 3);
    assert(bindings_xp4_choice_count(FUJIMOD_CONTROL_COMMAND_CONTROL) == 2);
    assert(bindings_xp4_choice(FUJIMOD_CONTROL_FN1_BUTTON, 2) == 2 && same(bindings_xp4_label(2), "SNAP FOCUS"));
    snap_live = 0;                      /* AF */
    fujimod_binding_set(FUJIMOD_CONTROL_FN1_BUTTON, 2);
    assert(captured && bindings_xp4_configured(FUJIMOD_CONTROL_FN1_BUTTON) == 2);
    stock_event(X70_MENU_KEY_PRESS);
    stock_event(X70_MENU_KEY_REPEAT);
    snap_live = 1;                      /* MF, chosen while the button is down: the press is stock's to the end */
    stock_event(X70_MENU_KEY_REPEAT);
    stock_event(X70_MENU_KEY_RELEASE);
    assert(snaps == 0);

    event(XT30_KEY_FN1, X70_MENU_KEY_PRESS);
    assert(snaps == 1);
    snap_live = 0;                      /* back to AF: this press is the trigger's to the end */
    event(XT30_KEY_FN1, X70_MENU_KEY_REPEAT);
    event(XT30_KEY_FN1, X70_MENU_KEY_RELEASE);
    stock_event(X70_MENU_KEY_PRESS);
    stock_event(X70_MENU_KEY_RELEASE);
    assert(snaps == 1);

    snap_live = 1;
    for (i = 0; i < sizeof covers / sizeof covers[0]; ++i) {    /* a menu, a capture */
        *covers[i] = 1;
        stock_event(X70_MENU_KEY_PRESS);
        stock_event(X70_MENU_KEY_RELEASE);
        *covers[i] = 0;
    }
    ui_mode = 4;                        /* playback */
    stock_event(X70_MENU_KEY_PRESS);
    stock_event(X70_MENU_KEY_RELEASE);
    ui_mode = 3;
    assert(snaps == 1);
    event(XT30_KEY_FN1, X70_MENU_KEY_PRESS);
    ui_mode = 4;                        /* the shooting display went away under the button */
    event(XT30_KEY_FN1, X70_MENU_KEY_RELEASE);
    ui_mode = 3;
    assert(snaps == 2 && releases == 1 && cancels == 1);
    fujimod_binding_set(FUJIMOD_CONTROL_FN1_BUTTON, FUJIMOD_BINDING_STOCK);
    assert(!captured);
}

/* The other commands that mods declare. */
static void commands(void)
{
    const unsigned int fn1 = bindings_xp4_choice_count(FUJIMOD_CONTROL_FN1_BUTTON);
    const unsigned int dial = bindings_xp4_choice_count(FUJIMOD_CONTROL_COMMAND_CONTROL);

    /* A saved name whose mod is not on the card is not offered. */
    fujimod_binding_set(FUJIMOD_CONTROL_FN1_BUTTON, RAW_VIEW);
    assert(!captured);
    declarations = DECLARED;

    /* The last choices of the button, and none of the dial's: neither the hold again, nor a choice, nor a row the
     * backend has itself, nor a name the card's vocabulary lacks. */
    assert(bindings_xp4_choice_count(FUJIMOD_CONTROL_FN1_BUTTON) == fn1 + 2);
    assert(bindings_xp4_choice(FUJIMOD_CONTROL_FN1_BUTTON, fn1) == HYPERFOCAL);
    assert(bindings_xp4_choice(FUJIMOD_CONTROL_FN1_BUTTON, fn1 + 1) == RAW_VIEW);
    assert(bindings_xp4_choice(FUJIMOD_CONTROL_FN1_BUTTON, fn1 + 2) == -1);
    assert(same(bindings_xp4_label(HYPERFOCAL), "SET HYPERFOCAL") && same(bindings_xp4_label(RAW_VIEW), "RAW VIEW ASSIST"));
    assert(bindings_xp4_choice_count(FUJIMOD_CONTROL_COMMAND_CONTROL) == dial);
    assert(bindings_xp4_choice(FUJIMOD_CONTROL_COMMAND_CONTROL, dial) == -1);
    fujimod_binding_set(FUJIMOD_CONTROL_COMMAND_CONTROL, RAW_VIEW);
    assert(!captured);

    /* One run a press; its repeats and release are the button's. */
    fujimod_binding_set(FUJIMOD_CONTROL_FN1_BUTTON, RAW_VIEW);
    event(XT30_KEY_FN1, X70_MENU_KEY_PRESS);
    event(XT30_KEY_FN1, X70_MENU_KEY_REPEAT);
    event(XT30_KEY_FN1, X70_MENU_KEY_RELEASE);
    assert(runs[5] == 1);
    /* A press while the command cannot run is stock's to the end. */
    ready = 0;
    stock_event(X70_MENU_KEY_PRESS);
    ready = 1;
    stock_event(X70_MENU_KEY_RELEASE);
    assert(runs[5] == 1 && runs[1] == 0);
    fujimod_binding_set(FUJIMOD_CONTROL_FN1_BUTTON, FUJIMOD_BINDING_STOCK);
    assert(!captured);
}

/* SETTINGS.JSN names a function this build does not have: only that control goes back to stock. */
static void saved_names(void)
{
    static const char saved[] = "{\"version\":3,\"command_control\":{\"action\":\"snap_focus_distance\"},"
                                "\"fn1_button\":{\"action\":\"aspect_ratio\"}}";
    static const char damaged[] = "{\"version\":3,\"fn1_button\":{\"action\":7}}";
    assert(fujimod_bindings_settings.decode(saved, sizeof saved - 1) == 1);
    assert(bindings_xp4_configured(FUJIMOD_CONTROL_COMMAND_CONTROL) == FUJIMOD_BINDING_STOCK);
    assert(bindings_xp4_configured(FUJIMOD_CONTROL_FN1_BUTTON) == 1);
    assert(fujimod_bindings_settings.decode(damaged, sizeof damaged - 1) < 0);
    assert(bindings_xp4_configured(FUJIMOD_CONTROL_FN1_BUTTON) == 1);
    fujimod_binding_set(FUJIMOD_CONTROL_FN1_BUTTON, FUJIMOD_BINDING_STOCK);
}

int main(void)
{
    /* A bound Fn1 registers the filter; a press acts and owns the press. */
    fujimod_binding_set(FUJIMOD_CONTROL_FN1_BUTTON, 1);
    assert(register_calls == 1 && unregister_calls == 0 && captured);
    event(XT30_KEY_FN1, X70_MENU_KEY_PRESS);
    assert(aspect_sets == 1 && aspect_value == 1);
    event(XT30_KEY_FN1, X70_MENU_KEY_REPEAT);

    /* Removing the last binding while the press is held keeps the filter registered. */
    fujimod_binding_set(FUJIMOD_CONTROL_FN1_BUTTON, FUJIMOD_BINDING_STOCK);
    assert(unregister_calls == 0 && captured);

    /* The paired release is consumed, and only then is the filter removed. */
    event(XT30_KEY_FN1, X70_MENU_KEY_RELEASE);
    assert(unregister_calls == 1 && !captured);

    /* With no held press, removing the last binding unregisters at once. */
    fujimod_binding_set(FUJIMOD_CONTROL_COMMAND_CONTROL, 1);
    assert(register_calls == 2 && unregister_calls == 1 && captured);
    fujimod_binding_set(FUJIMOD_CONTROL_COMMAND_CONTROL, FUJIMOD_BINDING_STOCK);
    assert(unregister_calls == 2 && !captured);

    /* A held press does not strand the filter while another control stays bound. */
    fujimod_binding_set(FUJIMOD_CONTROL_FN1_BUTTON, 1);
    fujimod_binding_set(FUJIMOD_CONTROL_COMMAND_CONTROL, 1);
    assert(register_calls == 3 && unregister_calls == 2 && captured);
    event(XT30_KEY_FN1, X70_MENU_KEY_PRESS);
    fujimod_binding_set(FUJIMOD_CONTROL_FN1_BUTTON, FUJIMOD_BINDING_STOCK);
    assert(unregister_calls == 2 && captured);
    event(XT30_KEY_FN1, X70_MENU_KEY_RELEASE);
    assert(unregister_calls == 2 && captured);
    fujimod_binding_set(FUJIMOD_CONTROL_COMMAND_CONTROL, FUJIMOD_BINDING_STOCK);
    assert(unregister_calls == 3 && !captured);

    trigger();
    commands();
    saved_names();
    return 0;
}
