/* The four stock functions of playback.h on the X-T4 2.12, and RAW CONVERSION's gates. */
#include "x70mod.h"
#include "fm_hook.h"
#include "playback.h"

/* Out of a branch's reach: the first two words jump to the handler, and these two run them for stock's own function. */
#define STOCK_BEHIND(name, first, second, address) \
    FM_ARM32_THUNK __attribute__((used)) void name##_words(void) \
    { \
        __asm__ volatile(".global " #name "\n.type " #name ", %function\n" #name ":\n" \
                         ".word " #first "\n.word " #second "\nldr pc, [pc, #-4]\n.word " #address " + 8\n"); \
    }
STOCK_BEHIND(FM_PlaybackLargePhoto_stock_check, 0xe5d03025, 0xe3530000, 0x0411ab88)    /* ldrb r3, [r0, #37]; cmp r3, #0 */
STOCK_BEHIND(FM_PlaybackLargePhoto_stock_job, 0xe92d4800, 0xe28db004, 0x04110b9c)     /* push {fp, lr}; add fp, sp, #4 */
STOCK_BEHIND(FM_PlaybackLargePhoto_stock_describe, 0xe92d4830, 0xe28db00c, 0x0411ba60) /* push {r4, r5, fp, lr}; add fp, sp, #12 */
STOCK_BEHIND(FM_PlaybackLargePhoto_stock_own, 0xe52db004, 0xe28db000, 0x0410dc70)     /* push {fp}; add fp, sp, #0 */

__attribute__((used)) static uint32_t size_checked(uint8_t *info)
{
    return FM_PlaybackLargePhoto_check(info, (uint32_t)__builtin_return_address(0));
}
FM_HOOK_LONG_BRANCH(0x0411AB88u, size_checked, 0xE5D03025u, 0xE3530000u);
FM_HOOK_LONG_BRANCH(0x04110B9Cu, FM_PlaybackLargePhoto_job, 0xE92D4800u, 0xE28DB004u);
FM_HOOK_LONG_BRANCH(0x0411BA60u, FM_PlaybackLargePhoto_describe, 0xE92D4830u, 0xE28DB00Cu);
FM_HOOK_LONG_BRANCH(0x0410DC70u, FM_PlaybackLargePhoto_own, 0xE52DB004u, 0xE28DB000u);

/* RAW CONVERSION's two gates, the playback menu's row and the button's, load "the camera's own file" with this instruction. The next
 * one compares r3 with 0, so the flags are free. No other register is touched. */
#define OWN_OR_CONVERTS(name, next) \
    FM_ARM32_THUNK __attribute__((used)) void name(void) \
    { \
        __asm__ volatile("ldrb r3, [r3, #1]\n cmp r3, #0\n bne 3f\n ldr r3, 1f\n ldrb r3, [r3]\n3: ldr pc, 2f\n" \
                         "1: .word FM_PlaybackLargePhoto_converts\n2: .word " #next "\n"); \
    }
OWN_OR_CONVERTS(convert_row_own, 0x0206B550)
OWN_OR_CONVERTS(convert_button_own, 0x02008BEC)
FM_HOOK_INSN(0x0206B54Cu, convert_row_own, 0xE5D33001u);
FM_HOOK_INSN(0x02008BE8u, convert_button_own, 0xE5D33001u);
