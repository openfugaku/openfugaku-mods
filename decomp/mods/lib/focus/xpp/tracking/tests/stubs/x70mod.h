/* A hook becomes a function named after its stock function; the test supplies each handler##_stock. */
#define FM_ENTRY_ARGS_STOCK(handler, type) ((type *)handler##_stock)
#define FM_HOOK_ENTRY_ARGS(target, handler) int hook_##target(unsigned int *args); \
    int hook_##target(unsigned int *args) { return handler(args); } _Static_assert(1, "")
#define FM_HOOK_BL(site, fn) void *const hook_##site = (void *)(fn)
#ifdef __APPLE__
#define FM_ALIGNED_CALLBACK(name, impl) static __typeof__(impl) *const name = impl;
#else
#define FM_ALIGNED_CALLBACK(name, impl) __typeof__(impl) name __attribute__((alias(#impl)));
#endif
