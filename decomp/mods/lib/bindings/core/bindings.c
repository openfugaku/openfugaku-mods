/* lib/bindings: bind physical controls to actions (DESIGN.md).
 *
 * A control bound to an action other than its own takes its keys from the
 * UI loop (lib/menu's key filter) while shooting and runs its configured choice operation or
 * trigger. A reassigned position control becomes a virtual dial: bindings
 * publishes the control to the input service, whose mode-flag reader answers
 * from the control's own stock setting, so a value set from a Q tile or menu
 * moves the virtual notch. */
#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "fujimod_binding_actions.h"
#include "fujimod_actions.h"
#include <actions.generated.h>
#include "buttons.h"
#include "x70_qfn_backend.h"
#include "fujimod_binding_config.h"
#include "string.h"
#include "native_state_target.h"
#include "qfn_native_target.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "x70_settings.h"
#include "x70_stock_choices.h"
#include "x70_qfn.h"
#include "fujimod_bindings.h"
#include "bindings_catalog.h"
#include "fm_action_declarations.h"
#include "indicator.h"
#include "fujimod_key_bindings.h"
#include "actions.h"
#include "../../settings/generated/controls_dial.h"

#define KEY_PHASE_PRESS 0u
#define KEY_PHASE_RELEASE 0x80u
#define STOCK_POSITION_REFRESH 0x110u
#define UI_MODE_REC ((int)FUJIMOD_NATIVE_REC_MODE)

X70_SHARED volatile int fujimod_bindings[FUJIMOD_CONTROL_COUNT];
/* Physical notch index of a position control while its keys are taken;
 * -1 until known. */
X70_SHARED volatile int fujimod_binding_notch[FUJIMOD_CONTROL_COUNT];
X70_SHARED volatile int fujimod_binding_actions_applied;
X70_SHARED volatile int fujimod_binding_button_held[FUJIMOD_CONTROL_COUNT];
X70_SHARED volatile unsigned char fujimod_input_owned[FUJIMOD_CONTROL_COUNT];
void bindings_ring_changed(void);

/* The settings vocabulary includes names shared with other builds. Decide
 * position ownership from this image's declarations, before action providers
 * can run. A provider can become runnable without changing who owns input. */
static int declared_position_binding(int binding)
{
    const struct x70_setting_choice *choice;
    const char *name = fujimod_binding_name(binding);
    if (!name || binding == FUJIMOD_BINDING_STOCK) return FUJIMOD_BINDING_STOCK;
    for (choice = fujimod_binding_choices; choice->name; ++choice)
        if (choice->value == binding) return binding;
#define DECLARED_POSITION_ACTION(identifier, saved_name) \
    if (!strcmp(name, saved_name)) return binding;
    FM_MOD_CONTROL_ACTIONS(DECLARED_POSITION_ACTION)
#undef DECLARED_POSITION_ACTION
    /* The controls catalog also admits selected legacy Q/Fn actions. */
    switch (binding) {
#define LEGACY_POSITION_CASE(identifier) case FUJIMOD_BINDING_##identifier:
    FUJIMOD_CURATED_MOD_ACTIONS(LEGACY_POSITION_CASE)
#undef LEGACY_POSITION_CASE
#define LEGACY_POSITION_ACTION(saved_name) if (!strcmp(name, saved_name)) return binding;
        FM_LEGACY_QFN_ACTIONS(LEGACY_POSITION_ACTION)
#undef LEGACY_POSITION_ACTION
        break;
    }
    return FUJIMOD_BINDING_STOCK;
}

int bindings_stock_shooting(void)
{
    return FUJIMOD_NATIVE_MODE() == UI_MODE_REC && !READ(menu_cursor.active_1368);
}

int bindings_stock_quick_menu_open(void)
{
    const struct x70_menu_node *node = READ(menu_cursor.node_0);
    return FUJIMOD_NATIVE_MODE() == UI_MODE_REC && READ(menu_cursor.active_1368) && node &&
        (unsigned int)node->index_0 == QFN_NATIVE_Q_SCENE;
}

