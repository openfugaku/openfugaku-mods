/* What the controls' menu rows read and write (fm_control_bindings.h), from
 * the generated control catalog and the binding core. */
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_settings.h"
#include "fm_control_bindings.h"
#include "fujimod_binding_actions.h"
#include "fujimod_binding_config.h"
#include "fujimod_bindings.h"
#include "fujimod_key_bindings.h"
#include "bindings_catalog.h"
/* The bodies whose controls the xpp binding engine serves (../xpp/bindings.c). */
#if defined(XPP_TARGET) || defined(XP4_TARGET)
#define XPP_ENGINE 1
#endif
#ifndef XPP_ENGINE
#include <actions.generated.h>
#endif

/* These bodies offer every function whose provider enrolled. The others offer
 * the stock actions they declare and the actions mods declare for controls. */
#if defined(FM_XT20_STOCK_MENU) || defined(XPP_CONTROLS_XE3) || defined(XP4_TARGET)
#define OFFERED(binding) 1
#else
#define OFFERED(binding) 0
#endif

/* A body catalog may limit which functions a control offers (the X-T20 drive dial
 * offers only DEFAULT and DRIVE, and DRIVE appears on no other control). */
#ifdef FM_XT20_STOCK_MENU
#define CHOICE_ALLOWED(control, binding) \
    (FUJIMOD_BINDING_CHOICE_ALLOWED(control, binding) && !repeats_press(control, binding))
#else
#define CHOICE_ALLOWED(control, binding) 1
#endif

#ifdef XPP_TARGET
/* A press selects a setting's next value here. A dial turns both ways. */
static int press_control(int control)
{
    return control >= 0 && control < FUJIMOD_CONTROL_COUNT &&
        fujimod_controls[control].kind == FUJIMOD_CONTROL_BUTTON;
}
#endif

#ifdef FM_XT20_STOCK_MENU
/* On a button FRAMING GUIDELINE already selects the next guide, under the name
 * of the action that only does that. A saved choice of it stays listed. */
static int repeats_press(int control, int binding)
{
#ifdef XPP_CONTROLS_DIAL_PAGE
    return binding == FUJIMOD_BINDING_NEXT_FRAMING_GUIDELINE && press_control(control) &&
        READ(fujimod_bindings[control]) != binding &&
        bindings_action_enrolled(FUJIMOD_BINDING_FRAMING_GUIDELINE);
#else
    /* Without the dial page, NEXT is the only framing guideline action. */
    (void)control;
    (void)binding;
    return 0;
#endif
}
#endif

/* The controls the rows list, in row order. The X-T20 lists its dials and the
 * Q button: its other buttons have FUNCTION (Fn) SETTING. */
static const unsigned char listed[] = {
#define LISTED(name, id, row, text, kind) FUJIMOD_CONTROL_##id,
#ifdef FM_XT20_STOCK_MENU
    FUJIMOD_BINDING_DIAL_MENU_ROWS(LISTED)
#if FUJIMOD_CONTROL_QUICK_MENU_BUTTON < FUJIMOD_CONTROL_COUNT
    FUJIMOD_CONTROL_QUICK_MENU_BUTTON,
#endif
#else
    FUJIMOD_BINDING_MENU_ROWS(LISTED)
#endif
#undef LISTED
};
/* Each row's place in the public catalog (fujimod_controls.h). The menu
 * manifest names the rows' records by it (decomp/tools/mod_menu_control_rows.py). */
const unsigned char FM_controlRowCatalog[sizeof listed] = {
#define CATALOG_PLACE(name, id, row, text, kind) (row) - 1,
#ifdef FM_XT20_STOCK_MENU
    FUJIMOD_BINDING_DIAL_MENU_ROWS(CATALOG_PLACE)
#if FUJIMOD_CONTROL_QUICK_MENU_BUTTON < FUJIMOD_CONTROL_COUNT
    /* This body's catalog and binding store have one order. */
    FUJIMOD_CONTROL_QUICK_MENU_BUTTON,
#endif
#else
    FUJIMOD_BINDING_MENU_ROWS(CATALOG_PLACE)
#endif
#undef CATALOG_PLACE
};
_Static_assert(sizeof listed <= FM_CONTROL_ROWS, "fm_control_limits.h: a body has more controls");
#ifdef FM_CONTROL_LIST_ROWS
#define LISTED_THERE(name, id, row, text, kind) + 1
_Static_assert((0 FUJIMOD_BINDING_DIAL_MENU_ROWS(LISTED_THERE)) == FM_CONTROL_LIST_ROWS,
               "fm_control_limits.h: FM_CONTROL_LIST_ROWS counts the dials and levers");
