#ifndef X70_FUNCTION_SLOTS_H
#define X70_FUNCTION_SLOTS_H
#include "../../../settings/generated/controls_function.h"
/* The selected native adapter supplies one schema member per physical Fn
 * selector. Offsets are generated with offsetof; no body layout lives here. */
int x70_qfn_function_slots_register(const unsigned short *offsets, unsigned int count);
x70_action_t *x70_qfn_function_slot(settings_controls_function_t *values, unsigned int slot);
void x70_qfn_reload_assignments(void);
#endif