int FM_Binding_quickMenuAssigned(void)
{
#if FUJIMOD_CONTROL_QUICK_MENU_BUTTON < FUJIMOD_CONTROL_COUNT
    int binding = READ(fujimod_bindings[FUJIMOD_CONTROL_QUICK_MENU_BUTTON]);
    /* A Q another button was sent on as asks for the Q menu, whatever the
     * Q button itself does. */
    if (FM_Input_keyRedirected()) return 0;
    return bindings_action_present(binding) || bindings_key_control(binding) >= 0;
#else
    return 0;
#endif
}

static void set_group_flags(const struct fujimod_control *control, int notch)
{
    int other;
    for (other = 0; other < control->count; ++other)
        ui_setting_mode_flag_clear(control->keys[other]);
    ui_setting_mode_flag_set(control->keys[notch]);
}

static int notch_of(const struct fujimod_control *control, unsigned int key)
{
    int index;
    for (index = 0; index < control->count; ++index)
        if (control->keys[index] == key) return index;
    return -1;
}

/* A bound button opens a valued setting's native picker, as a stock Fn button
 * does, and fires a one-shot action (controls/DESIGN.md, UI). */
static void button_press(int index)
{
    int binding = READ(fujimod_bindings[index]);
    if (bindings_action_options(binding)) bindings_action_open(binding);
    else bindings_action_step(binding, 1);
}

int bindings_stock_fn_quick_menu(unsigned int code)
{
    int button = x70_qfn_native_button(code);
    const char *name = button < 0 ? 0 : x70_qfn_assigned_name((unsigned int)button);
    if (!name || strcmp(name, "quick_menu")) return 0;
    return bindings_stock_shooting() ||
        (code != QFN_NATIVE_KEY_UP && code != QFN_NATIVE_KEY_DOWN &&
         code != QFN_NATIVE_KEY_LEFT && code != QFN_NATIVE_KEY_RIGHT);
}

/* No UNLOCKED CONTROLS row gives this key's button another function. */
static int fn_key_unbound(unsigned int code)
{
    int index;
    for (index = 0; index < FUJIMOD_CONTROL_COUNT; ++index)
        if (fujimod_controls[index].kind == FUJIMOD_CONTROL_BUTTON &&
            fujimod_controls[index].increase == code)
            return READ(fujimod_bindings[index]) == FUJIMOD_BINDING_STOCK;
    return 1;
}

