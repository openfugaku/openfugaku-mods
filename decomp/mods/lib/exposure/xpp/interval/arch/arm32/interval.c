/* X-T20 2.11: exposure during an interval timer run.
 *
 * Stock completes each AE report at metering_scene_report_call
 * (0x1773174: BL metering_adjust_scene_report(job, input, report)) and at
 * the capture meter path's second call site; the caller then copies report
 * words to the shooting program packet. lib/exposure/xpp/scene-report owns both
 * call sites and runs the adjustment; this FM_MeteringSceneReport
 * subscriber then replaces the completed primary value while an interval run
 * is active (UI_SETP_INTERVAL_STATUS 443 == 1). Stills alternate between the
 * live processor's site and the capture meter path's, so both are filtered.
 * A finished frame is seen through UI_SETP_INTERVAL_COUNT 441 changing.
 *
 * Within the interval: the completed report's primary value B (centi-EV) sets
 * the solver's Tv through Tv = B - Av + ISO (all centi-APEX; verified against
 * EXIF Tv/Av/ISO on the graph board), so raising B to at least
 * Av - ISO + slowest_Tv(interval) keeps the demanded Tv at the interval. Av and
 * ISO are the solver's current slots in the AE result struct. It applies in P
 * and A: shutter dial AUTO. It runs after smoothing. */
#include "x70mod.h"
#include "fm_hook.h"
#include "fm_event.h"
#include "fm_interval_exposure.h"
#include "fm_metering_report.h"
#include "../../../../include/fm_exposure_interval.h"

/* Backup-store getter (seg5 0xbed99c, via the 0xb510b8 wrapper stock's
 * interval state machine uses for UI_SETP_INTERVAL_STATUS at 0x13a368c):
 * ui_property_value's live64 path answers 0x7ffffffe for
 * INTERVAL_STATUS/COUNT (no conversion table), this one does not. */
extern int setp_get_body(int property, int bank);
extern unsigned int shutter_dial_group_key(void);
extern const unsigned char *volatile ae_result;

#define SETTING_INTERVAL_HOUR 435
#define SETTING_INTERVAL_MINUTE 436
#define SETTING_INTERVAL_SECOND 437
#define SETTING_INTERVAL_TIMES 438
#define SETTING_INTERVAL_COUNT 441
#define SETTING_INTERVAL_STATUS 443
#define SHUTTER_DIAL_AUTO_KEY 0x301bu /* first shutter-dial table entry (value 0 = AUTO) */
#define AE_AV_SLOT 0x2cu
#define AE_ISO_SLOT 0x5cu
#define NO_FLOOR (-2000000000)

static volatile int weight, within;
struct FM_IntervalExposure FM_ExposureInterval_frames;
/* Diagnostics for the graph checks: completed reports seen, those seen while a
 * run was active, replacements made, the last raw, baseline and published
 * primary values, and the last floor. */
volatile struct {
    unsigned int entries, reports, replacements;
    int status, raw, baseline, value, floor;
} FM_ExposureInterval_seen;
static volatile unsigned int busy;

bool FM_Exposure_intervalSmoothingSupported(void) { return true; }
bool FM_Exposure_intervalLimitSupported(void) { return true; }

void FM_Exposure_interval(const struct FM_ExposureInterval *setting)
{
    weight = setting->smoothing_weight;
    within = setting->within_interval;
}

static short half(const void *object, unsigned int offset)
{
    return *(const short *)((const unsigned char *)object + offset);
}

static int32_t counted; /* COUNT at the run's previous report */

/* The brightness whose exposure takes the whole interval, or NO_FLOOR while
 * nothing limits it. */
static int brightness_floor(void)
{
    const unsigned char *result;
    unsigned int seconds;
    if (!within ||
        !FM_IntervalExposure_still(&counted, setp_get_body(SETTING_INTERVAL_STATUS, 0) == 1,
                                   setp_get_body(SETTING_INTERVAL_COUNT, 0) & 0xffff,
                                   setp_get_body(SETTING_INTERVAL_TIMES, 0) & 0xffff) ||
        shutter_dial_group_key() != SHUTTER_DIAL_AUTO_KEY)
        return NO_FLOOR;
    seconds = (unsigned int)setp_get_body(SETTING_INTERVAL_HOUR, 0) * 3600u +
              (unsigned int)setp_get_body(SETTING_INTERVAL_MINUTE, 0) * 60u +
              (unsigned int)setp_get_body(SETTING_INTERVAL_SECOND, 0);
    if (!seconds) return NO_FLOOR;
    result = ae_result;
    FM_ExposureInterval_seen.floor = FM_IntervalExposure_slowestTv(seconds) +
        (result ? half(result, AE_AV_SLOT) - half(result, AE_ISO_SLOT) : 0);
    return FM_ExposureInterval_seen.floor;
}

/* The capture meter path's solver entry, whose chosen value comes from
 * pre-adjust halfwords rather than the report buffer. */
int FM_ExposureInterval_solve(int value)
{
    const int floor = brightness_floor();
    return value < floor ? floor : value;
}

__attribute__((naked)) void FM_ExposureInterval_solveEntry(void)
{
    __asm__ volatile(
        "push {r0-r3, lr}\n"
        "bl FM_ExposureInterval_solve\n"
        "str r0, [sp]\n"
        "pop {r0-r3, lr}\n"
        "movw ip, #" FM_HOOK_STRINGIFY(XPP_METERING_CAPTURE_SOLVE_TARGET_LO) "\n"
        "movt ip, #" FM_HOOK_STRINGIFY(XPP_METERING_CAPTURE_SOLVE_TARGET_HI) "\n"
        "bx ip");
}
FM_HOOK_BL(XPP_METERING_CAPTURE_SOLVE_CALL, FM_ExposureInterval_solveEntry);

static void report(const struct FM_MeteringSceneReport *scene)
{
    const int status = setp_get_body(SETTING_INTERVAL_STATUS, 0), percent = weight;
    unsigned int spins = 0;
    int raw, value, floor;
    ++FM_ExposureInterval_seen.entries;
    FM_ExposureInterval_seen.status = status;
    if (status != 1 || (!percent && !within)) {
        FM_IntervalExposure_end(&FM_ExposureInterval_frames);
        return;
    }
    /* Live and capture reports can overlap on the two cores. */
    while (!__sync_bool_compare_and_swap(&busy, 0, 1))
        if (++spins > 100000u) return;
    raw = value = half(scene->report, 0x18);
    if (percent)
        value = FM_IntervalExposure_smooth(&FM_ExposureInterval_frames, raw,
            (unsigned int)setp_get_body(SETTING_INTERVAL_COUNT, 0) & 0xffff, percent);
    floor = brightness_floor();
    if (value < floor) value = floor;
    if (value != raw) {
        FM_meteringReport_replace(scene, value);
        ++FM_ExposureInterval_seen.replacements;
    }
    ++FM_ExposureInterval_seen.reports;
    FM_ExposureInterval_seen.raw = raw;
    FM_ExposureInterval_seen.baseline = half(scene->job, 0x2c);
    FM_ExposureInterval_seen.value = value;
    __sync_synchronize();
    busy = 0;
}
FM_ON(FM_MeteringSceneReport, report);
