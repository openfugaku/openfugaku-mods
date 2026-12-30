/* A boot subscriber runs before main. */
#define FM_EVENT(...)
#define FM_ON(event, function) \
    __attribute__((constructor)) static void function##_at_boot(void) { function(); }
