/* Host stand-in for the binding store. */
#ifndef DECLARED_HOST_FUJIMOD_BINDINGS_H
#define DECLARED_HOST_FUJIMOD_BINDINGS_H
#include <bindings.generated.h>
fujimod_binding_t fujimod_binding_from_name(const char *name);
extern unsigned int bindings_double_tap_ms;
#endif
