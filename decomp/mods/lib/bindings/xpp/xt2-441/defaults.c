/* The X-T2 4.41 position defaults (bindings_stock.h): a notch takes the value
 * the binding declaration lists for it, and none where the declaration lists no
 * defaults. */
#include "fujimod_actions.h"
#include "../bindings_stock.h"

unsigned int bindings_stock_position_default(int control, unsigned int position, int binding,
                                             const struct fujimod_action *action)
{
    (void)binding;
    (void)action;
    if (fujimod_control_defaults[control])
        return fujimod_control_defaults[control][position];
    return ACTION_VALUE_NONE;
}
