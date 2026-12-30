/* Mach-O section names have 16 bytes at most: the events' sections under short names. */
#if defined(__clang__)
#define FM_EVENT_RECORD_ __attribute__((no_sanitize("address")))
#endif
#ifdef __APPLE__
#define SHORT_FM_PictureSeriesAsked "series"
#define SHORT_FM_PictureEffectsAsked "asked"
#define SHORT_FM_PictureEffectsFinish "finish"
#define SHORT_FM_BootSettings "boot1"
#define SHORT_FM_BootScreenOn "boot2"
#define SHORT_FM_BootBackground "boot3"
#define FM_EVENT_SECTION_(event) "__DATA," SHORT_##event
#define FM_EVENT_HOST_BOUND_start "start"
#define FM_EVENT_HOST_BOUND_stop "end"
#define FM_EVENT_RANGE_(event, side) \
    extern const FM_Subscriber __##side##_fm_ev_##event[] __asm__("section$" FM_EVENT_HOST_BOUND_##side "$__DATA$" SHORT_##event)
#endif
