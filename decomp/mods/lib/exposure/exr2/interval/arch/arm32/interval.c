/* X-E2S 1.11: exposure during an interval timer run, after the X100VI 1.31
 * (modes) and the X-T4 2.12 (lib/interval-exposure). Smoothing averages each
 * AE report's brightness against the frames taken so far; the first frame is
 * unchanged. In M with a fixed ISO the metered value sets no exposure, so
 * smoothing has no effect there. interval-timer/NOTES.md has the evidence. */
#include "x70mod.h"
#include "fm_critical_sections.h"
#include "fm_interval_exposure.h"
#include "x70_metering.h"
#include "fm_still_run_events.h"
#include "ui/record/ui_input_settings.h"
#include "../../../../include/fm_exposure_interval.h"

#define SETTING_INTERVAL_STATUS 0x180   /* 1 while a run is active */
#define SETTING_INTERVAL_TIMES 0x17b    /* NUMBER OF TIMES */
#define SETTING_INTERVAL_COUNT 0x17e    /* frames taken in the active run */

#define MODE_RECORD_PROGRAM 33
#define MODE_RECORD_APERTURE 35

extern int ui_setting_get_current_profile_value_forward(int setting, int image);
int ui_compute_interval_seconds_from_settings(void);

/* AE reports run on core 1 and stills finish on CPU0: shared storage, which
 * the cross-core critical section below then keeps consistent. */
static X70_SHARED volatile int weight, within;
X70_SHARED struct FM_IntervalExposure FM_ExposureInterval_frames;
static X70_SHARED volatile unsigned int finished_frames;

bool FM_Exposure_intervalSmoothingSupported(void) { return true; }
bool FM_Exposure_intervalLimitSupported(void) { return true; }

void FM_Exposure_interval(const struct FM_ExposureInterval *setting)
{
    weight = setting->smoothing_weight;
    within = setting->within_interval;
}

static int run_active(void)
{
    return ui_setting_get_current_profile_value_forward(SETTING_INTERVAL_STATUS, 0) == 1;
}

/* lib/critical-sections: the short cross-core critical section. */
static X70_SHARED FM_CriticalLock smoothing_lock;

/* lib/metering: every completed AE report, live view included. Several stock
 * tasks report, on either core; the frame history changes only here, inside
 * the critical section, so each report reads a whole history. */
static int smooth(int value)
{
    FM_CriticalToken state;
    const int percent = weight;
    int result;
    if (!percent || !run_active()) {
        FM_IntervalExposure_end(&FM_ExposureInterval_frames);
        return value;
    }
    state = FM_Critical_lock(&smoothing_lock);
    result = FM_IntervalExposure_smooth(&FM_ExposureInterval_frames, value, finished_frames, percent);
    FM_Critical_unlock(&smoothing_lock, state);
    return result;
}

/* Each saved still; a repeat plane is the same still's JPEG after its RAW
 * preview. The next report adds the frame's metered value to the history. */
static void frame_taken(const struct FM_StillRunFinished *finished)
{
    if (!finished->encoded_again) ++finished_frames;
}
FM_ON(FM_StillRunFinished, frame_taken);

/* ---- The still's Tv no slower than the interval ------------------------ */

/* s54_prepare_selection_pipeline_snapshot builds each still's 0xa4-byte
 * request for the shutter driver; the request's Tv (centi-APEX, offset 0x78)
 * is this getter's result, and the driver counts its exposure frames from it.
 * A slower Tv is raised to the interval; ISO is unchanged, so a scene too dark
 * for the interval is underexposed, as on the X100VI. Only P and A choose Tv. */
void s54_prepare_selection_pipeline_snapshot(void);
int profile_get_slot_signed_worda(int handle, int slot);

static int32_t counted;   /* COUNT at the run's previous still */

static bool interval_still(void)
{
    return FM_IntervalExposure_still(&counted, run_active(),
        ui_setting_get_current_profile_value_forward(SETTING_INTERVAL_COUNT, 0),
        ui_setting_get_current_profile_value_forward(SETTING_INTERVAL_TIMES, 0));
}

static int still_tv(int handle, int slot)
{
    int tv = profile_get_slot_signed_worda(handle, slot), mode = ui_input_settings.record_mode, slowest;
    if (within && (mode == MODE_RECORD_PROGRAM || mode == MODE_RECORD_APERTURE) && interval_still()) {
        slowest = FM_IntervalExposure_slowestTv((unsigned int)ui_compute_interval_seconds_from_settings());
        if (tv < slowest) tv = slowest;
    }
    return tv;
}
FM_HOOK_CALL(s54_prepare_selection_pipeline_snapshot, profile_get_slot_signed_worda, 1, still_tv);

static void register_filter(void) { metering_register_report_filter(smooth); }
FM_CORE1_CODE(smooth);
FM_ON(FM_BootSettings, register_filter);
