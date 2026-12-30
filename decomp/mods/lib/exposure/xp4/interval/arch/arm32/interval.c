/* X-S10 3.11: during an interval timer run in P or A, no exposure is longer
 * than the interval. ISO is not changed, so a scene too dark for the interval
 * comes out darker, as on the X100VI 1.31. Smoothing is stock's own setting
 * here, so it is not offered.
 *
 * The AE program's Tv limits builder (ae_tv_limits_build) fills a set of int16
 * limits, the fastest Tv in [0] and the slowest in [1], then calls its
 * normalizer (ae_tv_limits_normalize), which keeps every slow limit at or below
 * the fast one. Every AE solver clamps the shutter Tv into [limits[1], fast].
 * The call to the normalizer is replaced: during a run limits[1] is first
 * raised to the slowest Tv that fits the interval, so the normalizer and the
 * solvers then keep the shutter within it. Tv is centi-APEX,
 * 100 x log2(1/seconds), the unit the solvers use. The builder keeps its
 * request in r4 at that call; its exposure mode byte tells P and A apart
 * (target defines). */
#include "x70mod.h"
#include "fm_hook.h"
#include "fm_interval_exposure.h"
#include "../../../../include/fm_exposure_interval.h"

#if !defined(XP4_INTERVAL_PRIORITY_CALL) || !defined(XP4_INTERVAL_MODE_OFFSET) || \
    !defined(XP4_INTERVAL_MODE_P) || !defined(XP4_INTERVAL_MODE_A) || !defined(XP4_SETP_INTERVAL_HOUR)
#error "lib/exposure/xp4/interval: the target names the Tv limits normalizer call, the P and A mode bytes and UI_SETP_INTERVAL_HOUR"
#endif

/* Stock settings, UI_SETP_INTERVAL_HOUR .. _STATUS: consecutive ids in one order on every X-Processor 4 body, from a
 * different first id. */
enum {
    SETP_INTERVAL_HOUR = XP4_SETP_INTERVAL_HOUR, SETP_INTERVAL_MINUTE = XP4_SETP_INTERVAL_HOUR + 1,
    SETP_INTERVAL_SECOND = XP4_SETP_INTERVAL_HOUR + 2,
    SETP_INTERVAL_STATUS = XP4_SETP_INTERVAL_HOUR + 8,   /* 1 while a run is active */
};

extern unsigned int setp_get(unsigned int setting, unsigned int profile);
extern void ae_tv_limits_normalize(short *limits);
extern char ae_tv_limits_build[];

/* Set on the UI task, read on the AE task. */
static X70_SHARED volatile int within;
/* Checks: the raised limits, the last slow limit set and its interval. */
X70_SHARED volatile struct {
    unsigned int raised, seconds;
    int slowest;
} FM_ExposureInterval_seen;

bool FM_Exposure_intervalSmoothingSupported(void) { return false; }
bool FM_Exposure_intervalLimitSupported(void) { return true; }

void FM_Exposure_interval(const struct FM_ExposureInterval *setting)
{
    __atomic_store_n(&within, setting->within_interval, __ATOMIC_RELAXED);
}

static unsigned int interval_seconds(void)
{
    return (setp_get(SETP_INTERVAL_HOUR, 0) & 0xff) * 3600u + (setp_get(SETP_INTERVAL_MINUTE, 0) & 0xff) * 60u +
           (setp_get(SETP_INTERVAL_SECOND, 0) & 0xff);
}

/* The replaced call: limits is the builder's limits block, request its request
 * (r4 at the call). */
__attribute__((used)) static void limit_to_interval(short *limits, const unsigned char *request)
{
    unsigned int mode, seconds;
    int slowest;
    if (__atomic_load_n(&within, __ATOMIC_RELAXED) && request) {
        mode = request[XP4_INTERVAL_MODE_OFFSET];
        if ((mode == XP4_INTERVAL_MODE_P || mode == XP4_INTERVAL_MODE_A) &&
            setp_get(SETP_INTERVAL_STATUS, 0) == 1 && (seconds = interval_seconds()) != 0) {
            slowest = FM_IntervalExposure_slowestTv(seconds);
            if (limits[1] < slowest) {
                limits[1] = (short)slowest;
                FM_ExposureInterval_seen.slowest = slowest;
                FM_ExposureInterval_seen.seconds = seconds;
                __atomic_add_fetch(&FM_ExposureInterval_seen.raised, 1, __ATOMIC_RELAXED);
            }
        }
    }
    ae_tv_limits_normalize(limits);
}

/* r0 is the limits block (the stock call's argument); the builder's request
 * stays in r4. */
__attribute__((naked)) void FM_ExposureInterval_limitsCall(void)
{
    __asm__ volatile("mov r1, r4\n\tb limit_to_interval\n");
}
FM_HOOK_BL((unsigned int)ae_tv_limits_build + XP4_INTERVAL_PRIORITY_CALL, FM_ExposureInterval_limitsCall);