_Static_assert(sizeof listed <= FM_CONTROL_LIST_ROWS + FM_CONTROL_BUTTON_ROWS, "fm_control_limits.h: more buttons");
#undef LISTED_THERE
#endif
#ifdef FM_CONTROL_PAGES
#ifdef FM_XT20_STOCK_MENU
#define PLACED_ROWS FUJIMOD_BINDING_DIAL_MENU_ROWS
#else
#define PLACED_ROWS FUJIMOD_BINDING_MENU_ROWS
#endif
enum {
#define PLACE(name, id, row, text, kind) PLACE_##id,
    PLACED_ROWS(PLACE)
#undef PLACE
};
#define HAS_POSITIONS(name, id, row, text, kind) \
    | (unsigned int)(FUJIMOD_CONTROL_##kind == FUJIMOD_CONTROL_POSITION) << PLACE_##id
_Static_assert((0u PLACED_ROWS(HAS_POSITIONS)) == FM_CONTROL_PAGES,
               "fm_control_limits.h: FM_CONTROL_PAGES names the rows that have positions");
#undef HAS_POSITIONS
#undef PLACED_ROWS
#endif
_Static_assert(FUJIMOD_BINDING_POSITION_COUNT + 1 <= FM_CONTROL_PAGE_ROWS,
               "fm_control_limits.h: a control has more positions");
_Static_assert(FUJIMOD_BINDING_VALUE_CHOICES <= FM_CONTROL_VALUES, "fm_control_limits.h: a function has more values");
#ifdef XPP_ENGINE
#define ONE(id) + 1
#ifdef XPP_CONTROLS_DIAL_PAGE
/* CUSTOM SETTING and the mods' menu options (menu_options.c). */
enum { MENU_OPTIONS = 1
#define MENU_OPTION(id, identity, label) + 1
#include "../xpp/menu_options.def"
#undef MENU_OPTION
};
#else
enum { MENU_OPTIONS = 0 };
#endif
#define ONE_KEY(binding, control, label) + 1
_Static_assert(1 + FUJIMOD_STOCK_ACTION_COUNT + MENU_OPTIONS FUJIMOD_XPP_PROVIDER_ACTIONS(ONE)
                   FUJIMOD_KEY_BINDINGS(ONE_KEY) <= FM_CONTROL_OPTIONS,
               "fm_control_limits.h: a control has more functions");
#undef ONE_KEY
#undef ONE
#else
_Static_assert(FUJIMOD_BINDING_COUNT <= FM_CONTROL_OPTIONS, "fm_control_limits.h: a control has more functions");
#endif

/* The binding store's number for the control at `place`, or -1. */
static int stored(int place)
{
    return place >= 0 && place < (int)sizeof listed ? listed[place] : -1;
}

int FM_ControlBinding_count(void) { return (int)sizeof listed; }

int FM_ControlBinding_control(int place, struct FM_Control *out)
{
    return stored(place) >= 0 && FM_Control_get(FM_controlRowCatalog[place], out);
}

#ifndef XPP_ENGINE
/* Resolve the registry's identity through the saved-name codec without
 * reading an action's current values, options or native UI state. */
static int declared_control_binding(FM_ActionId id)
{
    const char *name = FM_Action_name(id);
    fujimod_binding_t binding;
    if (!name) return -1;
    binding = fujimod_binding_from_name(name);
    return binding > FUJIMOD_BINDING_STOCK && binding < FUJIMOD_BINDING_COUNT ?
        (int)binding : -1;
}
#endif

/* A walk over the binding values every control can offer: DEFAULT and stock
 * actions first, then the mod actions this build enrolled, in vocabulary order.
 * Asking whether an action is enrolled looks its mod up, and menus ask for these
 * lists while they draw, so a list is walked once and never restarted per row. */
struct candidates {
    unsigned int stock;
#ifndef XPP_ENGINE              /* the xpp binding engine enrolls its declared actions itself */
    FM_ActionId declared;
    int declared_done;
#endif
    int binding;
};
#ifndef XPP_ENGINE
#define CANDIDATES {.declared = FM_ACTION_NONE, .binding = FUJIMOD_BINDING_STOCK_ACTIONS + 1}
#else
#define CANDIDATES {.binding = FUJIMOD_BINDING_STOCK_ACTIONS + 1}
#endif

/* The walk's next value, -1 after the last. */
static int next_candidate(struct candidates *at)
{
    if (at->stock <= FUJIMOD_STOCK_ACTION_COUNT) return fujimod_binding_choices[at->stock++].value;
#ifndef XPP_ENGINE
    while (!at->declared_done) {
        at->declared = FM_Action_nextAssignable(at->declared, FM_ASSIGN_CONTROL);
        if (at->declared == FM_ACTION_NONE) {
            at->declared_done = 1;
        } else {
            const int binding = declared_control_binding(at->declared);
            if (binding >= 0) return binding;
        }
    }
#endif
    while (at->binding < FUJIMOD_BINDING_COUNT) {
        const int binding = at->binding++;
        if (OFFERED(binding) && bindings_action_enrolled(binding)) return binding;
    }
    return -1;
}

/* The other buttons of the body a button can act as, -1 last. They follow the
 * functions every control offers. */
static const int key_bindings[] = {
#define KEY_BINDING_VALUE(binding, control, label) FUJIMOD_BINDING_##binding,
    FUJIMOD_KEY_BINDINGS(KEY_BINDING_VALUE)
#undef KEY_BINDING_VALUE
    -1
};

static int common_count(int control)
{
    struct candidates at = CANDIDATES;
    int binding, count = 0;
    while ((binding = next_candidate(&at)) >= 0)
        count += CHOICE_ALLOWED(control, binding);
    return count;
}

static int binding_at(int control, int index)
{
    struct candidates at = CANDIDATES;
    const int *key;
    int binding;
    if (control < 0 || index < 0) return -1;
    while ((binding = next_candidate(&at)) >= 0)
        if (CHOICE_ALLOWED(control, binding) && index-- == 0) return binding;
    for (key = key_bindings; *key >= 0; ++key)
        if (bindings_key_allowed(control, *key) && index-- == 0) return *key;
    return -1;
}

int FM_ControlBinding_functionCount(int place)
{
    const int control = stored(place);
    const int *key;
    int count;
    if (control < 0) return 0;
    count = common_count(control);
    for (key = key_bindings; *key >= 0; ++key) count += bindings_key_allowed(control, *key) != 0;
    return count;
}

int FM_ControlBinding_function(int place)
{
    const int control = stored(place), bound = control < 0 ? -1 : READ(fujimod_bindings[control]);
    struct candidates at = CANDIDATES;
    const int *key;
    int binding, function = 0;
    if (control < 0) return 0;
    while ((binding = next_candidate(&at)) >= 0) {
        if (!CHOICE_ALLOWED(control, binding)) continue;
        if (binding == bound) return function;
        ++function;
    }
    for (key = key_bindings; *key >= 0; ++key) {
        if (!bindings_key_allowed(control, *key)) continue;
        if (*key == bound) return function;
        ++function;
    }
    return 0;
}

static void put(struct FM_Text *out, const char *text)
{
    unsigned int length = 0;
    while (text[length] && length + 1 < sizeof out->utf8) {
        out->utf8[length] = text[length];
        ++length;
    }
    out->utf8[length] = 0;
}

void FM_ControlBinding_functionCaption(int place, int function, struct FM_Text *out)
{
    const int control = stored(place), binding = binding_at(control, function);
    out->resource = 0;
    out->utf8[0] = 0;
    if (binding < 0) return;
#if defined(FM_XT20_STOCK_MENU) || defined(XPP_CONTROLS_XE3) || defined(XP4_TARGET)
    if (binding == FUJIMOD_BINDING_STOCK && control == FUJIMOD_CONTROL_QUICK_MENU_BUTTON) {
        put(out, "QUICK MENU");
        return;
    }
#endif
    if (binding == FUJIMOD_BINDING_STOCK) put(out, "DEFAULT");
    else if (bindings_key_label(binding)) put(out, bindings_key_label(binding));
#ifdef XPP_TARGET
    else if (press_control(control)) (void)bindings_action_press_label(binding, out->utf8, sizeof out->utf8);
#endif
    else (void)bindings_action_label(binding, out->utf8, sizeof out->utf8);
}

/* The selected body's binding core restores the control's stock input state. */
static void bind(int control, int binding)
{
    fujimod_binding_set(control, binding);
    FM_NativeSettingsRequestSave(&fujimod_bindings_settings, 0);
}

enum FM_Result FM_ControlBinding_setFunction(int place, int function)
{
    const int control = stored(place), binding = binding_at(control, function);
    if (binding < 0) return FM_Result_REJECTED;
    bind(control, binding);
    return FM_Result_DONE;
}

int FM_ControlBinding_valueCount(int place)
{
    const int control = stored(place);
    /* A list a person can grow, as recipes are, shows what the rows have room for. */
    const unsigned int count = control < 0 ? 0 : bindings_action_options(READ(fujimod_bindings[control]));
    return (int)(count < FM_CONTROL_VALUES ? count : FM_CONTROL_VALUES);
}

int FM_ControlBinding_value(int place, int position)
{
    const int control = stored(place);
    return control < 0 || position < 0 ? -1 :
        bindings_action_index(READ(fujimod_bindings[control]), bindings_position_value(control, (unsigned int)position));
}

void FM_ControlBinding_valueCaption(int place, int value, struct FM_Text *out)
{
    const int control = stored(place), binding = control < 0 ? FUJIMOD_BINDING_STOCK : READ(fujimod_bindings[control]);
    out->resource = 0;
    out->utf8[0] = 0;
    if (value < 0 || !bindings_action_option_label(binding, (unsigned int)value, out->utf8, sizeof out->utf8)) return;
    /* A checked stock picker draws its own caption resource (the stock text cell). */
    out->resource = bindings_stock_caption_resource(binding, bindings_action_key_at(binding, (unsigned int)value));
}

enum FM_Result FM_ControlBinding_setValue(int place, int position, int value)
{
    const int control = stored(place);
    if (control < 0 || position < 0 || value < 0 || value >= FM_ControlBinding_valueCount(place))
        return FM_Result_REJECTED;
    bindings_position_set(control, (unsigned int)position,
                          bindings_action_key_at(READ(fujimod_bindings[control]), (unsigned int)value));
    FM_NativeSettingsRequestSave(&fujimod_bindings_settings, 0);
    return FM_Result_DONE;
}

#ifndef XPP_ENGINE
/* Selection cardinality is distinct from the shared vocabulary. The host reads
 * declared control actions from FM_modActions and retains the two SNAP FOCUS
 * enrollment records as explicit legacy exceptions. */
static const unsigned int control_choice_contract[]
__attribute__((used, aligned(4), section(".x70mod.walkthrough_binding_choices"))) = {
    0x78574243u, 4, FUJIMOD_BINDING_VALUE_CHOICES,
    FUJIMOD_STOCK_ACTION_COUNT, FUJIMOD_BINDING_STOCK_ACTIONS + 1, FUJIMOD_BINDING_COUNT,
    X70_ACTION_COUNT,
#define CURATED_ACTION_VALUE(id) X70_ACTION_##id,
    FUJIMOD_CURATED_MOD_ACTIONS(CURATED_ACTION_VALUE)
#undef CURATED_ACTION_VALUE
};

/* The key binding choices of each button the rows list, which follow its other
 * functions in this order: (the binding store's number for the control, the
 * binding). */
static const unsigned int key_choice_contract[]
__attribute__((used, aligned(4), section(".x70mod.walkthrough_key_choices"))) = {
    0x78574b43u, 2,
#define KEY_CHOICE(id, binding) FUJIMOD_CONTROL_##id, FUJIMOD_BINDING_##binding,
    FUJIMOD_KEY_CHOICES(KEY_CHOICE)
#undef KEY_CHOICE
};

/* A rows' write reaches the binding store only through bind(), after a menu
 * accepted the function. Publish that function and the controls the rows list
 * to walkthrough tooling; this INFO metadata consumes no camera RAM. */
struct control_apply_contract {
    unsigned int magic, version, callback, count;
    unsigned int controls[sizeof listed];
};
static const struct control_apply_contract control_apply_contract
__attribute__((used, aligned(4), section(".x70mod.walkthrough_binding_apply"))) = {
    0x78574241u, 3, (unsigned int)FM_ControlBinding_setFunction, sizeof listed, {
#define CONTROL_STORED(name, id, row, text, kind) FUJIMOD_CONTROL_##id,
        FUJIMOD_BINDING_MENU_ROWS(CONTROL_STORED)
#undef CONTROL_STORED
    }
};
#endif
