/* X-Pro2 5.11 boot event sites (lib/event/xpp/boot.S).
 * Startup: the application entry 0xba90a8 is the X-T20's 0xceb018 instruction for
 * instruction (immediates and branch targets masked, masked similarity 0.972, verified
 * 2026-12-05 by disassembly); it calls 0xba14b4, the twin of X-T20 0xce3408 (masked
 * similarity 0.966), at 0xba90dc. Native interface initialization stays untouched:
 * observe the following cmp r0, #0 at 0xba90e0 (word 0xe3500000), then resume at
 * 0xba90e4.
 * Screen on: the flashloader 0xba8840 (prologue and offset as X-T20 0xcea7b0, masked
 * similarity 0.991) calls load_seg7 0xb9571c (exact-fingerprint twin of X-T20 0xcd85f8)
 * at 0xba8a00 (word 0xebffb345), as the X-T20 does at +0x1c0, and resumes at 0xba8a04. */
#define XPP_BOOT_STARTUP_SITE 0x00ba90e0
#define XPP_BOOT_STARTUP_WORD 0xe3500000
#define XPP_BOOT_STARTUP_CONTINUATION 0x00ba90e4
#define XPP_BOOT_SCREEN_ON_SITE 0x00ba8a00
#define XPP_BOOT_SCREEN_ON_WORD 0xebffb345
#define XPP_BOOT_SCREEN_ON_TARGET 0x00b9571c
#define XPP_BOOT_SCREEN_ON_CONTINUATION 0x00ba8a04
/* Both sites are within branch reach of the card's mod region near 0x720000 (less than
 * 32 MiB below 0xba9000): each becomes one branch. */
#define XPP_BOOT_LONG 0