static int filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    int index, native;
    if (bindings_button_event(code, operation, phase, bindings_stock_shooting())) return 1;
    /* Directional input can also emit native focus/zoom reports. The
     * reassigned control owns those reports without applying another step. */
    if (bindings_stock_shooting())
        for (index = 0; index < FUJIMOD_CONTROL_COMPANIONS; ++index)
            if (code == fujimod_control_companions[index].key &&
                bindings_action(READ(fujimod_bindings[fujimod_control_companions[index].control])) != FM_ACTION_NONE)
                return 1;
    native = x70_qfn_native_button(code);
    if (native >= 0 && bindings_stock_shooting() && phase == KEY_PHASE_PRESS) {
        const char *name = x70_qfn_assigned_name((unsigned int)native);
        const struct x70_qfn_binding *record = name ? x70_qfn_binding_named(name) : 0;
        if (record && bindings_button_start(FUJIMOD_CONTROL_COUNT + native, code, record)) return 1;
    }
    if (fn_key_unbound(code)) {
        int answer = bindings_fn_key_answer(code, phase == KEY_PHASE_PRESS);
        if (answer) return answer;
    }
    for (index = 0; index < FUJIMOD_CONTROL_COUNT; ++index) {
        const struct fujimod_control *control = &fujimod_controls[index];
        int binding = READ(fujimod_bindings[index]);
        FM_ActionId action;
        if (control->kind == FUJIMOD_CONTROL_BUTTON && code == control->increase &&
            READ(fujimod_binding_button_held[index])) {
            if (phase == KEY_PHASE_RELEASE) WRITE(fujimod_binding_button_held[index], 0);
            return 1;
        }
        if (control->kind == FUJIMOD_CONTROL_POSITION) {
            int notch = notch_of(control, code), previous;
            if (notch < 0) continue;
            /* Stock posts this operation to reconcile its latched Auto mode.
             * The scanner's physical edge must remain owned by the binding. */
            if (control->virtual_source == FUJIMOD_VIRTUAL_MANUAL &&
                operation == STOCK_POSITION_REFRESH) return 0;
            action = bindings_action(binding);
            if (phase == KEY_PHASE_PRESS) {
                previous = READ(fujimod_binding_notch[index]);
                WRITE(fujimod_binding_notch[index], notch);
                if (action != FM_ACTION_NONE && bindings_stock_shooting()) {
                    if (bindings_action_options(binding))
                        binding_apply(action, bindings_position_value(index, (unsigned int)notch));
                    else if (previous != notch) bindings_action_step(binding, 1);
                }
            }
            return binding != FUJIMOD_BINDING_STOCK;
        }
        /* Resolve only the control that owns this packet, rather than
         * looking up every configured action on every unrelated UI key. */
        if (code != control->increase && code != control->decrease) continue;
        if (control->kind == FUJIMOD_CONTROL_BUTTON && code != control->increase) continue;
        if (bindings_key_allowed(index, binding)) {
            int answer = bindings_key_answer(binding, phase == KEY_PHASE_PRESS);
            if (answer) WRITE(fujimod_binding_actions_applied, READ(fujimod_binding_actions_applied) + 1);
            return answer;
        }
        action = bindings_action(binding);
        if (action == FM_ACTION_NONE) continue;
        if (control->kind == FUJIMOD_CONTROL_BUTTON) {
            const struct x70_qfn_binding *record;
            if (code != control->increase || !bindings_stock_shooting()) continue;
            record = x70_qfn_binding_named(fujimod_binding_name((fujimod_binding_t)binding));
            if (phase == KEY_PHASE_PRESS && record &&
                bindings_button_start((unsigned int)index, code, record)) return 1;
            if (phase == KEY_PHASE_PRESS && !READ(fujimod_binding_button_held[index])) {
                WRITE(fujimod_binding_button_held[index], 1);
                button_press(index);
            }
            return 1;
        }
        if (code != control->increase && code != control->decrease) continue;
        if (!bindings_stock_shooting()) return 0;
        if (phase != KEY_PHASE_RELEASE)
            bindings_action_step(READ(fujimod_bindings[index]), code == control->increase ? 1 : -1);
        return 1;
    }
    return 0;
}

static int stored_flag(unsigned int id)
{
    return (READ(((const unsigned int *)FUJIMOD_NATIVE_MODE_FLAGS_ADDRESS)[ui_setting_bitset_word_index(id)]) & ui_setting_bitset_bit_mask(id)) != 0;
}

static void remember_physical_notch(int index)
{
    const struct fujimod_control *control = &fujimod_controls[index];
    int notch;
    if (control->kind != FUJIMOD_CONTROL_POSITION || READ(fujimod_binding_notch[index]) >= 0) return;
    for (notch = 0; notch < control->count; ++notch)
        if (stored_flag(control->keys[notch])) {
            WRITE(fujimod_binding_notch[index], notch);
            return;
        }
}

static settings_controls_dial_t configuration;
#if FUJIMOD_HAS_CONTROL_RING
/* The stock-choice framework owns the ring's persistent selection. */
static fujimod_binding_t ring_action;
#endif

struct bindings_config_view bindings_config(int control)
{
#if FUJIMOD_HAS_CONTROL_RING
    if (control == FUJIMOD_CONTROL_CONTROL_RING)
        return (struct bindings_config_view){&ring_action,0,0};
#endif
#define POSITION_FIELD(id, name) case FUJIMOD_CONTROL_##id: return (struct bindings_config_view){ \
        &configuration.name.action, &configuration.name.positions.n, configuration.name.positions.items };
#define BUTTON_FIELD(id, name) case FUJIMOD_CONTROL_##id: return (struct bindings_config_view){ \
        &configuration.name.action, 0, 0 };
#define TURNING_FIELD(id, name) case FUJIMOD_CONTROL_##id: return (struct bindings_config_view){ \
        &configuration.name.action, 0, 0 };
    switch (control) {
        FUJIMOD_POSITION_FIELDS(POSITION_FIELD)
        FUJIMOD_BUTTON_FIELDS(BUTTON_FIELD)
        FUJIMOD_TURNING_FIELDS(TURNING_FIELD)
    }
