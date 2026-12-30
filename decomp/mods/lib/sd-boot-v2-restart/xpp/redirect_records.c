#include "x70mod.h"

/* The expected words bind each redirect to the verified X-T20 2.11
 * instruction and to the register contract in redirect.S. */
#define REDIRECT(name, site, expected) \
    extern const unsigned char site[]; \
    extern void fm_xpp_restart_##name(void); \
    FM_HOOK_INSN((X70MOD_ADDRESS)site, fm_xpp_restart_##name, expected, FM_PHASE_MAIN)

REDIRECT(terminal, xpp_restart_terminal_site, 0xeb00062bu);
REDIRECT(peer, xpp_restart_peer_site, 0xe320f003u);
REDIRECT(master, xpp_restart_master_site, 0xe30d3040u);
REDIRECT(mcu_sleep, xpp_restart_mcu_sleep_site, 0xebd79b26u);
REDIRECT(gpio_sleep, xpp_restart_gpio_sleep_site, 0xebfffed7u);
REDIRECT(clock_sleep, xpp_restart_clock_sleep_site, 0xebd78729u);
REDIRECT(early_wake, xpp_restart_early_wake_site, 0xea000139u);
REDIRECT(skip_sleep, xpp_restart_skip_sleep_site, 0x1a000003u);
