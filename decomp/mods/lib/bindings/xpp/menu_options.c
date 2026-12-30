/* Actions whose values another part of the menu owns: the mods' menu options
 * (menu_options.def) and the camera's custom settings C1-C7. */
#include "x70mod.h"
#include "x70_menu.h"
#include "menu_options.h"
#include "xpp_menu_entries.h"
#include <bindings.generated.h>
#include <string.h>

#ifdef XPP_CONTROLS_DIAL_PAGE
struct menu_option { struct fujimod_action action; const char *identity, *label; };

static const struct fujimod_action_ops option_ops;
static const struct menu_option options[] = {
#define MENU_OPTION(id, identity, label) {{&option_ops, 0}, identity, label},
#include "menu_options.def"
#undef MENU_OPTION
};
enum { OPTIONS = sizeof options / sizeof options[0] };

/* Each option's declaration, looked up by name once: menus ask for every option
 * while they draw. Two tasks may both look one up, and store the same answer. */
static struct xpp_menu_option declared[OPTIONS];
static unsigned int looked_up;
_Static_assert(OPTIONS <= 32, "looked_up has a bit per option");

static int found(const struct fujimod_action *action, struct xpp_menu_option *option)
{
    const unsigned int index = (unsigned int)((const struct menu_option *)action - options);
    if (!(__atomic_load_n(&looked_up, __ATOMIC_ACQUIRE) & 1u << index)) {
        struct xpp_menu_option answer;
        (void)xpp_menu_option_declared(options[index].identity, &answer);
        declared[index] = answer;
        __atomic_fetch_or(&looked_up, 1u << index, __ATOMIC_RELEASE);
    }
    *option = declared[index];
    return xpp_menu_option_visible(option);
}

static unsigned int option_count(const struct fujimod_action *action)
{
    struct xpp_menu_option option;
    return found(action, &option) ? xpp_menu_option_count(&option) : 0;
}
static unsigned int option_key(const struct fujimod_action *action, unsigned int index)
{ return index < option_count(action) ? index : ACTION_VALUE_NONE; }
static int option_allowed(const struct fujimod_action *action, unsigned int key) { return key < option_count(action); }
static unsigned int option_current(const struct fujimod_action *action)
{
    struct xpp_menu_option option;
    const int current = found(action, &option) ? xpp_menu_option_current(&option) : -1;
    return current < 0 ? ACTION_VALUE_NONE : (unsigned int)current;
}
static void option_apply(const struct fujimod_action *action, unsigned int key)
{
    struct xpp_menu_option option;
    if (found(action, &option)) xpp_menu_option_set(&option, key);
}
static void option_caption(const struct fujimod_action *action, unsigned int key, char *out, unsigned int capacity)
{
    struct xpp_menu_option option;
    if (capacity) out[0] = 0;
    if (found(action, &option)) xpp_menu_option_label(&option, key, out, capacity);
}
/* A saved position's text bound (controls.dial). */
enum { OPTION_NAME = 64 };
static const char *option_name(const struct fujimod_action *action, unsigned int key)
{
    static char name[OPTION_NAME];
    option_caption(action, key, name, sizeof name);
    return name[0] ? name : 0;
}
static unsigned int option_named(const struct fujimod_action *action, const char *name)
{
    char label[OPTION_NAME];
    const unsigned int count = option_count(action);
    unsigned int key;
    if (!name || !*name) return ACTION_VALUE_NONE;
    for (key = 0; key < count; ++key) {
        option_caption(action, key, label, sizeof label);
        if (!strcmp(label, name)) return key;
    }
    return ACTION_VALUE_NONE;
}
static const char *option_label(const struct fujimod_action *action)
{ return ((const struct menu_option *)action)->label; }

static const struct fujimod_action_ops option_ops = {
    .count = option_count, .key = option_key, .current = option_current, .allowed = option_allowed,
    .apply = option_apply, .caption = option_caption, .name = option_name, .named = option_named, .label = option_label,
};

/* ---- C1-C7 --------------------------------------------------------------- */

extern void ui_apply_setting(unsigned int setting, unsigned int key);
enum { CUSTOM_SETTINGS = 7 };
/* Loading one is an act, not a state: what is changed after it stays until the
 * control moves to another. */
static unsigned int custom_loaded = ACTION_VALUE_NONE;

