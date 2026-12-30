/* Choice/trigger operations. Control shape never selects value semantics. */
#include "api.h"
#include "x70_menu.h"
#include "x70_qfn.h"
#include "fm_action.h"
#include "fujimod_actions.h"
#include "fujimod_binding_actions.h"
#include <actions.generated.h>
#include "fujimod_bindings.h"
#include "indicator.h"
#include "string.h"
extern volatile int fujimod_binding_actions_applied;

/* A binding's action, found by the name it saves and kept once found. A miss
 * is not kept: a provider may enroll later in the same boot. */
X70_SHARED static FM_ActionId binding_actions[FUJIMOD_BINDING_COUNT];

FM_ActionId bindings_action(int binding)
{
    FM_ActionId found;
    if (binding <= FUJIMOD_BINDING_STOCK || binding >= FUJIMOD_BINDING_COUNT)
        return FM_ACTION_NONE;
    if (binding_actions[binding]) return binding_actions[binding];
    found = FM_Action_find(fujimod_binding_name((fujimod_binding_t)binding));
    if (found != FM_ACTION_NONE) binding_actions[binding] = found;
    return found;
}

int action_option_count(FM_ActionId id)
{
    struct FM_Action action;
    if (id == FM_ACTION_NONE || FM_Action_get(id, &action) != FM_Result_DONE)
        return 0;
    return action.count > 0 ? action.count : 0;
}

unsigned int action_option_key(FM_ActionId id, int index)
{
    struct FM_ActionOption option;
    return index >= 0 && FM_Action_getOption(id, index, &option) == FM_Result_DONE ?
        option.key : ACTION_VALUE_NONE;
}

unsigned int action_current_key(FM_ActionId id)
{
    struct FM_Action action;
    return id != FM_ACTION_NONE && FM_Action_get(id, &action) == FM_Result_DONE ?
        action.current : ACTION_VALUE_NONE;
}

static void copy_text(char *out, unsigned int capacity, const char *text)
{
    unsigned int length = 0;
    if (!out || !capacity) return;
    if (text) while (length + 1 < capacity && text[length]) {
        out[length] = text[length];
        ++length;
    }
    out[length] = 0;
}

/* An option without a saved name is known by its key's decimal, as the
 * enrollment record was. */
static void key_text(unsigned int key, char *out, unsigned int capacity)
{
    char reversed[12];
    unsigned int digits = 0, used = 0;
    do {
        reversed[digits++] = (char)('0' + key % 10);
        key /= 10;
    } while (key && digits < sizeof reversed);
    if (digits + 1 > capacity) digits = capacity ? capacity - 1 : 0;
    while (digits) out[used++] = reversed[--digits];
    out[used] = 0;
}

/* The Q/Fn adapter formats choice captions through action_caption; controls
 * uses its shared text resources rather than a stock picker resource ID. */
unsigned int bindings_stock_caption_resource(int binding, unsigned int key)
{
    (void)binding;
    (void)key;
    return 0;
}

int action_option_name_at(FM_ActionId id, int index,
                          char *out, unsigned int capacity)
{
    struct FM_ActionOption option;
    if (!out || !capacity) return 0;
    out[0] = 0;
    if (index < 0 || FM_Action_getOption(id, index, &option) != FM_Result_DONE)
        return 0;
    if (option.name) copy_text(out, capacity, option.name);
    else key_text(option.key, out, capacity);
    return 1;
}

/* The place of the option a saved name means. The provider finds an option
 * by the name it gives; an option it gives no name is found by its key. */
int action_named_index(FM_ActionId id, const char *name)
{
    struct FM_ActionOption option;
    char text[12];
    const char *digit;
    unsigned int key = 0;
    int index;
    if (!name || !*name) return -1;
    index = FM_Action_optionNamed(id, name);
    if (index >= 0) return index;
    for (digit = name; *digit; ++digit) {
        if (*digit < '0' || *digit > '9') return -1;
        key = key * 10u + (unsigned int)(*digit - '0');
    }
    index = FM_Action_optionIndex(id, key);
    if (index < 0 || FM_Action_getOption(id, index, &option) != FM_Result_DONE ||
        option.name) return -1;
    key_text(option.key, text, sizeof text);
    return strcmp(text, name) ? -1 : index;
}

unsigned int action_named_key(FM_ActionId id, const char *name)
{
    int index = action_named_index(id, name);
    return index < 0 ? ACTION_VALUE_NONE : action_option_key(id, index);
}

static void binding_action_applied(FM_ActionId id, unsigned int key)
{
    WRITE(fujimod_binding_actions_applied, READ(fujimod_binding_actions_applied) + 1);
    bindings_indicate(id, key);
}

/* A picker still commits through the enrollment record this piece keeps for
 * it; its action is the one the record's saved name enrolls. */
