/* Stock entry wrappers are ARM assembly. The host calls their C handlers. */
#define FM_HOOK_ENTRY_ARGS(target, handler)
#ifndef FM_HOOK_BL
#define FM_HOOK_BL(address, handler)
#endif
