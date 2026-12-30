/* The XPP binding engine: the explicit control catalog, the shared controls
 * UI, the shared card codec, button and turn dispatch and the position maps.
 * A declared identity with no registered implementation retains stock input.
 * Stock reads and writes go through the firmware's stock adapter
 * (bindings_stock.h); when a position map reaches stock is the selected
 * scheduling's (bindings_positions.h). */
#include "api.h"
#include "x70mod.h"
#include "fm_event.h"
#include <string.h>
#include "xpp_settings.h"
#include "x70_menu.h"
#include "xpp_stock_ui.h"
#include "fm_input.h"
#include "x70_lifetime.h"
#include "fm_hook.h"
#include "fujimod_bindings.h"
#include "fujimod_actions.h"
#include "fujimod_binding_actions.h"
#include "fujimod_binding_config.h"
#include "fujimod_drive_modes.h"
#include "bindings_catalog.h"
#include <actions.generated.h>
#include "bindings_positions.h"
#include "bindings_stock.h"
#include "fujimod_key_bindings.h"
#include "xpp_menu_context.h"
#include "xpp_menu_entries.h"
#include "button.h"
#include "step.h"
#include "trigger.h"
#include "menu_options.h"

#define KEY_PHASE_PRESS X70_MENU_KEY_PRESS
#define KEY_PHASE_REPEAT X70_MENU_KEY_REPEAT
#define KEY_PHASE_RELEASE X70_MENU_KEY_RELEASE

static settings_controls_dial_t configuration;
static fujimod_binding_t control_actions[FUJIMOD_CONTROL_COUNT];
static const struct xpp_binding_provider *providers[FUJIMOD_BINDING_COUNT];
static struct xpp_binding_button buttons[FUJIMOD_CONTROL_COUNT];
static unsigned int value_button_held[FUJIMOD_CONTROL_COUNT];
volatile int bindings_control_positions[FUJIMOD_CONTROL_COUNT];
#if FUJIMOD_BINDING_HAS_DRIVE
static volatile unsigned int drive_current = ACTION_VALUE_NONE;
static volatile int drive_rec_context;
static volatile int drive_position_pending;
static void apply_drive_position(int restore_stock);
static int sample_drive_position(void);
#endif
static void activate(void);
extern int bindings_trigger_status;
static struct x70_timer hold_timers[FUJIMOD_CONTROL_COUNT];
X70_SHARED volatile int fujimod_bindings[FUJIMOD_CONTROL_COUNT];
X70_SHARED unsigned int bindings_hold_ms = 400, bindings_double_tap_ms = 300;
X70_SHARED int bindings_trigger_status;

/* One checked stock picker per declared action; a saved identity with no
 * implementation (no stock action, no provider) stays stock input. */
static int stock_index(int binding)
{
    unsigned int index;
    for (index = 0; index < FUJIMOD_STOCK_PICKER_COUNT; ++index)
        if (fujimod_stock_actions[index].binding == binding) return (int)index;
    return -1;
}

static const struct fujimod_stock_action *stock_entry(const struct fujimod_action *action)
{ return &fujimod_stock_actions[action - fujimod_stock_action_instances]; }

static unsigned int stock_count(const struct fujimod_action *action)
{ return stock_entry(action)->count; }

static unsigned int stock_key(const struct fujimod_action *action, unsigned int index)
{ return index < stock_count(action) ? stock_entry(action)->values[index].key : ACTION_VALUE_NONE; }

static int stock_allowed(const struct fujimod_action *action, unsigned int key)
{
    unsigned int index;
    for (index = 0; index < stock_count(action); ++index)
        if (stock_entry(action)->values[index].key == key) return 1;
    return 0;
}

static unsigned int stock_current(const struct fujimod_action *action)
{ return bindings_stock_current(stock_entry(action)); }

static void stock_apply(const struct fujimod_action *action, unsigned int key)
{ (void)bindings_stock_apply(stock_entry(action), key); }

static void stock_caption(const struct fujimod_action *action, unsigned int key,
                          char *out, unsigned int capacity)
{
    unsigned int index, length = 0;
    if (!capacity) return;
    out[0] = 0;
    for (index = 0; index < stock_count(action); ++index) {
        const char *caption;
        if (stock_entry(action)->values[index].key != key) continue;
        caption = stock_entry(action)->values[index].text ?
            stock_entry(action)->values[index].text : stock_entry(action)->values[index].name;
        while (length + 1 < capacity && caption[length]) {
            out[length] = caption[length];
            ++length;
        }
        out[length] = 0;
        return;
    }
}

static unsigned int stock_artwork(const struct fujimod_action *action, unsigned int key)
{ (void)action; (void)key; return 0; }

static const char *stock_name(const struct fujimod_action *action, unsigned int key)
{
    unsigned int index;
    for (index = 0; index < stock_count(action); ++index)
        if (stock_entry(action)->values[index].key == key)
            return stock_entry(action)->values[index].name;
    return 0;
}

static unsigned int stock_named(const struct fujimod_action *action, const char *name)
{
    unsigned int index;
    if (!name) return ACTION_VALUE_NONE;
    for (index = 0; index < stock_count(action); ++index)
        if (!strcmp(stock_entry(action)->values[index].name, name))
            return stock_entry(action)->values[index].key;
    return ACTION_VALUE_NONE;
}

static const char *stock_label(const struct fujimod_action *action)
{ return stock_entry(action)->label; }

unsigned int bindings_stock_caption_resource(int binding, unsigned int key)
{
    int index = stock_index(binding);
    unsigned int value;
    if (index < 0) return 0;
    for (value = 0; value < fujimod_stock_actions[index].count; ++value)
        if (fujimod_stock_actions[index].values[value].key == key)
            return fujimod_stock_actions[index].values[value].caption;
    return 0;
}

const struct fujimod_action_ops fujimod_stock_action_ops = {
    stock_count, stock_key, stock_current, stock_allowed, stock_apply, stock_caption,
    stock_artwork, stock_name, stock_named, stock_label
};

#if FUJIMOD_STOCK_LIVE_ACTIONS
/* A live stock action's values come from the stock adapter when they are used
 * (the X-T3's aperture: the attached lens' f-numbers). Keys are the values, and
 * a saved name is the key in decimal. */
static unsigned int live_count(const struct fujimod_action *action)
{
    unsigned int count = bindings_stock_live_count(stock_entry(action));
    /* The editor holds FUJIMOD_BINDING_VALUE_CHOICES values; a longer list is
     * not offered cut short. */
    return count <= FUJIMOD_BINDING_VALUE_CHOICES ? count : 0;
}

static unsigned int live_key(const struct fujimod_action *action, unsigned int index)
{ return index < live_count(action) ? bindings_stock_live_key(stock_entry(action), index) : ACTION_VALUE_NONE; }

/* Any key resolves to the nearest value the body offers now. */
static int live_allowed(const struct fujimod_action *action, unsigned int key)
{ return key != ACTION_VALUE_NONE && live_count(action) != 0; }

