/* Hooks the check calls itself. */
#define FM_HOOK_CALL(caller, callee, call, handler, phase) enum { hook_##caller##_calls_##handler }