#undef POSITION_FIELD
#undef BUTTON_FIELD
#undef TURNING_FIELD
    return (struct bindings_config_view){0};
}

#ifdef FUJIMOD_CONTROL_AUTO_MODE_SELECTOR_LEVER
extern int ui_notify_control_action_for_current_setting(int notify);
static volatile int native_position_changed;
#endif
static void post_positions(void);

/* The input service owns the stock mode-flag reader. A position control is
 * taken while it is reassigned and given back when it returns to stock. */
static void publish_input_ownership(int control, int owned)
{
    unsigned int input = fujimod_control_input[control];
    if (fujimod_controls[control].kind != FUJIMOD_CONTROL_POSITION || input == 0xff) return;
    if (owned && !READ(fujimod_input_owned[control])) (void)FM_Input_take(input);
    else if (!owned && READ(fujimod_input_owned[control])) FM_Input_give(input);
    WRITE(fujimod_input_owned[control], owned != 0);
}

static void activate_binding(int control, int binding)
{
    const struct fujimod_control *physical = &fujimod_controls[control];
#ifdef FUJIMOD_CONTROL_AUTO_MODE_SELECTOR_LEVER
    int old = READ(fujimod_bindings[control]);
#endif
    remember_physical_notch(control);
    if (physical->kind == FUJIMOD_CONTROL_POSITION) {
        int notch = READ(fujimod_binding_notch[control]);
        binding = declared_position_binding(binding);
        if (binding == FUJIMOD_BINDING_STOCK && notch >= 0)
            set_group_flags(physical, notch);
    }
    /* A saved key binding only fits a button other than its target. */
    if (bindings_key_control(binding) >= 0 && !bindings_key_allowed(control, binding))
        binding = FUJIMOD_BINDING_STOCK;
    WRITE(fujimod_bindings[control], binding);
    publish_input_ownership(control, binding != FUJIMOD_BINDING_STOCK);
#ifdef FUJIMOD_CONTROL_AUTO_MODE_SELECTOR_LEVER
    if (control == FUJIMOD_CONTROL_AUTO_MODE_SELECTOR_LEVER &&
        (old == FUJIMOD_BINDING_STOCK) != (binding == FUJIMOD_BINDING_STOCK))
        WRITE(native_position_changed, binding != FUJIMOD_BINDING_STOCK);
#endif
#if FUJIMOD_HAS_CONTROL_RING
    if (control == FUJIMOD_CONTROL_CONTROL_RING) bindings_ring_changed();
#endif
}

/* Fixed default value of a position (controls/DESIGN.md, UI): rank 0 is the
 * control's - end. Defaults never depend on the setting's current value.
 * A declared pair uses the same saved option identities as an edited map.
 * Other defaults use their place among the action's `count` options. */
static int default_position_index(int control, int binding, int count, unsigned int position)
{
    const struct fujimod_control *physical = &fujimod_controls[control];
    const struct fujimod_position_default *rule = &fujimod_position_defaults[binding];
    int positions = physical->count, rank, index;
    rank = fujimod_control_directions[control] < 0 ? positions - 1 - (int)position : (int)position;
    if (fujimod_control_auto_positions[control] >= 0) {
        int other = (int)position != fujimod_control_auto_positions[control];
#ifdef FUJIMOD_CONTROL_AUTO_MODE_SELECTOR_LEVER
        if (control == FUJIMOD_CONTROL_AUTO_MODE_SELECTOR_LEVER) {
            switch (binding) {
#define LEVER_PAIR(action, auto_name, manual_name) \
            case FUJIMOD_BINDING_##action: \
                return action_named_index(bindings_action(binding), other ? manual_name : auto_name);
                FUJIMOD_AUTO_LEVER_DEFAULTS(LEVER_PAIR)
#undef LEVER_PAIR
            default: break;
            }
        }
#endif
        if (!other && rule->auto_value) return (int)rule->auto_value - 1;
        if (other) {
            if (rule->mode != FUJIMOD_POSITION_INDEX) return (int)rule->anchor;
            return rule->auto_value == 1 && count > 1 ? 1 : 0;
        }
    }
    switch (rule->mode) {
    case FUJIMOD_POSITION_SIGNED: index = rule->anchor + rule->step * (rank - (positions - 1) / 2); break;
    case FUJIMOD_POSITION_BASE:
        /* An ISO-style dial keeps an AUTO stop at its + end: on the shutter
         * dial and aperture ring that is their own A notch. */
        if (rule->auto_value && positions > 2 && rank == positions - 1)
            return (int)rule->auto_value - 1;
        index = rule->anchor + rule->step * rank;
        break;
    default:
        /* When there are fewer values than stops, divide the dial into
         * equally sized runs while retaining the action's menu order. */
        return count < positions ? rank * count / positions : rank;
    }
    if (index < rule->lo) index = rule->lo;
    if (index > rule->hi) index = rule->hi;
    return index;
}

