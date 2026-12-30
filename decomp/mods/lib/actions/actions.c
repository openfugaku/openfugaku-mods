/* Provider-independent value semantics shared by menus and control bindings. */
#include "fujimod_actions.h"

const char *action_label(const struct fujimod_action *action)
{
    const char *label = action && action->ops && action->ops->label ?
        action->ops->label(action) : 0;
    return label ? label : "";
}

unsigned int action_count(const struct fujimod_action *action)
{ return action && action->ops && action->ops->count ? action->ops->count(action) : 0; }

unsigned int action_key(const struct fujimod_action *action, unsigned int index)
{
    return action && action->ops && action->ops->key ?
        action->ops->key(action, index) : ACTION_VALUE_NONE;
}

int action_index(const struct fujimod_action *action, unsigned int key)
{
    unsigned int index, count = action_count(action);
    for (index = 0; index < count; ++index)
        if (action_key(action, index) == key) return (int)index;
    return -1;
}

int action_allowed(const struct fujimod_action *action, unsigned int key)
{
    return action && action->ops && action->ops->allowed &&
        action->ops->allowed(action, key);
}

unsigned int action_named(const struct fujimod_action *action, const char *name)
{
    return action && action->ops && action->ops->named ?
        action->ops->named(action, name) : ACTION_VALUE_NONE;
}

const char *action_name(const struct fujimod_action *action, unsigned int key)
{
    return action && action->ops && action->ops->name ?
        action->ops->name(action, key) : 0;
}

int action_apply(const struct fujimod_action *action, unsigned int key)
{
    if (!action_allowed(action, key) || !action->ops->apply) return 0;
    action->ops->apply(action, key);
    return 1;
}

unsigned int action_current(const struct fujimod_action *action)
{
    return action && action->ops && action->ops->current ?
        action->ops->current(action) : ACTION_VALUE_NONE;
}

void action_caption(const struct fujimod_action *action, unsigned int key,
                    char *out, unsigned int capacity)
{
    if (!out || !capacity) return;
    out[0] = 0;
    if (action && action->ops && action->ops->caption)
        action->ops->caption(action, key, out, capacity);
}

unsigned int action_artwork(const struct fujimod_action *action, unsigned int key)
{
    return action && action->ops && action->ops->artwork ?
        action->ops->artwork(action, key) : 0;
}
