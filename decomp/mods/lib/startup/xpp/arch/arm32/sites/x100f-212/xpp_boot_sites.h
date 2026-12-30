/* X100F 2.12 boot event sites (lib/event/xpp/boot.S).
 * Startup: the application entry 0xcd3438 is the X-T20's 0xceb018 for 20 instructions but
 * one word (immediates and branch targets masked); it calls 0xccb850, the family twin of
 * X-T20 0xce3408 and its only caller, at 0xcd346c (word 0xebffe0f7). Native interface
 * initialization stays untouched: observe the following cmp r0, #0 at 0xcd3470 (word
 * 0xe3500000), then resume at 0xcd3474.
 * Screen on: the flashloader 0xcd2bd0 (prologue and offset as X-T20 0xcea7b0) calls
 * load_seg7 0xcc0b60 (family twin of X-T20 0xcd85f8; this is its only caller) at 0xcd2d90
 * (word 0xebffb772), as the X-T20 does at +0x1c0, and resumes at 0xcd2d94. */
#define XPP_BOOT_STARTUP_SITE 0x00cd3470
#define XPP_BOOT_STARTUP_WORD 0xe3500000
#define XPP_BOOT_STARTUP_CONTINUATION 0x00cd3474
#define XPP_BOOT_SCREEN_ON_SITE 0x00cd2d90
#define XPP_BOOT_SCREEN_ON_WORD 0xebffb772
#define XPP_BOOT_SCREEN_ON_TARGET 0x00cc0b60
#define XPP_BOOT_SCREEN_ON_CONTINUATION 0x00cd2d94
/* Both sites are within branch reach of the mod region (0x2af0000..0x2c00000 is less than
 * 32 MiB above them): each becomes one branch. */
#define XPP_BOOT_LONG 0
