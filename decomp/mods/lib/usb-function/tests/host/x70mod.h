/* Host stand-in for the firmware mod header: a hook installs nothing here, it only keeps its replacement referenced. */
#ifndef TEST_USB_FUNCTION_X70MOD_H
#define TEST_USB_FUNCTION_X70MOD_H

#define FM_HOOK_BL(site, replacement) \
    static __typeof__(&(replacement)) const test_hook_##site __attribute__((used)) = &(replacement)
#define FM_HOOK_PTR(address, replacement, expected, phase) \
    static __typeof__(&(replacement)) const test_hook_##replacement __attribute__((used)) = &(replacement)

#endif
