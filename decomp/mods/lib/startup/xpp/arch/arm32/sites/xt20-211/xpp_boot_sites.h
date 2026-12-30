/* X-T20 2.11 boot event sites (lib/event/xpp/boot.S).
 * Startup: native interface initialization at 0xceb04c remains untouched. Observe
 * the following cmp r0, #0 at 0xceb050 (word 0xe3500000), then resume at 0xceb054.
 * Screen on: the flashloader 0xcea7b0 calls load_seg7 0xcd85f8 at 0xcea970 (word 0xebffb720)
 * and resumes at 0xcea974. */
#define XPP_BOOT_STARTUP_SITE 0x00ceb050
#define XPP_BOOT_STARTUP_WORD 0xe3500000
#define XPP_BOOT_STARTUP_CONTINUATION 0x00ceb054
#define XPP_BOOT_SCREEN_ON_SITE 0x00cea970
#define XPP_BOOT_SCREEN_ON_WORD 0xebffb720
#define XPP_BOOT_SCREEN_ON_TARGET 0x00cd85f8
#define XPP_BOOT_SCREEN_ON_CONTINUATION 0x00cea974
/* Both sites are in branch reach of the mod region: each becomes one branch. */
#define XPP_BOOT_LONG 0
