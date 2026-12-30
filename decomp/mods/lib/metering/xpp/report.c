/* XPP report adapter. Native layouts and call-site proof are recorded in the
 * feature README; addresses are selected exclusively by the target bindings. */
/* Soft-float profiles (X-Processor 4) already keep VFP out; GCC 7.3.1 lacks the pragma. */
#ifndef __SOFTFP__
#pragma GCC target ("general-regs-only")
#endif
#include <stdint.h>

#include "fm_hook.h"
#include "fm_metering_report.h"
#include "x70_metering.h"
#include "FM_metering_xpp.h"
#include "FM_metering_xpp_layout.h"

extern const volatile unsigned char ui_mode[];
extern const unsigned char *const metering_working_request;
extern const short metering_averaged_primary[];
extern int metering_calibration_reference(unsigned int index);
extern void metering_adjust_scene_report(const void *,void *,void *);
extern char metering_preview_target[];
extern int metering_scene_forces_primary(unsigned int mode,unsigned int profile,unsigned int option);

static short grid[FM_METERING_HISTORY_CELLS];
static volatile unsigned int busy;
volatile unsigned int FM_metering_xpp_reports, FM_metering_xpp_report_replacements;
volatile int FM_metering_xpp_report_stock, FM_metering_xpp_report_value;
volatile int FM_metering_xpp_report_baseline, FM_metering_xpp_report_origin;
volatile int FM_metering_xpp_report_shift, FM_metering_xpp_report_mode;
volatile int FM_metering_xpp_report_published, FM_metering_xpp_report_copy;
short FM_metering_xpp_report_grid[FM_METERING_HISTORY_CELLS];

static short half(const void *object,unsigned int offset)
{ return *(const short *)((const unsigned char *)object+offset); }
static void put(void *object,unsigned int offset,int value)
{ *(short *)((unsigned char *)object+offset)=(short)value; }

unsigned int FM_metering_xpp_report_feature(const unsigned char *job)
{
    /* Match the original helper's predicate before its secondary flag. */
    if(metering_scene_forces_primary(job[0],job[XPP_METERING_JOB_PROFILE],job[XPP_METERING_JOB_OPTION])==1) return 0x0a;
    return job[XPP_METERING_JOB_SECONDARY] ? XPP_METERING_REPORT_SECONDARY:0x0a;
}

void FM_metering_xpp_report(const unsigned char *job,void *input,void *report)
{
    struct FM_queue_tag tag;
    struct metering_sample sample;
    struct metering_result result;
    unsigned int mode, chosen, i;
    int accepted=0;
    const short *luma;
    int shift;
    /* The native call already owns these objects. Never infer a selection from
     * current UI state or an unknown message. Highlight's report uses SPOT's
     * live-brightness normalization only after the request-copy hook accepted
     * a complete policy window; incomplete windows stay on stock Multi. */
    if(ui_mode[0]!=3 || !FM_metering_xpp_observing() ||
       !FM_metering_xpp_policy_available() ||
       !FM_metering_xpp_processing_request(&tag) ||
       !(tag.flags&METERING_JOB_FLAGS) || metering_working_request[XPP_METERING_PROCESS_PHOTOMETRY]!=1 ||
       !metering_needs_grid(tag.flags) ||
       !__sync_bool_compare_and_swap(&busy,0,1)) goto stock;
    luma=*(const short *const *)(job+XPP_METERING_JOB_LUMA);
    if(!luma) goto done;
    shift=(int)luma[0]-(int)metering_averaged_primary[0];
    if(!FM_metering_xpp_history(grid,half(metering_working_request,XPP_METERING_WORKING_WEIGHT),shift,&mode) ||
       mode!=0) goto done;
    chosen=FM_metering_xpp_report_feature(job);
    sample=(struct metering_sample){.luma=grid,.baseline=half(job,XPP_METERING_JOB_BASELINE),
        .origin=metering_calibration_reference(2),.stock=half(report,chosen),
        .mode=mode|tag.flags,.stage=METERING_SAMPLE_REPORT,.reset=0,.shift=shift};
    ++FM_metering_xpp_reports;
    if(metering_evaluate(&sample,&result)) {
        /* Native processor creates the equal primary/copy pair and carries
         * +0x1a downstream. Keep the unchosen native feature value unchanged. */
        put(report,0x16,result.value);put(report,0x18,result.value);
        put(report,0x1a,result.value);put(report,0x1c,result.value);
        put(report,0x1e,result.value);put(report,XPP_METERING_REPORT_SECONDARY_COPY,result.value);
        put(report,chosen,result.value);
        FM_metering_xpp_report_stock=sample.stock;
        FM_metering_xpp_report_value=result.value;
        FM_metering_xpp_report_baseline=sample.baseline;
        FM_metering_xpp_report_origin=sample.origin;
        FM_metering_xpp_report_shift=sample.shift;
        FM_metering_xpp_report_mode=(int)sample.mode;
        for(i=0;i<FM_METERING_HISTORY_CELLS;++i)
            FM_metering_xpp_report_grid[i]=grid[i];
        accepted=1;
    }
done:
    __sync_synchronize();busy=0;
stock:
    metering_adjust_scene_report(job,input,report);
    if(accepted && ui_mode[0]==3) {
        FM_metering_xpp_report_published=half(report,0x18);
        FM_metering_xpp_report_copy=half(report,0x1a);
        FM_metering_xpp_set_preview_brightness(FM_metering_xpp_report_copy - shift);
        ++FM_metering_xpp_report_replacements;
    }
}

