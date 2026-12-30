/* The host has no stock call to replace: the test calls the replacement. */
#define FM_HOOK_BL(site, replacement) void (*const host_hook)(void) = (replacement)
