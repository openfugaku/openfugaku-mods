/* The one owner of stock's scene-report call sites (lib/metering/xpp-report,
 * README.md). Several mods change the completed report; each used to place its
 * own BL hook on metering_scene_report_call, and a card can hold only one.
 * This hook runs the adjustment (lib/metering/xpp's policy adapter when it is
 * on the card, else stock's) and then emits FM_MeteringSceneReport. */
#ifndef __SOFTFP__
#pragma GCC target ("general-regs-only")
#endif
#include "fm_hook.h"
#include "fm_metering_report.h"

extern const volatile unsigned char ui_mode[];
extern void metering_adjust_scene_report(const void *job, void *input, void *report);
extern int metering_scene_forces_primary(unsigned int mode, unsigned int profile, unsigned int option);
extern char metering_scene_report_call[];

FM_EVENT_DEFINE(FM_MeteringSceneReport);
FM_EVENT_DEFINE(FM_MeteringSceneAdjust);

/* Scene job offsets (metering_adjust_scene_report reads job+0x45/+0x69 for
 * the forces-primary helper; +0x48 selects the secondary feature word). */
#define JOB_PROFILE 0x45
#define JOB_SECONDARY 0x48
#define JOB_OPTION 0x69

volatile unsigned int FM_meteringReport_calls;

unsigned int FM_meteringReport_feature(const unsigned char *job)
{
    if (metering_scene_forces_primary(job[0], job[JOB_PROFILE], job[JOB_OPTION]) == 1) return 0x0a;
    return job[JOB_SECONDARY] ? 0x244 : 0x0a;
}

static void put(void *object, unsigned int offset, int value)
{
    *(short *)((unsigned char *)object + offset) = (short)value;
}

void FM_meteringReport_replace(const struct FM_MeteringSceneReport *scene, int value)
{
    unsigned int chosen = FM_meteringReport_feature(scene->job);
    put(scene->report, 0x16, value);
    put(scene->report, 0x18, value);
    put(scene->report, 0x1a, value);
    put(scene->report, 0x1c, value);
    put(scene->report, 0x1e, value);
    put(scene->report, 0x240, value);
    put(scene->report, chosen, value);
}

static void emit(const unsigned char *job, void *input, void *report)
{
    const struct FM_MeteringSceneReport scene = {job, input, report};
    ++FM_meteringReport_calls;
    FM_MeteringSceneReport_emit(&scene);
}

/* The live processor's call site: the policy adapter (if one answers), else
 * stock's adjustment, then the completed-report subscribers. */
void FM_meteringReport_scene(const unsigned char *job, void *input, void *report)
{
    int handled = 0;
    const struct FM_MeteringSceneAdjust adjust = {job, input, report, &handled};
    FM_MeteringSceneAdjust_emit(&adjust);
    if (!handled) metering_adjust_scene_report(job, input, report);
    emit(job, input, report);
}

/* The capture meter path's call site (call2/): stock's adjustment only, as
 * the policy adapter never hooked it, then the subscribers. */
void FM_meteringReport_capture(const unsigned char *job, void *input, void *report)
{
    metering_adjust_scene_report(job, input, report);
    emit(job, input, report);
}

__attribute__((naked)) void FM_meteringReport_sceneEntry(void)
{
    /* Preserve the native LR outside REC, including pre-REC/updater/JIG. */
    __asm__ volatile("movw ip,:lower16:ui_mode\n movt ip,:upper16:ui_mode\n"
                     "ldrb ip,[ip]\n cmp ip,#3\n bne 1f\n"
                     "b FM_meteringReport_scene\n"
                     "1: movw ip,:lower16:metering_adjust_scene_report\n"
                     "movt ip,:upper16:metering_adjust_scene_report\n"
                     "bx ip");
}
FM_HOOK_BL((unsigned int)metering_scene_report_call, FM_meteringReport_sceneEntry);
