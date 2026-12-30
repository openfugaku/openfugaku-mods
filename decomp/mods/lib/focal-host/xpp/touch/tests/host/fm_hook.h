/* The checks feed touch.c through FM_FocalHost_touchSubmit; its stock hook stays unattached.
 * x70mod.h has already included the real header, which defines the hook on hosts other than arm64. */
#ifndef XPP_TOUCH_CHECK_FM_HOOK_H
#define XPP_TOUCH_CHECK_FM_HOOK_H
#undef FM_HOOK_ENTRY_ARGS
#define FM_HOOK_ENTRY_ARGS(target, handler) int handler(unsigned int *args)
#endif