static void picker_committed(const struct x70_qfn_binding *binding, unsigned int key)
{
    FM_ActionId id = binding && binding->name ? FM_Action_find(binding->name) : FM_ACTION_NONE;
    if (id != FM_ACTION_NONE) binding_action_applied(id, key);
    else WRITE(fujimod_binding_actions_applied, READ(fujimod_binding_actions_applied) + 1);
}

/* A dial, lever, ring or button that applies a value directly has no stock
 * picker closing afterward, and the picker's close is what makes live view
 * re-read the record parameters. Publish them here, once per applied value:
 * otherwise the new film, white balance or custom setting stays invisible
 * until the Q menu is opened and closed. Picker commits (picker_committed)
 * are published by the stock picker itself. */
extern int ui_apply_record_params_after_avout(void);
int binding_apply(FM_ActionId id, unsigned int key)
{
    if (FM_Action_apply(id, key) != FM_Result_DONE) return 0;
    ui_apply_record_params_after_avout();
    binding_action_applied(id, key);
    return 1;
}

void bindings_action_step(int binding, int direction)
{
    FM_ActionId id = bindings_action(binding);
    struct FM_Action action;
    int index, next, count, tries, directional;
    if (id == FM_ACTION_NONE || FM_Action_get(id, &action) != FM_Result_DONE) return;
    count = action.count;
    if (count <= 0) {
        /* A command runs its action, whichever provider answers for it. */
        if (action.kind == FM_ActionKind_COMMAND &&
            FM_Action_apply(id, FM_ACTION_NONE) == FM_Result_DONE)
            WRITE(fujimod_binding_actions_applied, READ(fujimod_binding_actions_applied) + 1);
        return;
    }
    directional = action.kind == FM_ActionKind_RANGE;
    index = FM_Action_optionIndex(id, action.current);
    next = index < 0 ? (direction > 0 ? 0 : count - 1) : index + direction;
    for (tries = 0; tries < count; ++tries, next += direction) {
        if (next < 0 || next >= count) {
            if (directional) return;
            next = next < 0 ? count - 1 : 0;
        }
        if (binding_apply(id, action_option_key(id, next))) return;
    }
}

int bindings_action_open(int binding)
{
    const struct x70_qfn_binding *descriptor;
    if (action_option_count(bindings_action(binding)) == 0) return -1;
    descriptor = x70_qfn_binding_named(fujimod_binding_name((fujimod_binding_t)binding));
    return descriptor ? x70_qfn_open_picker(descriptor, picker_committed) : -1;
}

int bindings_action_enrolled(int binding)
{
    if (binding <= FUJIMOD_BINDING_STOCK || binding >= FUJIMOD_BINDING_COUNT) return 0;
    return x70_qfn_binding_named(fujimod_binding_name((fujimod_binding_t)binding)) != 0;
}

int bindings_action_present(int binding)
{ return bindings_action(binding) != FM_ACTION_NONE; }

int bindings_action_label(int binding, char *out, unsigned int capacity)
{
    struct FM_Action action;
    FM_ActionId id = bindings_action(binding);
    if (!out || !capacity) return 0;
    out[0] = 0;
    if (id == FM_ACTION_NONE || FM_Action_get(id, &action) != FM_Result_DONE)
        return 0;
    copy_text(out, capacity, action.label.utf8);
    return 1;
}

/* The action's menu icon; an action that declares none has its Q/Fn
 * record's. */
unsigned int bindings_action_artwork(int binding)
{
    const struct x70_qfn_binding *record;
    struct FM_Action action;
    FM_ActionId id = bindings_action(binding);
    if (id == FM_ACTION_NONE || FM_Action_get(id, &action) != FM_Result_DONE) return 0;
    if (action.icon.kind != FM_IconKind_NONE) return action.icon.value;
    record = x70_qfn_binding_named(fujimod_binding_name((fujimod_binding_t)binding));
    return record ? record->menu_icon : 0;
}

unsigned int bindings_action_options(int binding)
{ return (unsigned int)action_option_count(bindings_action(binding)); }

unsigned int bindings_action_key_at(int binding, unsigned int index)
{ return action_option_key(bindings_action(binding), (int)index); }

int bindings_action_option_label(int binding, unsigned int index,
                                 char *out, unsigned int capacity)
{
    struct FM_ActionOption option;
    if (!out || !capacity) return 0;
    out[0] = 0;
    if (FM_Action_getOption(bindings_action(binding), (int)index, &option) !=
        FM_Result_DONE) return 0;
    copy_text(out, capacity, option.caption.utf8);
    return 1;
}

int bindings_action_current_index(int binding)
{
    FM_ActionId id = bindings_action(binding);
    return FM_Action_optionIndex(id, action_current_key(id));
}

int bindings_action_option_allowed(int binding, unsigned int index)
{
    struct FM_ActionOption option;
    return FM_Action_getOption(bindings_action(binding), (int)index, &option) ==
        FM_Result_DONE && option.allowed;
}

int bindings_action_index(int binding, unsigned int key)
{ return FM_Action_optionIndex(bindings_action(binding), key); }
