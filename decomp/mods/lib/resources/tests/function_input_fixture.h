/* Explicit X70 1.10 native selectors used by these isolated fixtures. */
#ifndef FUNCTION_INPUT_FIXTURE_H
#define FUNCTION_INPUT_FIXTURE_H
#include "x70_function_slots.h"
#include "ui/record/frame_policy.h"
#include <stddef.h>
static int fixture_function_inputs(void)
{
    static const unsigned short fields[] = {
        offsetof(settings_controls_function_t, fn1),
        offsetof(settings_controls_function_t, selector_up),
        offsetof(settings_controls_function_t, selector_left),
        offsetof(settings_controls_function_t, selector_right),
        offsetof(settings_controls_function_t, selector_down),
        offsetof(settings_controls_function_t, fn6),
        offsetof(settings_controls_function_t, fn7),
        offsetof(settings_controls_function_t, fn8)
    };
    int status = x70_qfn_function_slots_register(fields, 8);
    if (!status) x70_qfn_reload_assignments();
    return status;
}
#endif
