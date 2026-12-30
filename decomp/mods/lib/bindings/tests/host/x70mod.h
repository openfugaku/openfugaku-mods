/* Host stand-in for the firmware mod header: no linker sections, and FM_ON keeps its subscriber referenced. */
#ifndef TEST_XP4_X70MOD_H
#define TEST_XP4_X70MOD_H

#ifndef READ
#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))
#endif

#define X70_SHARED
#define FM_BootSettings test_boot_settings
#define FM_ON(event, fn) \
    static void (*const test_on_##fn)(void) __attribute__((used)) = (fn)

#endif