static unsigned int live_current(const struct fujimod_action *action)
{ return bindings_stock_live_current(stock_entry(action)); }

static void live_apply(const struct fujimod_action *action, unsigned int key)
{ (void)bindings_stock_live_apply(stock_entry(action), key); }

static void live_caption(const struct fujimod_action *action, unsigned int key,
                         char *out, unsigned int capacity)
{
    if (!capacity) return;
    out[0] = 0;
    bindings_stock_live_caption(stock_entry(action), key, out, capacity);
}

/* The returned name lasts until the next call; callers copy it at once. */
static const char *live_name(const struct fujimod_action *action, unsigned int key)
{
    static char name[11];
    unsigned int at = sizeof name - 1;
    (void)action;
    if (key == ACTION_VALUE_NONE) return 0;
    name[at] = 0;
    do {
        name[--at] = (char)('0' + key % 10);
        key /= 10;
    } while (key);
    return name + at;
}

static unsigned int live_named(const struct fujimod_action *action, const char *name)
{
    unsigned int key = 0, length = 0;
    (void)action;
    if (!name || !name[0]) return ACTION_VALUE_NONE;
    for (; name[length]; ++length) {
        if (length == 9 || name[length] < '0' || name[length] > '9') return ACTION_VALUE_NONE;
        key = key * 10 + (unsigned int)(name[length] - '0');
    }
    return key;
}

const struct fujimod_action_ops fujimod_stock_live_action_ops = {
    live_count, live_key, live_current, live_allowed, live_apply, live_caption,
    stock_artwork, live_name, live_named, stock_label
};
#endif

#if FUJIMOD_BINDING_HAS_DRIVE
#define DRIVE_VALUE(key, name, caption, target) {key, name, caption, target},
struct drive_value { unsigned int key; const char *name, *caption; unsigned char target; };
static const struct drive_value drive_values[] = { FUJIMOD_BINDING_DRIVE_VALUES(DRIVE_VALUE) };
#undef DRIVE_VALUE
/* 1 + the registered mode each stock drive value carries, 0 for none. */
static volatile unsigned char drive_carried[sizeof drive_values / sizeof drive_values[0]];

#define DRIVE_MODE_KEY_FIRST 0x7fff0000u
enum { DRIVE_CALLBACK_CAPACITY = 8 };
struct drive_mode {
    char name[64], caption[64];
    void (*enter)(void);
    void (*leave)(void);
    unsigned int baseline;
    volatile unsigned char entered, planned;
};
struct drive_callback { unsigned char mode, entering; };
static struct drive_mode drive_modes[FUJIMOD_BINDING_DRIVE_MODE_CAPACITY];
static unsigned int drive_mode_count;
static struct drive_callback drive_callbacks[DRIVE_CALLBACK_CAPACITY];
static unsigned int drive_callback_head, drive_callback_count;
static int drive_callback_posted;
static void drive_run_callback(void);

static int drive_mode_name_valid(const char *name)
{
    unsigned int length = 0;
    if (!name || name[0] < 'a' || name[0] > 'z') return 0;
    while (name[length]) {
        char value = name[length];
        if (length >= 63 || !((value >= 'a' && value <= 'z') ||
                              (value >= '0' && value <= '9') || value == '_')) return 0;
        ++length;
    }
    return length != 0;
}

static int drive_caption_valid(const char *caption)
{
    unsigned int length = 0;
    if (!caption) return 0;
    while (caption[length]) {
        unsigned char value = (unsigned char)caption[length];
        if (length >= 63 || value < 0x20 || value > 0x7e) return 0;
        ++length;
    }
    return length != 0;
}

static int drive_mode_index(unsigned int key)
{
    unsigned int index;
    if (key < DRIVE_MODE_KEY_FIRST || key - DRIVE_MODE_KEY_FIRST >= drive_mode_count) return -1;
    index = key - DRIVE_MODE_KEY_FIRST;
    return (int)index;
}

static int drive_mode_index_named(const char *name)
{
    unsigned int index;
    if (!name) return -1;
    for (index = 0; index < drive_mode_count; ++index)
        if (!strcmp(drive_modes[index].name, name)) return (int)index;
    return -1;
}

static int drive_entered_mode(void)
{
    unsigned int index;
    for (index = 0; index < drive_mode_count; ++index)
        if (READ(drive_modes[index].entered) || READ(drive_modes[index].planned)) return (int)index;
    return -1;
}

static void drive_leave_if_unmapped(void);

static int drive_schedule_callback(void)
{
    if (drive_callback_posted) return 1;
    drive_callback_posted = 1;
    if (x70_menu_post(drive_run_callback)) {
        drive_callback_posted = 0;
        bindings_trigger_status = -6;
        return 0;
    }
    return 1;
}

static int drive_queue_callback(unsigned int index, int entering)
{
    struct drive_mode *mode;
    unsigned int tail;
    if (index >= drive_mode_count) return 0;
    mode = &drive_modes[index];
    if ((entering && mode->planned) || (!entering && !mode->planned)) return 1;
    if (drive_callback_count >= DRIVE_CALLBACK_CAPACITY) {
        bindings_trigger_status = -6;
        return 0;
    }
    tail = (drive_callback_head + drive_callback_count) % DRIVE_CALLBACK_CAPACITY;
    drive_callbacks[tail].mode = (unsigned char)index;
    drive_callbacks[tail].entering = (unsigned char)!!entering;
    ++drive_callback_count;
    mode->planned = (unsigned char)!!entering;
    if (drive_schedule_callback()) return 1;
    --drive_callback_count;
    mode->planned = (unsigned char)!entering;
    return 0;
}

static void drive_run_callback(void)
{
    if (drive_callback_count) {
        struct drive_callback callback = drive_callbacks[drive_callback_head];
        struct drive_mode *mode = &drive_modes[callback.mode];
        drive_callback_head = (drive_callback_head + 1) % DRIVE_CALLBACK_CAPACITY;
        --drive_callback_count;
        if (callback.entering) {
            if (!mode->entered) {
                mode->entered = 1;
                mode->enter();
            }
        } else if (mode->entered) {
            mode->leave();
            mode->entered = 0;
        }
    }
    drive_callback_posted = 0;
    if (drive_callback_count) (void)drive_schedule_callback();
}

static unsigned int drive_stock_key(const char *name);

