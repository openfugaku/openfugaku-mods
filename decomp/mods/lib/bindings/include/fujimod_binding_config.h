#ifndef FUJIMOD_BINDING_CONFIG_H
#define FUJIMOD_BINDING_CONFIG_H
#include "../../settings/generated/controls_dial.h"
/* Generated objects have per-control capacities; this view borrows their
 * fields without casting between distinct C structure types. */
struct bindings_config_view {
    fujimod_binding_t *action;
    uint64_t *position_count;
    char (*positions)[64];
};
struct bindings_config_view bindings_config(int control);
unsigned int bindings_position_value(int control, unsigned int position);
void bindings_position_set(int control, unsigned int position, unsigned int key);
#endif
