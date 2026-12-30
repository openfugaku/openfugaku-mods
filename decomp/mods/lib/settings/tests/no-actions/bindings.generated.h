/* For host tests of documents that name no bindings. */
typedef enum { FUJIMOD_BINDING_STOCK, FUJIMOD_BINDING_COUNT } fujimod_binding_t;
static inline fujimod_binding_t fujimod_binding_from_name(const char *name) { (void)name; return FUJIMOD_BINDING_COUNT; }
static inline const char *fujimod_binding_name(fujimod_binding_t binding) { (void)binding; return 0; }
