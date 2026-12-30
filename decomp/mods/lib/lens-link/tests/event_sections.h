/* Mach-O has a 16-character section name limit. In the empty-client test,
 * the two linker bounds are simulated by one location on every host. */
#if FM_TEST_CLIENTS == 0
#define FM_EVENT_RANGE_(event, side) \
    extern const FM_Subscriber __##side##_fm_ev_##event[] __asm__("fm_test_empty_range")
#elif defined(__APPLE__)
#define FM_TEST_SECTION_FM_LensLinkPolicy "lenspolicy"
#define FM_TEST_SECTION_FM_BootSettings "boot1"
#define FM_TEST_SECTION_FM_BootScreenOn "boot2"
#define FM_TEST_SECTION_FM_BootBackground "boot3"
#define FM_EVENT_SECTION_(event) "__DATA," FM_TEST_SECTION_##event
#define FM_TEST_BOUND_start "start"
#define FM_TEST_BOUND_stop "end"
#define FM_EVENT_RANGE_(event, side) \
    extern const FM_Subscriber __##side##_fm_ev_##event[] \
        __asm__("section$" FM_TEST_BOUND_##side "$__DATA$" FM_TEST_SECTION_##event)
#endif
#if defined(__clang__)
#define FM_EVENT_RECORD_ __attribute__((no_sanitize("address")))
#endif
