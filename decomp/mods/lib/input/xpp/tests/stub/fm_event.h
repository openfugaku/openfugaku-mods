/* lib/event's boot registration, on the host: the check calls it. */
#define FM_ON(event, fn) void (*check_boot_handler)(void) = fn
