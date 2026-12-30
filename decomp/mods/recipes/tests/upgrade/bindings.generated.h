#ifndef UPGRADE_CHECK_BINDINGS_H
#define UPGRADE_CHECK_BINDINGS_H
typedef enum { FUJIMOD_BINDING_STOCK, FUJIMOD_BINDING_COUNT } fujimod_binding_t;
fujimod_binding_t fujimod_binding_from_name(const char *);
#endif
