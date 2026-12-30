/* For host tests of documents that name no actions. */
typedef unsigned short x70_action_t;
static inline x70_action_t x70_action_from_name(const char *name) { (void)name; return 0; }
static inline const char *x70_action_name(x70_action_t action) { (void)action; return 0; }
