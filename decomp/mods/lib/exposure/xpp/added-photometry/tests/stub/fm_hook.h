#ifndef RAW_INPUT_TEST_HOOK_H
#define RAW_INPUT_TEST_HOOK_H
/* The check calls the handlers; the ARM entry thunk is covered by the hook
 * library's own tests. */
#define FM_ARM32_LONG_ENTRY_ARGS_WHEN_BYTE(target, handler, byte, value) extern char handler##_hooked[]
#define FM_ENTRY_ARGS_STOCK(handler, type) set_quality
#endif
