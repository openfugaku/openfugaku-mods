/* X-T2 4.41 boot event sites (lib/event/xpp/boot.S).
 * Startup: the application entry 0xcf7c60 is instruction for instruction the X-T20's 0xceb018
 * (segmap_resident check, clear, then the startup call); it calls 0xcf0034, the twin of X-T20
 * 0xce3408, at 0xcf7c94 (word 0xebffe0e6) and resumes at 0xcf7c98.
 * Screen on: the flashloader 0xcf73f8 (224 instructions, as X-T20 0xcea7b0) calls load_seg7
 * 0xce43ac (family twin of X-T20 0xcd85f8) at instruction 104, as the X-T20 does, 0xcf75b8 (word 0xebffb37b),
 * and resumes at 0xcf75bc. */
#define XPP_BOOT_STARTUP_SITE 0x00cf7c94
#define XPP_BOOT_STARTUP_WORD 0xebffe0e6
#define XPP_BOOT_STARTUP_TARGET 0x00cf0034
#define XPP_BOOT_STARTUP_CONTINUATION 0x00cf7c98
#define XPP_BOOT_SCREEN_ON_SITE 0x00cf75b8
#define XPP_BOOT_SCREEN_ON_WORD 0xebffb37b
#define XPP_BOOT_SCREEN_ON_TARGET 0x00ce43ac
#define XPP_BOOT_SCREEN_ON_CONTINUATION 0x00cf75bc
/* Both sites lie more than 32 MiB below the mod region (the target's branch_reach "long"):
 * each becomes a long branch over the site and the next word, which no branch targets
 * (corpus xrefs). Startup: cmp r0, #0 at 0xcf7c98. Screen on: cpy r9, r0 at 0xcf75bc. */
#define XPP_BOOT_LONG 1
#define XPP_BOOT_STARTUP_NEXT 0xe3500000
#define XPP_BOOT_SCREEN_ON_NEXT 0xe1a09000
