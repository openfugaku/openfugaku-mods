/* Hooks the check calls itself, and the record byte a cancel sets. */
#define FM_HOOK_ENTRY(function, handler) enum { hook_##function##_##handler }
#define FM_STOCK(function) function
#define X70_SHARED
#define XPP_RECORD_CANCEL_OFFSET 2
