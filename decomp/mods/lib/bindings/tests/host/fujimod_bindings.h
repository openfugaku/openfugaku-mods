/* Host stand-in for lib/bindings' generated catalog: the same binding value contract, without a target asset build. */
#ifndef TEST_XP4_FUJIMOD_BINDINGS_H
#define TEST_XP4_FUJIMOD_BINDINGS_H

#include "xpp_settings.h"

enum {
    FUJIMOD_BINDING_STOCK = 0,
    FUJIMOD_BINDING_COUNT = 8,
};
typedef int fujimod_binding_t;

unsigned int fujimod_binding_from_name(const char *name);
const char *fujimod_binding_name(fujimod_binding_t binding);

extern volatile int fujimod_bindings[];
extern struct x70_settings_file fujimod_bindings_settings;
void fujimod_binding_set(int control, int binding);
extern unsigned int bindings_hold_ms, bindings_double_tap_ms;

#endif
