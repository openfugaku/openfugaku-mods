/* The check calls the handlers itself. */
#define FM_ARM32_LONG_ENTRY_ARGS(target, handler) typedef char target##_answered_by_##handler
