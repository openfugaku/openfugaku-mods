#define FM_HOOK_BL(site, fn) void *const hook_##site = (void *)(fn)
#ifdef __APPLE__
#define FM_ALIGNED_CALLBACK(name, impl) static __typeof__(impl) *const name = impl;
#else
#define FM_ALIGNED_CALLBACK(name, impl) __typeof__(impl) name __attribute__((alias(#impl)));
#endif