int bindings_drive_mode_register_on(const char *name, const char *caption, const char *baseline,
                                    void (*enter)(void), void (*leave)(void))
{
    unsigned int index, length, key = baseline ? drive_stock_key(baseline) : ACTION_VALUE_NONE;
    if (!drive_mode_name_valid(name) || !drive_caption_valid(caption) || !enter || !leave ||
        key == ACTION_VALUE_NONE)
        return -22;
    for (index = 0; index < sizeof drive_values / sizeof drive_values[0]; ++index)
        if (!strcmp(drive_values[index].name, name)) return -17;
    if (drive_mode_index_named(name) >= 0) return -17;
    if (drive_mode_count >= FUJIMOD_BINDING_DRIVE_MODE_CAPACITY) return -28;
    index = drive_mode_count++;
    for (length = 0; name[length]; ++length) drive_modes[index].name[length] = name[length];
    drive_modes[index].name[length] = 0;
    for (length = 0; caption[length]; ++length) drive_modes[index].caption[length] = caption[length];
    drive_modes[index].caption[length] = 0;
    drive_modes[index].baseline = key;
    drive_modes[index].enter = enter;
    drive_modes[index].leave = leave;
    activate();
    bindings_positions_moved(FUJIMOD_CONTROL_DRIVE_DIAL);
    return 0;
}

int bindings_drive_mode_register(const char *name, const char *caption,
                                 void (*enter)(void), void (*leave)(void))
{ return bindings_drive_mode_register_on(name, caption, "s", enter, leave); }

int bindings_drive_value_carry(const char *value, const char *mode)
{
    unsigned int index;
    int carried = drive_mode_index_named(mode);
    if (!value || (mode && carried < 0)) return -22;
    for (index = 0; index < sizeof drive_values / sizeof drive_values[0]; ++index) {
        if (strcmp(drive_values[index].name, value)) continue;
        if (READ(drive_carried[index]) == (unsigned char)(carried + 1)) return 0;
        WRITE(drive_carried[index], (unsigned char)(carried + 1));
        WRITE(drive_position_pending, 1);
        bindings_positions_moved(FUJIMOD_CONTROL_DRIVE_DIAL);
        return 0;
    }
    return -22;
}

/* The bindings library decides the drive: the dial is remapped, a stock value
 * carries a mode, or a mode is still entered. */
static int drive_mapped(void)
{
    unsigned int index;
    if (READ(fujimod_bindings[FUJIMOD_CONTROL_DRIVE_DIAL]) == FUJIMOD_BINDING_DRIVE ||
        drive_entered_mode() >= 0) return 1;
    for (index = 0; index < sizeof drive_values / sizeof drive_values[0]; ++index)
        if (READ(drive_carried[index])) return 1;
    return 0;
}

/* The drive value of a dial position: its mapping, or stock's own key, and the
 * mode that value carries. */
static unsigned int drive_position_value(unsigned int position)
{
    unsigned int index, key;
    if (position >= fujimod_controls[FUJIMOD_CONTROL_DRIVE_DIAL].count) return ACTION_VALUE_NONE;
    key = READ(fujimod_bindings[FUJIMOD_CONTROL_DRIVE_DIAL]) == FUJIMOD_BINDING_DRIVE ?
        bindings_position_value(FUJIMOD_CONTROL_DRIVE_DIAL, position) :
        fujimod_controls[FUJIMOD_CONTROL_DRIVE_DIAL].keys[position];
    for (index = 0; index < sizeof drive_values / sizeof drive_values[0]; ++index)
        if (drive_values[index].key == key && READ(drive_carried[index]))
            return DRIVE_MODE_KEY_FIRST + READ(drive_carried[index]) - 1;
    return key;
}

static unsigned int drive_count(const struct fujimod_action *action)
{ (void)action; return sizeof drive_values / sizeof drive_values[0] + drive_mode_count; }

static unsigned int drive_key(const struct fujimod_action *action, unsigned int index)
{
    unsigned int stock_count = sizeof drive_values / sizeof drive_values[0];
    (void)action;
    if (index < stock_count) return drive_values[index].key;
    index -= stock_count;
    return index < drive_mode_count ? DRIVE_MODE_KEY_FIRST + index : ACTION_VALUE_NONE;
}

static int drive_value_index(unsigned int key)
{
    unsigned int index;
    for (index = 0; index < sizeof drive_values / sizeof drive_values[0]; ++index)
        if (drive_values[index].key == key) return (int)index;
    return -1;
}

static int drive_physical_key(unsigned int key)
{
    const struct fujimod_control *physical = &fujimod_controls[FUJIMOD_CONTROL_DRIVE_DIAL];
    unsigned int position;
    for (position = 0; position < physical->count; ++position)
        if (physical->keys[position] == key) return 1;
    return 0;
}

static int drive_allowed(const struct fujimod_action *action, unsigned int key)
{
    int index = drive_value_index(key);
    (void)action;
    return (index >= 0 && drive_values[index].target) || drive_mode_index(key) >= 0;
}

static unsigned int drive_current_value(const struct fujimod_action *action)
{ (void)action; return READ(drive_current); }

/* A drive dial position posted as the scanner's press of it, through the one stock key
 * injector, which tells the event it delivers from a physical turn. */
static int drive_post(unsigned int key)
{
    if ((!drive_allowed(0, key) && !drive_physical_key(key)) || xpp_stock_key_post(key, 0)) return 0;
    WRITE(drive_current, key);
    return 1;
}

static unsigned int drive_stock_key(const char *name)
{
    unsigned int index;
    for (index = 0; index < sizeof drive_values / sizeof drive_values[0]; ++index)
        if (!strcmp(drive_values[index].name, name)) return drive_values[index].key;
    return ACTION_VALUE_NONE;
}

static int drive_request(unsigned int key)
{
    int current_mode = drive_mode_index(READ(drive_current));
    int target_mode = drive_mode_index(key);
    unsigned int index;
    if (target_mode < 0 && !drive_allowed(0, key) && !drive_physical_key(key)) return 0;
    if (target_mode >= 0 && drive_modes[target_mode].planned && current_mode == target_mode)
        return 1;
    /* Also a mode a quick turn passed over, whose entry is still queued. */
    for (index = 0; index < drive_mode_count; ++index)
        if ((int)index != target_mode && !drive_queue_callback(index, 0)) return 0;
    if (target_mode >= 0) {
        if (!drive_post(drive_modes[target_mode].baseline)) return 0;
        if (!drive_queue_callback((unsigned int)target_mode, 1)) return 0;
        WRITE(drive_current, key);
        return 1;
    }
    if (!drive_post(key)) return 0;
    return 1;
}

static void drive_apply(const struct fujimod_action *action, unsigned int key)
{ (void)action; (void)drive_request(key); }

static void drive_caption(const struct fujimod_action *action, unsigned int key,
                          char *out, unsigned int capacity)
{
    unsigned int index, length = 0;
    (void)action;
    if (!capacity) return;
    out[0] = 0;
    for (index = 0; index < drive_count(action); ++index) {
        const char *caption = index < sizeof drive_values / sizeof drive_values[0] ?
            drive_values[index].caption : drive_modes[index - sizeof drive_values / sizeof drive_values[0]].caption;
        if (drive_key(action, index) != key) continue;
        while (length + 1 < capacity && caption[length]) {
            out[length] = caption[length];
            ++length;
        }
        out[length] = 0;
        return;
    }
}

static unsigned int drive_artwork(const struct fujimod_action *action, unsigned int key)
{ (void)action; (void)key; return 0; }