unsigned int bindings_position_value(int control, unsigned int position)
{
    const struct fujimod_control *physical = &fujimod_controls[control];
    int binding = READ(fujimod_bindings[control]);
    FM_ActionId id = bindings_action(binding);
    struct bindings_config_view config = bindings_config(control);
    int count = action_option_count(id);
    if (!count || position >= physical->count) return ACTION_VALUE_NONE;
    if (position < *config.position_count)
        return action_named_key(id, config.positions[position]);
    return action_option_key(id, default_position_index(control, binding, count, position));
}

void bindings_position_set(int control, unsigned int position, unsigned int key)
{
    const struct fujimod_control *physical = &fujimod_controls[control];
    int binding = READ(fujimod_bindings[control]);
    FM_ActionId id = bindings_action(binding);
    struct bindings_config_view config = bindings_config(control);
    int count = action_option_count(id), index;
    unsigned int i;
    if (!count || position >= physical->count) return;
    index = FM_Action_optionIndex(id, key);
    if (index < 0) return;
    /* Materialize every default before editing a position: subsequent moves
     * then use exactly the saved map, independent of current action values. */
    for (i = (unsigned int)*config.position_count; i < physical->count; ++i)
        action_option_name_at(id, default_position_index(control, binding, count, i),
                              config.positions[i], 64);
    *config.position_count = physical->count;
    action_option_name_at(id, index, config.positions[position], 64);
}

void fujimod_binding_set(int control, int binding)
{
    struct bindings_config_view config;
    if (control < 0 || control >= FUJIMOD_CONTROL_COUNT ||
        binding < FUJIMOD_BINDING_STOCK || binding >= FUJIMOD_BINDING_COUNT) return;
    config = bindings_config(control);
    if (*config.action != (fujimod_binding_t)binding) {
        *config.action = (fujimod_binding_t)binding;
        if (config.position_count) *config.position_count = 0;
    }
    activate_binding(control, binding);
    if (config.position_count && !*config.position_count &&
        READ(fujimod_bindings[control]) != FUJIMOD_BINDING_STOCK) {
        unsigned int key = bindings_position_value(control, 0);
        if (key != ACTION_VALUE_NONE) bindings_position_set(control, 0, key);
    }
#if FUJIMOD_HAS_CONTROL_RING
    if (control == FUJIMOD_CONTROL_CONTROL_RING) {
        /* The picker owns both persistence and Fuji's input snapshot while
         * previewing a ring choice or restoring the opening binding. */
        if (x70_stock_choice_previewing(FUJIMOD_RING_SETTING)) return;
        x70_stock_choice_changed(FUJIMOD_RING_SETTING);
    }
#endif
    /* The binding backend owns restoration of its stock input state. */
    ui_input_swap_state(0);
#ifdef FUJIMOD_CONTROL_AUTO_MODE_SELECTOR_LEVER
    if (READ(native_position_changed)) post_positions();
#endif
}

/* Dials and switches set their bound value from where they physically sit
 * whenever the configuration loads, including at power-on: a lever moved
 * while the camera was off still selects its value. */
static void apply_positions(void)
{
    int control, notch;
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control) {
        FM_ActionId id = bindings_action(READ(fujimod_bindings[control]));
        unsigned int key;
        if (fujimod_controls[control].kind != FUJIMOD_CONTROL_POSITION ||
            !action_option_count(id)) continue;
        notch = READ(fujimod_binding_notch[control]);
        if (notch < 0) continue;
        key = bindings_position_value(control, (unsigned int)notch);
        if (key != ACTION_VALUE_NONE && key != action_current_key(id))
            (void)FM_Action_apply(id, key);
    }
}

