/* metadata_submit_compression calls the table builder with (channel, scale, option, alternate) at
 * +0x50; the two instructions before the call load the last of them. */
#include "fm_hook.h"
#include "../../include/fm_still_jpeg.h"

FM_EVENT_DEFINE(FM_StillJpegTables);

__attribute__((used)) static void tables_emit(unsigned int *args)
{
    const struct FM_StillJpegTables event = { args };
    FM_StillJpegTables_emit(&event);
}

/* The function lies in overlay bank 2, 44 MiB from the mod region: out of branch reach, so a long
 * branch replaces `ldr r2, [r4, #0x18]` and `mov r0, r5`; the thunk replays both. r4 is the request,
 * r5 the channel, r1 the scale and r3 the alternate flag on entry. */
extern char metadata_submit_compression[];
FM_ARM32_THUNK __attribute__((used)) static void tables_thunk(void)
{
    __asm__ volatile(
        "ldr r2, [r4, #0x18]\n"
        "mov r0, r5\n"
        "push {r0-r3}\n"
        "push {r4, lr}\n"
        "add r0, sp, #8\n"
        FM_ARM32_ALIGN_SP_
        "bl tables_emit\n"
        FM_ARM32_RESTORE_SP_
        "pop {r4, lr}\n"
        "pop {r0-r3}\n"
        FM_RESUME_AT(metadata_submit_compression, 0x50));
}
FM_HOOK_LONG_BRANCH((unsigned int)metadata_submit_compression + 0x48, tables_thunk,
                     0xe5942018u, 0xe1a00005u);