static const char *drive_name(const struct fujimod_action *action, unsigned int key)
{
    unsigned int index;
    int mode;
    (void)action;
    for (index = 0; index < sizeof drive_values / sizeof drive_values[0]; ++index)
        if (drive_values[index].key == key) return drive_values[index].name;
    mode = drive_mode_index(key);
    if (mode >= 0) return drive_modes[mode].name;
    return 0;
}

static unsigned int drive_named(const struct fujimod_action *action, const char *name)
{
    unsigned int index;
    if (!name) return ACTION_VALUE_NONE;
    for (index = 0; index < drive_count(action); ++index)
        if (!strcmp(drive_name(action, drive_key(action, index)), name))
            return drive_key(action, index);
    return ACTION_VALUE_NONE;
}

static const char *drive_label(const struct fujimod_action *action)
{ (void)action; return "DRIVE"; }

static const struct fujimod_action_ops drive_ops = {
    drive_count, drive_key, drive_current_value, drive_allowed, drive_apply,
    drive_caption, drive_artwork, drive_name, drive_named, drive_label
};
static const struct fujimod_action drive_action = {&drive_ops, 0};

int bindings_drive_mode_active(const char *name)
{
    int index = drive_mode_index_named(name);
    int position;
    if (index < 0 || !READ(drive_modes[index].entered)) return 0;
    position = READ(bindings_control_positions[FUJIMOD_CONTROL_DRIVE_DIAL]);
    if (position < 0 || position >= (int)fujimod_controls[FUJIMOD_CONTROL_DRIVE_DIAL].count)
        return 0;
    return drive_position_value((unsigned int)position) ==
        DRIVE_MODE_KEY_FIRST + (unsigned int)index;
}

int bindings_drive_dial_position(void)
{
    int position = READ(bindings_control_positions[FUJIMOD_CONTROL_DRIVE_DIAL]);
    return position >= 0 && position < (int)fujimod_controls[FUJIMOD_CONTROL_DRIVE_DIAL].count ?
        position : -1;
}

static void drive_leave_if_unmapped(void)
{
    unsigned int index;
    for (index = 0; index < drive_mode_count; ++index)
        if (!bindings_drive_mode_active(drive_modes[index].name)) (void)drive_queue_callback(index, 0);
}
#else
int bindings_drive_mode_register_on(const char *name, const char *caption, const char *baseline,
                                    void (*enter)(void), void (*leave)(void))
{
    (void)baseline;
    return bindings_drive_mode_register(name, caption, enter, leave);
}

int bindings_drive_value_carry(const char *value, const char *mode)
{
    (void)value;
    (void)mode;
    return -95;  /* ENOTSUP */
}

int bindings_drive_mode_register(const char *name, const char *caption,
                                  void (*enter)(void), void (*leave)(void))
{
    (void)name;
    (void)caption;
    (void)enter;
    (void)leave;
    return -95;  /* ENOTSUP */
}

int bindings_drive_mode_active(const char *name)
{ (void)name; return 0; }

int bindings_drive_dial_position(void)
{ return -1; }
#endif

static int declared(int binding)
{
    switch (binding) {
#define CASE(id) case FUJIMOD_BINDING_##id: return 1;
    FUJIMOD_XPP_PROVIDER_ACTIONS(CASE)
#undef CASE
    default: return 0;
    }
}

static int binding_declared(int binding)
{
    return (FUJIMOD_BINDING_HAS_DRIVE && binding == FUJIMOD_BINDING_DRIVE) ||
        stock_index(binding) >= 0 || declared(binding) || bindings_menu_option(binding) != 0 ||
        bindings_key_control(binding) >= 0;
}

static fujimod_binding_t *configured_action(int control)
{
    return control >= 0 && control < FUJIMOD_CONTROL_COUNT ? &control_actions[control] : 0;
}

static bool *configured_action_selected(int control)
{
    switch (control) {
#define CASE(id, name) case FUJIMOD_CONTROL_##id: return &configuration.name.action_selected;
    FUJIMOD_BUTTON_FIELDS(CASE)
#undef CASE
    default: return 0;
    }
}

static int same_name(const char *left, const char *right)
{
    if (!left || !right) return 0;
    while (*left && *left == *right) { ++left; ++right; }
    return *left == *right;
}

static const char *control_name(int control)
{
    switch (control) {
#define CASE(id, name) case FUJIMOD_CONTROL_##id: return #name;
    FUJIMOD_CONTROL_FIELDS(CASE)
#undef CASE
    default: return 0;
    }
}

static int button_control_declared(const char *name)
{
    unsigned int control;
    if (!name || !*name) return 0;
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control)
        if (fujimod_controls[control].kind == FUJIMOD_CONTROL_BUTTON &&
            same_name(control_name((int)control), name)) return 1;
    return 0;
}

static const struct xpp_binding_provider *default_provider(int control)
{
    const char *name = control_name(control);
    int binding;
    if (!name) return 0;
    for (binding = FUJIMOD_BINDING_STOCK_ACTIONS + 1;
         binding < FUJIMOD_BINDING_COUNT; ++binding)
        if (providers[binding] &&
            same_name(providers[binding]->default_control, name))
            return providers[binding];
    return 0;
}

static int control_for_key(unsigned int key)
{
    switch (key) {
#define CASE(id, code) case code: return FUJIMOD_CONTROL_##id;
    FUJIMOD_CONTROL_KEY_ROWS(CASE)
#undef CASE
    default: return -1;
    }
}

const struct fujimod_action *bindings_action(int binding)
{
    int index = stock_index(binding);
    if (index >= 0) return &fujimod_stock_action_instances[index];
#if FUJIMOD_BINDING_HAS_DRIVE
    if (binding == FUJIMOD_BINDING_DRIVE) return &drive_action;
#endif
    /* A menu option lists its values, which a dial's positions hold; a provider
     * of the same value only steps it. */
    const struct fujimod_action *option = bindings_menu_option(binding);
    if (option) return option;
    return declared(binding) && providers[binding] ? providers[binding]->action : 0;
}

/* The provider that runs a binding's presses, 0 where its action lists values. */
static const struct xpp_binding_provider *running_provider(int binding, const struct fujimod_action *action)
{
    return declared(binding) && providers[binding] && providers[binding]->action == action ? providers[binding] : 0;
}

/* The shared controls editor's reads, answered from the record a declared
 * provider keeps. */
int bindings_action_enrolled(int binding)
{ return bindings_action(binding) != 0; }

int bindings_action_present(int binding)
{ return bindings_action(binding) != 0; }

int bindings_action_label(int binding, char *out, unsigned int capacity)
{
    const struct fujimod_action *action = bindings_action(binding);
    const char *label = action_label(action);
    unsigned int index = 0;
    if (!out || !capacity) return 0;
    out[0] = 0;
    if (!action) return 0;
    while (index + 1 < capacity && label[index]) {
        out[index] = label[index];
        ++index;
    }
    out[index] = 0;
    return 1;
}

