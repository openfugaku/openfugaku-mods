#define X70_SHARED
#define FM_HOOK_BL(address, handler) enum { hook_##address##_##handler }