static unsigned int custom_count(const struct fujimod_action *action) { (void)action; return CUSTOM_SETTINGS; }
static unsigned int custom_key(const struct fujimod_action *action, unsigned int index)
{ (void)action; return index < CUSTOM_SETTINGS ? index : ACTION_VALUE_NONE; }
static int custom_allowed(const struct fujimod_action *action, unsigned int key)
{ (void)action; return key < CUSTOM_SETTINGS; }
static unsigned int custom_current(const struct fujimod_action *action) { (void)action; return READ(custom_loaded); }
static void custom_apply(const struct fujimod_action *action, unsigned int key)
{
    (void)action;
    WRITE(custom_loaded, key);
    ui_apply_setting(XPP_SETP_CUSTOM_SET_CALL, key);
}
static const char *custom_name(const struct fujimod_action *action, unsigned int key)
{
    static const char *const names[CUSTOM_SETTINGS] = {"C1", "C2", "C3", "C4", "C5", "C6", "C7"};
    (void)action;
    return key < CUSTOM_SETTINGS ? names[key] : 0;
}
static void custom_caption(const struct fujimod_action *action, unsigned int key, char *out, unsigned int capacity)
{
    const char *name = custom_name(action, key);
    unsigned int at = 0;
    if (!capacity) return;
    for (; name && name[at] && at + 1u < capacity; ++at) out[at] = name[at];
    out[at] = 0;
}
static unsigned int custom_named(const struct fujimod_action *action, const char *name)
{
    (void)action;
    return name && name[0] == 'C' && name[1] >= '1' && name[1] <= '7' && !name[2] ?
        (unsigned int)(name[1] - '1') : ACTION_VALUE_NONE;
}
static const char *custom_label(const struct fujimod_action *action) { (void)action; return "CUSTOM SETTING"; }
static const struct fujimod_action_ops custom_ops = {
    .count = custom_count, .key = custom_key, .current = custom_current, .allowed = custom_allowed,
    .apply = custom_apply, .caption = custom_caption, .name = custom_name, .named = custom_named, .label = custom_label,
};
static const struct fujimod_action custom_action = {&custom_ops, 0};

/* ---- Recipes ------------------------------------------------------------- */

/* A card with recipe files (recipes/xpp): its menu row only opens the list, so
 * a dial takes the recipes from there. A position holds a recipe's name. */
extern unsigned int recipes_dial_count(void) __attribute__((weak));
extern const char *recipes_dial_name(unsigned int index) __attribute__((weak));
extern int recipes_dial_current(void) __attribute__((weak));
extern int recipes_dial_load(unsigned int index) __attribute__((weak));

static unsigned int recipe_count(const struct fujimod_action *action) { (void)action; return recipes_dial_count(); }
static unsigned int recipe_key(const struct fujimod_action *action, unsigned int index)
{ return index < recipe_count(action) ? index : ACTION_VALUE_NONE; }
static int recipe_allowed(const struct fujimod_action *action, unsigned int key) { return key < recipe_count(action); }
static unsigned int recipe_current(const struct fujimod_action *action)
{
    const int current = recipes_dial_current();
    (void)action;
    return current < 0 ? ACTION_VALUE_NONE : (unsigned int)current;
}
static void recipe_apply(const struct fujimod_action *action, unsigned int key)
{
    (void)action;
    (void)recipes_dial_load(key);
}
static const char *recipe_name(const struct fujimod_action *action, unsigned int key)
{
    (void)action;
    return recipes_dial_name(key);
}
static void recipe_caption(const struct fujimod_action *action, unsigned int key, char *out, unsigned int capacity)
{
    const char *name = recipe_name(action, key);
    unsigned int at = 0;
    if (!capacity) return;
    for (; name && name[at] && at + 1u < capacity; ++at) out[at] = name[at];
    out[at] = 0;
}
static unsigned int recipe_named(const struct fujimod_action *action, const char *name)
{
    unsigned int key;
    const unsigned int count = recipe_count(action);
    if (!name || !*name) return ACTION_VALUE_NONE;
    for (key = 0; key < count; ++key) {
        const char *candidate = recipe_name(action, key);
        if (candidate && !strcmp(candidate, name)) return key;
    }
    return ACTION_VALUE_NONE;
}
static const char *recipe_label(const struct fujimod_action *action) { (void)action; return "RECIPE"; }
static const struct fujimod_action_ops recipe_ops = {
    .count = recipe_count, .key = recipe_key, .current = recipe_current, .allowed = recipe_allowed,
    .apply = recipe_apply, .caption = recipe_caption, .name = recipe_name, .named = recipe_named, .label = recipe_label,
};
static const struct fujimod_action recipe_action = {&recipe_ops, 0};

const struct fujimod_action *bindings_menu_option(int binding)
{
#define MENU_OPTION(id, identity, label) FUJIMOD_BINDING_##id,
    static const unsigned char bindings[] = {
#include "menu_options.def"
    };
#undef MENU_OPTION
    struct xpp_menu_option option;
    unsigned int i;
    if (binding == FUJIMOD_BINDING_CUSTOM_SETTING) return &custom_action;
    if (binding == FUJIMOD_BINDING_SELECT_RECIPE && recipes_dial_count) return &recipe_action;
    for (i = 0; i < sizeof bindings; ++i)
        if (bindings[i] == binding) return found(&options[i].action, &option) ? &options[i].action : 0;
    return 0;
}
#else
const struct fujimod_action *bindings_menu_option(int binding) { (void)binding; return 0; }
#endif
