/* The capture meter path's scene-report call site (target define
 * XPP_METERING_SCENE_REPORT_CALL2). Stills alternate between this path and
 * metering_scene_report_call, so a subscriber that filters every still's
 * exposure needs both; lib/metering/xpp's policy adapter uses only the first. */
#ifndef __SOFTFP__
#pragma GCC target ("general-regs-only")
#endif
#include "fm_event.h"
#include "fm_hook.h"
#include "fm_metering_report.h"

extern const volatile unsigned char ui_mode[];
extern void metering_adjust_scene_report(const void *job, void *input, void *report);

__attribute__((naked)) void FM_meteringReport_captureEntry(void)
{
    /* Preserve the native LR outside REC, including pre-REC/updater/JIG. */
    __asm__ volatile("movw ip,:lower16:ui_mode\n movt ip,:upper16:ui_mode\n"
                     "ldrb ip,[ip]\n cmp ip,#3\n bne 1f\n"
                     "b FM_meteringReport_capture\n"
                     "1: movw ip,:lower16:metering_adjust_scene_report\n"
                     "movt ip,:upper16:metering_adjust_scene_report\n"
                     "bx ip");
}
FM_HOOK_BL(XPP_METERING_SCENE_REPORT_CALL2, FM_meteringReport_captureEntry);
