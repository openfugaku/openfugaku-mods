/* Each hook becomes a function that returns its handler, so a test reaches a handler through its stock site. */
#define FM_ALIGNED_CALLBACK(name, impl) static __typeof__(impl) *name##_handler(void) { return impl; }
#define FM_HOOK_BL(site, fn) __typeof__(fn##_handler()) hook_##site(void); \
    __typeof__(fn##_handler()) hook_##site(void) { return fn##_handler(); } _Static_assert(1, "")