int bindings_action_press_label(int binding, char *out, unsigned int capacity)
{
    static const char next[] = "NEXT ";
    if (capacity <= sizeof next || !action_count(bindings_action(binding)))
        return bindings_action_label(binding, out, capacity);
    memcpy(out, next, sizeof next - 1u);
    return bindings_action_label(binding, out + sizeof next - 1u, capacity - (sizeof next - 1u));
}

unsigned int bindings_action_options(int binding)
{ return action_count(bindings_action(binding)); }

unsigned int bindings_action_key_at(int binding, unsigned int index)
{ return action_key(bindings_action(binding), index); }

int bindings_action_option_label(int binding, unsigned int index,
                                 char *out, unsigned int capacity)
{
    const struct fujimod_action *action = bindings_action(binding);
    if (!out || !capacity) return 0;
    if (!action) {
        out[0] = 0;
        return 0;
    }
    action_caption(action, action_key(action, index), out, capacity);
    return 1;
}

int bindings_action_current_index(int binding)
{
    const struct fujimod_action *action = bindings_action(binding);
    return action ? action_index(action, action_current(action)) : -1;
}

int bindings_action_option_allowed(int binding, unsigned int index)
{
    const struct fujimod_action *action = bindings_action(binding);
    return action && action_allowed(action, action_key(action, index));
}

int bindings_action_index(int binding, unsigned int key)
{
    const struct fujimod_action *action = bindings_action(binding);
    return action ? action_index(action, key) : -1;
}

