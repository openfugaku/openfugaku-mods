/* X-H1 2.15 boot event sites (lib/event/xpp/boot.S).
 * Startup: the application entry 0xd40870 is instruction for instruction the X-T20's 0xceb018
 * (masked shape similarity 1.000); it calls 0xd3867c, the twin of X-T20 0xce3408 (0.993), at
 * 0xd408a4 (word 0xebffdf74) and resumes at 0xd408a8.
 * Screen on: the flashloader 0xd40008 (the X-T20's 0xcea7b0, 1.000) calls load_seg7 0xd24c10
 * (the twin of X-T20 0xcd85f8, 1.000) at 0xd401c8 (word 0xebff9290) and resumes at 0xd401cc. */
#define XPP_BOOT_STARTUP_SITE 0x00d408a4
#define XPP_BOOT_STARTUP_WORD 0xebffdf74
#define XPP_BOOT_STARTUP_TARGET 0x00d3867c
#define XPP_BOOT_STARTUP_CONTINUATION 0x00d408a8
#define XPP_BOOT_SCREEN_ON_SITE 0x00d401c8
#define XPP_BOOT_SCREEN_ON_WORD 0xebff9290
#define XPP_BOOT_SCREEN_ON_TARGET 0x00d24c10
#define XPP_BOOT_SCREEN_ON_CONTINUATION 0x00d401cc
/* Both sites lie more than 32 MiB below the mod region 0x3100000 (the target's branch_reach
 * "long"): each becomes a long branch over the site and the next word, which no branch targets
 * (corpus xrefs; the bne at 0xd40884 targets the startup site itself). Startup: cmp r0, #0 at
 * 0xd408a8. Screen on: cpy r9, r0 at 0xd401cc. */
#define XPP_BOOT_LONG 1
#define XPP_BOOT_STARTUP_NEXT 0xe3500000
#define XPP_BOOT_SCREEN_ON_NEXT 0xe1a09000