static void adjust_scene_report(const struct FM_MeteringSceneAdjust *adjust)
{
    *adjust->handled = 1;
    /* A selected policy needs the history: keep it from here on. */
    if(!FM_metering_xpp_observing() && ui_mode[0]==3 && metering_selection_flags()) (void)FM_metering_xpp_record(1);
    FM_metering_xpp_report(adjust->job, adjust->input, adjust->report);
}
FM_ON(FM_MeteringSceneAdjust, adjust_scene_report);

/* lib/exposure/xpp/scene-report owns the call site and offers it to this
 * policy adapter in REC before the report's FM_MeteringSceneReport
 * subscribers; outside REC stock's adjustment runs untouched. */

#if XPP_METERING_PREVIEW_TARGET
/* RingEvNext still carries stock compensation and offsets. Use the scene
 * report from this job in place of its earlier normalized scene scalar.
 * Manual exposure simulation and the half-press branches supply their own
 * targets. Limit this to the normal still preview request. */
__attribute__((used)) static unsigned int preview_target(unsigned int target, int normalized)
{
    const unsigned char *request = metering_working_request;
    int brightness, corrected;

    if (request[0x6d] != 1 || request[0x84] != 0 || request[0x8c] != 0 ||
        request[0x93] != 0 || request[1] == 0x2f || request[1] == 0x38 ||
        !FM_metering_xpp_policy_available() ||
        !FM_metering_xpp_preview_brightness(&brightness))
        return target;
    corrected = (int16_t)target + brightness - normalized;
    if (corrected < INT16_MIN || corrected > INT16_MAX)
        return target;
    return (uint16_t)corrected;
}

#define PREVIEW_TARGET_STOCK_WORD 0xe3003f40
__attribute__((naked, used)) static void preview_target_entry(void)
{
    /* r6 is RingEvNext, r10 is the normalized scene scalar. A changed
     * target clears r5 (stock's settled flag) so stock recomputes gain and
     * publishes the new target. The next stock CMP replaces the flags. */
    __asm__ volatile("movw r3,:lower16:ui_mode\n"
                     "movt r3,:upper16:ui_mode\n"
                     "ldrb r3,[r3]\n"
                     "cmp r3,#3\n"
                     "bne 1f\n"
                     "push {r0-r3,r12,lr}\n"
                     "mov r0,r6\n"
                     "sxth r1,r10\n"
                     "bl preview_target\n"
                     "cmp r0,r6\n"
                     "movne r5,#0\n"
                     "mov r6,r0\n"
                     "pop {r0-r3,r12,lr}\n"
                     "1: .word " FM_HOOK_STRINGIFY(PREVIEW_TARGET_STOCK_WORD) "\n"
                     "b metering_preview_target + 4");
}
FM_HOOK_INSN((unsigned int)metering_preview_target, preview_target_entry, PREVIEW_TARGET_STOCK_WORD);
#endif