/* Stock's setting engine belongs to the UI task, as every other mod's
 * applies do (DFL, recipes): activation posts the positions there. One post
 * is pending at a time and reads the configuration when it runs, so
 * activations while it is pending are covered by it; a value already in
 * place is not applied again. */
static volatile int positions_posted;
static void apply_posted_positions(void)
{
    WRITE(positions_posted, 0);
#ifdef FUJIMOD_CONTROL_AUTO_MODE_SELECTOR_LEVER
    if (__sync_bool_compare_and_swap(&native_position_changed, 1, 0) &&
        ui_notify_control_action_for_current_setting(1)) {
        post_positions();
        return;
    }
#endif
    apply_positions();
}
static void post_positions(void)
{
    if (__sync_bool_compare_and_swap(&positions_posted, 0, 1) && x70_menu_post(apply_posted_positions))
        WRITE(positions_posted, 0);
}

/* The settings worker reads the SD card at runtime. Apply both the first
 * configuration and later SD card changes after the action catalog is live. */
static void activate_configuration(void)
{
    int control;
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control) {
#if FUJIMOD_HAS_CONTROL_RING
        if (control == FUJIMOD_CONTROL_CONTROL_RING) {
            /* Native extra choices have one persistence owner. Generic stock
             * action remappings remain ordinary control configuration. */
            fujimod_binding_t action=configuration.control_ring.action;
            if (action==FUJIMOD_BINDING_STOCK) continue;
            ring_action=action;
        }
#endif
        activate_binding(control, *bindings_config(control).action);
    }
    post_positions();
}

static int settings_decode(const char *text, int length)
{
    static settings_controls_dial_t candidate;
    /* Generated decoding publishes only after complete schema validation. */
    if (json_parse_settings_controls_dial_with_len(text, length, &candidate)) return -22;
#if FUJIMOD_HAS_CONTROL_RING
    if (candidate.control_ring.action==FUJIMOD_BINDING_EXPOSURE_COMPENSATION ||
        candidate.control_ring.action>FUJIMOD_BINDING_STOCK_ACTIONS) return -22;
#endif
    configuration=candidate;
    WRITE(bindings_hold_ms, configuration.hold_ms);
    WRITE(bindings_double_tap_ms, configuration.double_tap_ms);
    activate_configuration();
    return 1;
}
static int settings_encode(struct x70_json_writer *writer)
{
#if FUJIMOD_HAS_CONTROL_RING
    configuration.control_ring.action=
        ring_action==FUJIMOD_BINDING_EXPOSURE_COMPENSATION ||
        ring_action>FUJIMOD_BINDING_STOCK_ACTIONS ? FUJIMOD_BINDING_STOCK : ring_action;
#endif
    configuration.version = 3;
    configuration.hold_ms = READ(bindings_hold_ms);
    configuration.double_tap_ms = READ(bindings_double_tap_ms);
    return json_emit_settings_controls_dial(&configuration, 0, writer);
}

X70_SHARED struct x70_settings_file fujimod_bindings_settings =
    X70_SETTINGS_SECTION("controls.dial", settings_decode, settings_encode, 0, 0, 0);

static void bindings_settings(void)
{
    int control;
    json_defaults_settings_controls_dial(&configuration);
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control) {
        WRITE(fujimod_binding_notch[control], -1);
        WRITE(fujimod_input_owned[control], 0);
    }
}
FM_ON(FM_BootSettings, bindings_settings);

static void bindings_init(void)
{
    FM_Input_keyFilterRegister(filter);
}
FM_ON(FM_BootScreenOn, bindings_init);

static void bindings_boot(void)
{
    int control;
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control) remember_physical_notch(control);
    activate_configuration();
    /* The decoder can post actions that use the main firmware. Keep its
     * descriptor out of the early settings handler in streamed boots. */
    x70_settings_start(&fujimod_bindings_settings, 300);
}
FM_ON(FM_BootBackground, bindings_boot);
