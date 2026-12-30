/* X-Processor 4: display_layer_commit writes each display's video layer source
 * size with `ldr r1,[r4,#0x15c]`, the register address in r0 and a call to the LCDC store
 * accessor (a single str). On both displays that call (desqueeze_sites.h) calls
 * FM_ScreenXp4_sourceCall instead, which passes the display's register shadow from r4 to
 * FM_ScreenXp4_videoSource(register, value, shadow) and returns to stock after the call. r0-r3, r12
 * and lr are free there, as across the stock call; the stack is aligned to eight bytes around the
 * C call. */
#include "x70mod.h"
#include "desqueeze_sites.h"

extern char display_layer_commit[];

FM_ARM32_THUNK __attribute__((used)) void FM_ScreenXp4_sourceCall(void)
{
    __asm__ volatile("mov r12, sp\n"
                     "bic sp, sp, #7\n"
                     "push {r12, lr}\n"
                     "mov r2, r4\n"
                     "bl FM_ScreenXp4_videoSource\n"
                     "pop {r12, lr}\n"
                     "mov sp, r12\n"
                     "bx lr\n");
}

/* Rear screen (LCDC 0xfffa9000) and viewfinder (LCDC 0xfff7a000). */
FM_HOOK_BL((X70MOD_ADDRESS)display_layer_commit + XP4_DESQUEEZE_REAR_SOURCE_OFFSET, FM_ScreenXp4_sourceCall);
FM_HOOK_BL((X70MOD_ADDRESS)display_layer_commit + XP4_DESQUEEZE_EVF_SOURCE_OFFSET, FM_ScreenXp4_sourceCall);
