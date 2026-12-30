#include <stdint.h>
#include "x70mod.h"
#include "fm_hook.h"

#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif

#include "fm_event.h"
#include "../../include/fm_movie_view.h"

FM_EVENT_DEFINE(FM_MovieViewPendingAsked);
extern const volatile uint32_t movdc_panel_slots[], movdc_panel_front;

/* Even the LCD's source can be marked free after a queue reset. Under
 * lock 0x12, redirect only collisions; Fuji still owns all slot states.
 * Return zero for stock, index+1 for a substitute, or -1 to skip. */
static int __attribute__((used)) panel_free(const volatile uint32_t *slots)
{
    if (slots != movdc_panel_slots) return 0;
    const void *pending = 0;
    FM_MovieViewPendingAsked_emit(&(struct FM_MovieViewPendingAsked){&pending});
    if (!pending) return 0;

    /* LCDC1 can still be scanning the previous picture. */
    uint32_t front = movdc_panel_front;
    int blocked = 0;
    for (unsigned int i = 0; i < 7; ++i) {
        const volatile uint32_t *slot = slots + i * 10;
        if ((uint8_t)slot[1]) continue;
        uint32_t base = slot[0];
        if (!base) continue;
        if (base != (uintptr_t)pending && base != front)
            return blocked ? (int)i + 1 : 0;
        blocked = 1;
    }
    return blocked ? -1 : 0;
}

FM_ARM32_THUNK __attribute__((used)) static void movie_view_panel_free(void)
{
    __asm__ volatile(
        "ldr r0, [fp, #-0x1c]\n"
        "push {r4, ip, lr}\n"
        FM_ARM32_ALIGN_SP_
        "bl panel_free\n"
        FM_ARM32_RESTORE_SP_
        "pop {r4, ip, lr}\n"
        "cmp r0, #0\n"
        "bgt 1f\n"
        "blt 2f\n"
        "ldr r1, [fp, #-0x1c]\n"
        "ldrb r3, [r1, #4]\n"
        FM_RESUME_AT(movdc_panel_free, 8)
        /* Use Fuji's checked, explicit-index claim at 0x241d424. */
        "1: sub r4, r0, #1\n"
        FM_RESUME_AT(movdc_panel_free, 0x84)
        /* 0x2402c78 treats 0xfffe as a skipped job, not a queue error. */
        "2: movw r5, #0xfffe\n"
        FM_RESUME_AT(movdc_panel_free, 0xbc));
}
FM_HOOK_LONG_BRANCH(movdc_panel_free, movie_view_panel_free);
