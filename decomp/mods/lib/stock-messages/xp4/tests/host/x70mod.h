/* Host stand-in for the firmware mod header: the hook installs nothing, it hands its replacement to the test. */
#ifndef TEST_STOCK_MESSAGES_X70MOD_H
#define TEST_STOCK_MESSAGES_X70MOD_H

#define FM_HOOK_BL(site, replacement) __typeof__(&(replacement)) const test_hook_##site = &(replacement)

#endif
