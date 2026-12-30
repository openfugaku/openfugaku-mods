/* The X-T20 2.11 position defaults (bindings_stock.h): the drawn DIAL SETTING
 * page's mapping, where the tone and color settings follow the exposure dial's
 * own numbers, other lists run along the dial and ISO takes its declared
 * defaults. */
#include "fujimod_bindings.h"
#include "fujimod_actions.h"
#include "fujimod_binding_actions.h"
#include "fujimod_binding_config.h"
#include "../bindings_stock.h"

#define XPP_HAS_CONTROL(id) (FUJIMOD_CONTROL_##id < FUJIMOD_CONTROL_COUNT)

/* A saved map written before the exposure dial had its third steps: a step
 * takes the value of the number beside it. */
static unsigned int nearest_saved(const struct fujimod_action *action,
                                  const struct bindings_config_view *config,
                                  const struct fujimod_control *physical, unsigned int position)
{
    unsigned int index, value = ACTION_VALUE_NONE, best = ~0u;
    for (index = 0; index < (unsigned int)*config->position_count && index < physical->count; ++index) {
        const int step = (int)physical->keys[index] - (int)physical->keys[position];
        const unsigned int distance = (unsigned int)(step < 0 ? -step : step);
        const unsigned int saved = action_named(action, config->positions[index]);
        if (saved != ACTION_VALUE_NONE && distance < best) {
            best = distance;
            value = saved;
        }
    }
    return value;
}

/* A new assignment's value at a position: the tone and color settings follow
 * the exposure dial's own numbers, other lists run along the dial. A list
 * shorter than the numbers gives a number and its third steps one value. */
static unsigned int assigned_default(const struct fujimod_action *action, int binding,
                                     int control, unsigned int position)
{
    const struct fujimod_control *physical = &fujimod_controls[control];
    const unsigned int count = action_count(action);
    unsigned int index = position;
#if XPP_HAS_CONTROL(EXPOSURE_COMPENSATION_DIAL)
    if (control == FUJIMOD_CONTROL_EXPOSURE_COMPENSATION_DIAL) {
        /* The scanner counts down from C through -3 to +3. */
        const unsigned int step = physical->keys[0] - physical->keys[position];
        const int custom = !step;
        const int number = custom ? 7 : (int)step / 3; /* 0: -3 ... 6: +3 */
        index = custom ? 19 : step - 1;
        switch (binding) {
        case FUJIMOD_BINDING_HIGHLIGHT:
        case FUJIMOD_BINDING_SHADOW:
        case FUJIMOD_BINDING_STILLCOLOR:
        case FUJIMOD_BINDING_SHARPNESS:
        case FUJIMOD_BINDING_NR: {
            /* Stock lists these from +4 down. */
            const int row = custom ? 4 : 7 - number;
            return action_key(action, (unsigned int)row < count ? (unsigned int)row : count - 1);
        }
        default:
            if (count < 10) index = (unsigned int)number;
        }
    }
#endif
    return action_key(action, index % count);
}

unsigned int bindings_stock_position_default(int control, unsigned int position, int binding,
                                             const struct fujimod_action *action)
{
    if (control == FUJIMOD_CONTROL_EXPOSURE_COMPENSATION_DIAL) {
        const struct bindings_config_view config = bindings_config(control);
        if (config.position_count && *config.position_count) {
            const unsigned int near = nearest_saved(action, &config, &fujimod_controls[control],
                                                    position);
            if (near != ACTION_VALUE_NONE) return near;
        }
    }
    if (binding != FUJIMOD_BINDING_ISO)
        return assigned_default(action, binding, control, position);
    if (fujimod_control_defaults[control])
        return fujimod_control_defaults[control][position];
    return ACTION_VALUE_NONE;
}