#define CONTROL_TIMER(id, name) \
    static void hold_notify_##name(void) \
    { xpp_binding_button_notify(&buttons[FUJIMOD_CONTROL_##id], \
                                x70_menu_rec_without_active_menu()); } \
    static void hold_due_##name(void) \
    { \
        if (xpp_binding_button_due(&buttons[FUJIMOD_CONTROL_##id]) && \
            x70_menu_post(hold_notify_##name)) bindings_trigger_status = -5; \
    } \
    static int hold_arm_##name(void) \
    { \
        int result = x70_timer_start(&hold_timers[FUJIMOD_CONTROL_##id], \
                                     X70_TIMER_ONESHOT, bindings_hold_ms, hold_due_##name); \
        if (result) bindings_trigger_status = result; \
        return result; \
    }
FUJIMOD_BUTTON_FIELDS(CONTROL_TIMER)
#undef CONTROL_TIMER

static int (*const hold_arm[FUJIMOD_CONTROL_COUNT])(void) = {
#define CONTROL_ARM(id, name) [FUJIMOD_CONTROL_##id] = hold_arm_##name,
    FUJIMOD_BUTTON_FIELDS(CONTROL_ARM)
#undef CONTROL_ARM
};

static void activate(void)
{
    unsigned int control;
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control) {
        fujimod_binding_t *action = configured_action((int)control);
        bool *selected_by_user = configured_action_selected((int)control);
        fujimod_binding_t selected;
        const struct xpp_binding_provider *provider;
        if (!action) continue;
        selected = *action;
        if (selected == FUJIMOD_BINDING_STOCK &&
            (!selected_by_user || !*selected_by_user) &&
            (provider = default_provider((int)control)))
            selected = (fujimod_binding_t)provider->binding;
        if (!bindings_action(selected) && !bindings_key_allowed((int)control, selected))
            selected = FUJIMOD_BINDING_STOCK;
        fujimod_binding_t previous = (fujimod_binding_t)READ(fujimod_bindings[control]);
        /* A drive dial that carries DRIVE modes has its own way back to REC
         * (drive_position_pending). Handing stock its physical notch as well would leave a
         * carried mode entered while stock is in the notch's own drive. */
        int position_changed = fujimod_controls[control].kind == FUJIMOD_CONTROL_POSITION &&
            !(FUJIMOD_BINDING_HAS_DRIVE && control == FUJIMOD_CONTROL_DRIVE_DIAL) &&
            selected != previous;
        if (position_changed && previous == FUJIMOD_BINDING_STOCK) {
            int position = bindings_stock_takeover(
                (int)control, READ(bindings_control_positions[control]));
            if (position >= 0 && READ(bindings_control_positions[control]) < 0)
                WRITE(bindings_control_positions[control], position);
        }
        WRITE(fujimod_bindings[control], selected);
        /* Publish the binding before its pending work. Decode can run on the
         * settings thread while a previously queued callback runs on UI. */
        if (position_changed)
            bindings_positions_published((int)control, selected == FUJIMOD_BINDING_STOCK);
    }
}

#if defined(XPP_TARGET) && defined(__arm__)
#pragma GCC push_options
#pragma GCC target("general-regs-only")
#endif
static void actions_from_configuration(void)
{
#define COPY_IN(id, name) control_actions[FUJIMOD_CONTROL_##id] = configuration.name.action;
    FUJIMOD_CONTROL_FIELDS(COPY_IN)
#undef COPY_IN
}
#if defined(XPP_TARGET) && defined(__arm__)
#pragma GCC pop_options
#endif

static void configuration_from_actions(void)
{
#define COPY_OUT(id, name) configuration.name.action = control_actions[FUJIMOD_CONTROL_##id];
    FUJIMOD_CONTROL_FIELDS(COPY_OUT)
#undef COPY_OUT
}

int bindings_xpp_register_provider(const struct xpp_binding_provider *provider)
{
    int binding;
    if (!provider || !declared(provider->binding) || !provider->action ||
        !action_label(provider->action)[0] || action_count(provider->action) ||
        !provider->trigger.permitted || !provider->trigger.invoke ||
        (provider->trigger.hold && !provider->trigger.phase) || providers[provider->binding]) return -22;
    if (provider->default_control) {
        if (!button_control_declared(provider->default_control)) return -22;
        for (binding = FUJIMOD_BINDING_STOCK_ACTIONS + 1;
             binding < FUJIMOD_BINDING_COUNT; ++binding)
            if (providers[binding] &&
                same_name(providers[binding]->default_control, provider->default_control))
                return -22;
    }
    providers[provider->binding] = provider;
    activate();
    return 0;
}

/* The value a step starts from: a live action's last request while stock has
 * not yet reported it. */
static unsigned int step_origin(const struct fujimod_action *action)
{
#if FUJIMOD_STOCK_LIVE_ACTIONS
    if (action->ops == &fujimod_stock_live_action_ops)
        return bindings_stock_live_origin(stock_entry(action));
#endif
    return action_current(action);
}

/* Apply one step's value: a stock action answers whether stock took it
 * (bindings_stock.h); any other action's allowed value is taken. */
static int step_apply(int binding, const struct fujimod_action *action, unsigned int key)
{
    if (stock_index(binding) < 0) return action_apply(action, key);
    if (!action_allowed(action, key)) return 0;
#if FUJIMOD_STOCK_LIVE_ACTIONS
    if (action->ops == &fujimod_stock_live_action_ops)
        return bindings_stock_live_apply(stock_entry(action), key);
#endif
    return bindings_stock_apply(stock_entry(action), key);
}

static void action_step(int binding, int direction, enum xpp_step_input input)
{
    const struct fujimod_action *action = bindings_action(binding);
    const struct xpp_binding_provider *provider = running_provider(binding, action);
    if (!x70_menu_rec_without_active_menu() || !direction) return;
    if (action_count(action)) {
        /* A value the stock adapter reports refused is passed over, as the
         * core engine's bindings_action_step does; an action stock takes no
         * value of now is left alone. */
        const int count = (int)action_count(action);
        int next = action_index(action, step_origin(action)), tries;
        if (stock_index(binding) >= 0 && !bindings_stock_settable(stock_entry(action))) return;
        for (tries = 0; tries < count; ++tries) {
            next = xpp_binding_step(next, count, direction, action->directional, input);
            if (next < 0) return;
            if (step_apply(binding, action, action_key(action, (unsigned int)next))) return;
        }
    } else if (provider && direction > 0 && provider->trigger.permitted()) {
        provider->trigger.invoke();
    }
}

void bindings_action_step(int binding, int direction) { action_step(binding, direction, XPP_STEP_TURN); }

/* The X-Processor 4 build (the X-T3) names its buttons' actions without NEXT,
 * and a press there stops at the end of a numeric list as a turn does. */
void bindings_action_press(int binding)
{
#ifdef XPP_TARGET
    action_step(binding, 1, XPP_STEP_PRESS);
#else
    action_step(binding, 1, XPP_STEP_TURN);
#endif
}

int bindings_action_open(int binding)
{
    return action_count(bindings_action(binding)) ? -95 : -22;
}

struct bindings_config_view bindings_config(int control)
{
    struct bindings_config_view view = {0};
#define POSITION_FIELD(id, name) case FUJIMOD_CONTROL_##id: \
        view.action = &control_actions[FUJIMOD_CONTROL_##id]; \
        view.position_count = &configuration.name.positions.n; \
        view.positions = configuration.name.positions.items; \
        break;
#define BUTTON_FIELD(id, name) case FUJIMOD_CONTROL_##id: \
        view.action = &control_actions[FUJIMOD_CONTROL_##id]; \
        break;
#define TURNING_FIELD BUTTON_FIELD
    switch (control) {
        FUJIMOD_POSITION_FIELDS(POSITION_FIELD)
        FUJIMOD_BUTTON_FIELDS(BUTTON_FIELD)
        FUJIMOD_TURNING_FIELDS(TURNING_FIELD)
    }
#undef POSITION_FIELD
#undef BUTTON_FIELD
#undef TURNING_FIELD
    return view;
}

unsigned int bindings_position_value(int control, unsigned int position)
{
    struct bindings_config_view config;
    const struct fujimod_action *action;
    int binding;
    if (control < 0 || control >= FUJIMOD_CONTROL_COUNT ||
        fujimod_controls[control].kind != FUJIMOD_CONTROL_POSITION ||
        position >= fujimod_controls[control].count) return ACTION_VALUE_NONE;
    binding = READ(fujimod_bindings[control]);
    action = bindings_action(binding);
    config = bindings_config(control);
    if (!action_count(action) || !config.position_count) return ACTION_VALUE_NONE;
    if (position < *config.position_count) {
        unsigned int saved = action_named(action, config.positions[position]);
        if (saved != ACTION_VALUE_NONE) return saved;
        /* A recipe or ratio that is gone, or not read from the card yet: the position does nothing. */
        if (config.positions[position][0] && bindings_menu_option(binding))
            return ACTION_VALUE_NONE;
    }
#if FUJIMOD_BINDING_HAS_DRIVE
    if (control == FUJIMOD_CONTROL_DRIVE_DIAL)
        return fujimod_controls[control].keys[position];
#endif
    return bindings_stock_position_default(control, position, binding, action);
}

/* What an action does not offer as a choice, a position can still have as its
 * own: ADV. 1 and ADV. 2 on the drive dial. */
static int position_own_key(int control, unsigned int position, unsigned int key)
{
#if FUJIMOD_BINDING_HAS_DRIVE
    return control == FUJIMOD_CONTROL_DRIVE_DIAL && READ(fujimod_bindings[control]) == FUJIMOD_BINDING_DRIVE &&
        fujimod_controls[control].keys[position] == key;
#else
    (void)control; (void)position; (void)key;
    return 0;
#endif
}

void bindings_position_set(int control, unsigned int position, unsigned int key)
{
    struct bindings_config_view config;
    const struct fujimod_action *action;
    unsigned int index;
    if (control < 0 || control >= FUJIMOD_CONTROL_COUNT ||
        fujimod_controls[control].kind != FUJIMOD_CONTROL_POSITION ||
        position >= fujimod_controls[control].count) return;
    action = bindings_action(READ(fujimod_bindings[control]));
    config = bindings_config(control);
    if (!action_count(action) || !config.position_count || !config.positions ||
        !(action_allowed(action, key) || position_own_key(control, position, key))) return;
    for (index = (unsigned int)*config.position_count;
         index < fujimod_controls[control].count; ++index) {
        const char *name = action_name(action, bindings_position_value(control, index));
        unsigned int offset = 0;
        if (name)
            while (offset < 63 && name[offset]) {
                config.positions[index][offset] = name[offset];
                ++offset;
            }
        config.positions[index][offset] = 0;
    }
    *config.position_count = fujimod_controls[control].count;
    {
        const char *name = action_name(action, key);
        unsigned int offset = 0;
        if (name)
            while (offset < 63 && name[offset]) {
                config.positions[position][offset] = name[offset];
                ++offset;
            }
        config.positions[position][offset] = 0;
    }
#if FUJIMOD_BINDING_HAS_DRIVE
    if (control == FUJIMOD_CONTROL_DRIVE_DIAL) {
        if (READ(bindings_control_positions[control]) == (int)position)
            WRITE(drive_position_pending, 1);
        drive_leave_if_unmapped();
    }
#endif
    if (READ(bindings_control_positions[control]) == (int)position)
        bindings_positions_value_set(control);
}

void fujimod_binding_set(int control, int binding)
{
    fujimod_binding_t *action = configured_action(control);
    struct bindings_config_view config;
    bool *selected_by_user = configured_action_selected(control);
    if (!action || (binding != FUJIMOD_BINDING_STOCK && !binding_declared(binding))) return;
    if (bindings_key_control(binding) >= 0 && !bindings_key_allowed(control, binding)) return;
    config = bindings_config(control);
    if (*action != (fujimod_binding_t)binding && config.position_count)
        *config.position_count = 0;
    *action = (fujimod_binding_t)binding;
    if (selected_by_user) *selected_by_user = true;
    activate();
#if FUJIMOD_BINDING_HAS_DRIVE
    if (control == FUJIMOD_CONTROL_DRIVE_DIAL) {
        if (READ(bindings_control_positions[control]) >= 0)
            WRITE(drive_position_pending, 1);
        drive_leave_if_unmapped();
    }
#endif
    bindings_stock_bindings_changed(control);
    bindings_positions_rebound();
    /* Each button owns any press it already accepted, even after reassignment. */
}

static const struct xpp_binding_provider *native_fn_provider(unsigned int key)
{
    const struct xpp_menu_item *item = xpp_menu_direct_fn_item(key);
    int binding;
    if (!item) return 0;
    for (binding = FUJIMOD_BINDING_STOCK_ACTIONS + 1;
         binding < FUJIMOD_BINDING_COUNT; ++binding)
        if (providers[binding] && providers[binding]->fn_item == item)
            return providers[binding];
    /* A declared command's record is written by the build and names its
     * action; one with a hold (fm_control_hold.h) takes the whole press. */
    if (!item->fn_action_identity) return 0;
    binding = (int)fujimod_binding_from_name(x70_action_name((x70_action_t)item->fn_action_identity));
    if (binding > FUJIMOD_BINDING_STOCK_ACTIONS && binding < FUJIMOD_BINDING_COUNT &&
        providers[binding] && providers[binding]->trigger.hold)
        return providers[binding];
    return 0;
}

/* lib/menu's x70_menu_key_reassigned: a button bound to an action or to a mod
 * trigger takes its own presses on the shooting display (filter), so a
 * presenter registered later (the X-T3 Focal Q page) leaves them to it. */
static int key_reassigned(unsigned int code)
{
    int control = control_for_key(code), binding;
    if (control < 0 || fujimod_controls[control].kind != FUJIMOD_CONTROL_BUTTON) return 0;
    binding = READ(fujimod_bindings[control]);
    return bindings_action(binding) || (declared(binding) && providers[binding]) ||
        bindings_key_allowed(control, binding);
}

/* One event of a button control: its provider's press lifetime, or one step of its value action per press. */
static int button_key(int control, unsigned int code, unsigned int phase, int context, int binding,
                      const struct fujimod_action *action, const struct xpp_binding_provider *provider)
{
    if (!action && context && phase == KEY_PHASE_PRESS && !buttons[control].lifetime.held)
        provider = native_fn_provider(code);
    if (fujimod_controls[control].press_only) {
        if (provider) return xpp_binding_button_press_only(phase, context, &provider->trigger);
        if (!context || !action_count(action)) return 0;
        if (phase == KEY_PHASE_PRESS) bindings_action_press(binding);
        return 1;
    }
    if (xpp_binding_button_event(&buttons[control], code, phase, provider != 0,
        context, provider ? &provider->trigger : 0, hold_arm[control])) return 1;
    if (action_count(action)) {
        if (value_button_held[control]) {
            if (phase == KEY_PHASE_RELEASE) WRITE(value_button_held[control], 0);
            return 1;
        }
        if (!context || phase != KEY_PHASE_PRESS) return 0;
        WRITE(value_button_held[control], 1);
        bindings_action_press(binding);
        return 1;
    }
    return 0;
}

int bindings_stock_shooting(void)
{ return x70_menu_rec_without_active_menu(); }

int bindings_stock_quick_menu_open(void)
{
    extern volatile unsigned char ui_mode;
    return ui_mode == MODE_REC && xpp_menu_quick_screen_open();
}

/* No body of this generation offers Q in FUNCTION (Fn) SETTING. */
int bindings_stock_fn_quick_menu(unsigned int code)
{
    (void)code;
    return 0;
}

static int filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    int control = control_for_key(code);
    int binding;
    int context = x70_menu_rec_without_active_menu();
    const struct fujimod_control *physical;
    const struct fujimod_action *action;
    const struct xpp_binding_provider *provider;
#if FUJIMOD_BINDING_HAS_DRIVE
    int previous_context = READ(drive_rec_context);
#endif
    if (!context) {
        unsigned int i;
        for (i = 0; i < FUJIMOD_CONTROL_COUNT; ++i)
            xpp_binding_button_cancel(&buttons[i]);
#if FUJIMOD_BINDING_HAS_DRIVE
        WRITE(drive_rec_context, 0);
    } else {
        WRITE(drive_rec_context, 1);
        if (!previous_context) {
            int pending = READ(drive_position_pending);
            int drive_position = sample_drive_position();
            WRITE(drive_position_pending, 0);
            if (drive_position >= 0 &&
                (control != FUJIMOD_CONTROL_DRIVE_DIAL ||
                 operation == FUJIMOD_BINDING_STOCK_REFRESH || phase != KEY_PHASE_PRESS))
                apply_drive_position(pending);
        }
#endif
    }
    bindings_positions_input(context);
    if (control < 0) return 0;
    physical = &fujimod_controls[control];
    binding = READ(fujimod_bindings[control]);
    action = bindings_action(binding);
    provider = running_provider(binding, action);
    if (physical->kind == FUJIMOD_CONTROL_BUTTON) {
        if (bindings_key_allowed(control, binding) &&
            !buttons[control].lifetime.held && !value_button_held[control])
            return bindings_key_answer(binding, phase == KEY_PHASE_PRESS);
        return button_key(control, code, phase, context, binding, action, provider);
    }
    if (physical->kind == FUJIMOD_CONTROL_POSITION) {
        unsigned int position;
        for (position = 0; position < physical->count; ++position)
            if (physical->keys[position] == code) break;
        if (position == physical->count) {
            /* A native notch (a key row of the control with no saved position, such as
             * the X-T3 drive dial's movie notch) is never reassigned: stock routes it,
             * and the engine tracks no notch while the dial rests there. */
            if (phase == KEY_PHASE_PRESS && operation != FUJIMOD_BINDING_STOCK_REFRESH &&
                !xpp_stock_key_event_injected())
                WRITE(bindings_control_positions[control], -1);
            return 0;
        }
#if FUJIMOD_BINDING_HAS_DRIVE
        if (control == FUJIMOD_CONTROL_DRIVE_DIAL) {
            unsigned int value;
            int mapped = drive_mapped();
            /* A stock refresh can carry the same code as a physical turn. Its
             * argument identifies it without consulting the current mapping. */
            if (operation == FUJIMOD_BINDING_STOCK_REFRESH) return 0;
            if (phase == KEY_PHASE_PRESS && xpp_stock_key_event_injected()) return 0;
            if (!mapped || !context) {
                if (phase == KEY_PHASE_PRESS) {
                    int previous = READ(bindings_control_positions[control]);
                    WRITE(bindings_control_positions[control], (int)position);
                    /* Stock receives this turn immediately. Its mode is
                     * current even if a mod's leave callback is still owed. */
                    if (!mapped || previous != (int)position ||
                        drive_entered_mode() < 0)
                        WRITE(drive_current, code);
                }
                return 0;
            }
            if (phase == KEY_PHASE_PRESS) WRITE(bindings_control_positions[control], (int)position);
            value = drive_position_value(position);
            if (value == code || !drive_allowed(&drive_action, value)) {
                if (phase == KEY_PHASE_PRESS && drive_mode_index(READ(drive_current)) >= 0)
                    return drive_request(code) ? 1 : 0;
                if (phase == KEY_PHASE_PRESS) WRITE(drive_current, code);
                return 0;
            }
            if (phase == KEY_PHASE_PRESS && value != READ(drive_current))
                return drive_request(value) ? 1 : 0;
            return 1;
        }
#endif
        {
            int previous = READ(bindings_control_positions[control]);
            /* Stock's repost of the notch it reads and the notch keys posted through
             * xpp_stock_key_post (stock's re-read on a remap) are not turns: they go to stock. */
            if (operation == FUJIMOD_BINDING_STOCK_REFRESH || xpp_stock_key_event_injected()) return 0;
            if (phase == KEY_PHASE_PRESS) bindings_stock_turn(control);
            if (phase == KEY_PHASE_PRESS) WRITE(bindings_control_positions[control], (int)position);
            if (!action) return 0;
            if (!context && phase == KEY_PHASE_PRESS && action_count(action))
                bindings_positions_moved(control);
            if ((phase == KEY_PHASE_PRESS || phase == KEY_PHASE_REPEAT) && context) {
                if (action_count(action)) {
                    unsigned int value = bindings_position_value(control, position);
                    if (value != ACTION_VALUE_NONE && action_current(action) != value)
                        action_apply(action, value);
                } else if (previous != (int)position) {
                    bindings_action_step(binding, 1);
                }
            }
            return 1;
        }
    }
    if (!action) return 0;
    if (physical->kind == FUJIMOD_CONTROL_TURNING &&
        (code == physical->decrease || code == physical->increase)) {
        if (!context) return 0;
        if (context && phase != KEY_PHASE_RELEASE)
            bindings_action_step(binding, code == physical->increase ? 1 : -1);
        return 1;
    }
    return 0;
}

#if FUJIMOD_BINDING_HAS_DRIVE
static int sample_drive_position(void)
{
    int position = READ(bindings_control_positions[FUJIMOD_CONTROL_DRIVE_DIAL]);
    if (position >= 0) return position;
    /* The native bitmap can contain a remapped key after the first input. */
    position = bindings_stock_position(FUJIMOD_CONTROL_DRIVE_DIAL);
    WRITE(bindings_control_positions[FUJIMOD_CONTROL_DRIVE_DIAL], position);
    return position;
}
#endif

#if FUJIMOD_BINDING_HAS_DRIVE
static void apply_drive_position(int restore_stock)
{
    const struct fujimod_control *physical = &fujimod_controls[FUJIMOD_CONTROL_DRIVE_DIAL];
    int mapped = drive_mapped();
    int position;
    unsigned int value;
    if (!x70_menu_rec_without_active_menu()) return;
    /* A mode entered earlier stays entered across menus and playback; leave it here
     * only when the dial (moved outside REC) or the binding no longer selects it. */
    drive_leave_if_unmapped();
    if (!mapped && !restore_stock) return;
    position = READ(bindings_control_positions[FUJIMOD_CONTROL_DRIVE_DIAL]);
    if (position < 0 || position >= physical->count) return;
    value = drive_position_value((unsigned int)position);
    if (!drive_allowed(&drive_action, value)) value = physical->keys[position];
    if (value != READ(drive_current)) (void)drive_request(value);
}
#endif

/* The drive dial's part of a position pass: a stock drive value can carry a
 * mode while the dial itself has no binding. */
void bindings_positions_apply_drive(void)
{
#if FUJIMOD_BINDING_HAS_DRIVE
    if (READ(drive_position_pending) || drive_mapped()) {
        int restore_stock = READ(drive_position_pending);
        WRITE(drive_position_pending, 0);
        (void)sample_drive_position();
        apply_drive_position(restore_stock);
    }
#endif
}

static int decode(const char *text, int length)
{
    static settings_controls_dial_t candidate;
#if FUJIMOD_BINDING_POSITION_COUNT
    unsigned int position;
#endif
    if (json_parse_settings_controls_dial_with_len(text, length, &candidate) ||
        candidate.version != 3) return -22;
    /* Every physical position map uses the selected stock picker's checked
     * names. An empty name, a position never given a value, is no error. */
#define VALIDATE_POSITION(id, name) \
    { \
        int binding = candidate.name.action; \
        const struct fujimod_action *action = bindings_action(binding); \
        if (action && stock_index(binding) >= 0) \
            for (position = 0; position < candidate.name.positions.n; ++position) \
                if (candidate.name.positions.items[position][0] && \
                    action_named(action, candidate.name.positions.items[position]) == \
                        ACTION_VALUE_NONE) return -22; \
    }
    FUJIMOD_POSITION_FIELDS(VALIDATE_POSITION)
#undef VALIDATE_POSITION
    configuration = candidate;
    actions_from_configuration();
    bindings_hold_ms = configuration.hold_ms;
    bindings_double_tap_ms = configuration.double_tap_ms;
    activate();
#if FUJIMOD_BINDING_HAS_DRIVE
    if (READ(bindings_control_positions[FUJIMOD_CONTROL_DRIVE_DIAL]) >= 0)
        WRITE(drive_position_pending, 1);
    drive_leave_if_unmapped();
#endif
    bindings_stock_bindings_changed(-1);
    bindings_positions_decoded();
#if FUJIMOD_BINDING_HAS_DRIVE
    if (READ(drive_position_pending) || drive_mapped())
        bindings_positions_moved(FUJIMOD_CONTROL_DRIVE_DIAL);
#endif
    bindings_positions_post();
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    configuration_from_actions();
    configuration.version = 3;
    return json_emit_settings_controls_dial(&configuration, 0, writer);
}

X70_SHARED struct x70_settings_file fujimod_bindings_settings =
    X70_SETTINGS_SECTION("controls.dial", decode, encode, 0, 0, 0);

static void initialize(void)
{
    unsigned int control;
    json_defaults_settings_controls_dial(&configuration);
    actions_from_configuration();
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control) {
        int position;
        WRITE(bindings_control_positions[control], -1);
        if (fujimod_controls[control].kind != FUJIMOD_CONTROL_POSITION) continue;
        position = bindings_stock_position((int)control);
        if (position < 0) continue;
        WRITE(bindings_control_positions[control], position);
#if FUJIMOD_BINDING_HAS_DRIVE
        if (control == FUJIMOD_CONTROL_DRIVE_DIAL)
            WRITE(drive_current, fujimod_controls[control].keys[position]);
#endif
    }
    activate();
    bindings_stock_bindings_changed(-1);
    x70_menu_key_reassigned = key_reassigned;
    FM_Input_keyFilterRegister(filter);
}
FM_ON(FM_BootSettings, initialize);
XPP_SETTINGS_FILE(fujimod_bindings_settings);
