/* Stock's ui_api_sys_deinit announces the power off first. The stock routine posts
 * the message during which syscont unmounts the SD card. Only the UI action table calls it, so the
 * hook is its entry: the table itself is constant data, read-only once the camera
 * runs, and a RAM install cannot write it. */
#include "x70mod.h"
#include "api.h"
#include "fm_event.h"
#include "../../include/fm_power.h"

extern unsigned long ui_api_sys_deinit(unsigned long a, unsigned long b,
                                       unsigned long c, unsigned long d);
void FM_PowerXp5Off_systemDeinit(void);

void FM_PowerXp5Off_powerOffStarting(void) { FM_PowerOffStarting_emit(); }

/* Keeps the caller's arguments, then replays the replaced stp and continues. */
__asm__(
    ".pushsection .text.FM_PowerXp5Off_systemDeinit,\"ax\",%progbits\n"
    ".balign 4\n"
    ".global FM_PowerXp5Off_systemDeinit\n"
    ".type FM_PowerXp5Off_systemDeinit,%function\n"
    "FM_PowerXp5Off_systemDeinit:\n"
    "    stp x29, x30, [sp, #-48]!\n"
    "    stp x0, x1, [sp, #16]\n"
    "    stp x2, x3, [sp, #32]\n"
    "    bl FM_PowerXp5Off_powerOffStarting\n"
    "    ldp x2, x3, [sp, #32]\n"
    "    ldp x0, x1, [sp, #16]\n"
    "    ldp x29, x30, [sp], #48\n"
    "    stp x29, x30, [sp, #-48]!\n"
    "    b ui_api_sys_deinit + 4\n"
    ".popsection\n");
FM_HOOK_INSN(&ui_api_sys_deinit, FM_PowerXp5Off_systemDeinit, 0xa9bd7bfdu, FM_PHASE_MAIN);
