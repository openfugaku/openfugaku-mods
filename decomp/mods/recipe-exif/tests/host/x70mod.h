/* The Cortex-A7 UserComment part on the host: no hook and no shared placement. */
#define X70_SHARED
#define FM_STOCK_WORD(symbol) 0u
#define FM_HOOK_ENTRY_ARGS_OBSERVER(target, observer, expected) struct FM_hostHook_##target
