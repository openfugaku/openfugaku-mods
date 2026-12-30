/* The capture owner: the working set of one averaged photograph, the shutter
 * its frames use, and giving the camera back. */
#include "fm_burst_settings.h"
#include "fm_burst_stack.h"
#include "fm_frame_exposure.h"
#include "fm_picture_exposure_time.h"
#include "fm_shooting_requests.h"
#include "exposure.h"
#include "fm_lifetime_drain.h"
#include "capture.h"
#include "abort.h"
#include "control.h"

static struct software_nd_exposure exposure;
static unsigned int plan_generation;
static int exposure_valid;
static int capture_hold;

struct {
    unsigned int active,shift;
    int status;
} software_nd;
static unsigned int processing_owned;
static int retain_capture(void *context)
{
    (void)context;
    return software_nd.active ? 1 : 0;
}
int software_nd_capture_active(void) { return software_nd.active; }
static unsigned int lock_enabled;
static int calculate_shutter(unsigned int shift,unsigned int generation,struct software_nd_exposure *out)
{
    return software_nd_duration_ms() ? software_nd_expose(0,shift,generation,out) : -34;
}
/* The camera's record task reads the frames' exposure and the metadata on its
 * own: hand both over whenever what they depend on changes. Final metadata
 * describes the selected acquisition interval. */
void software_nd_share_exposure(void)
{
    const unsigned int duration=software_nd.active ? software_nd_duration_ms() : 0;
    int tv=0;
    FM_FrameExposure_use((software_nd.active || software_nd_user_selected) && exposure_valid ? exposure.step : -1,
                         software_nd.active && lock_enabled);
    FM_FrameExposure_keepSelected(software_nd_user_selected || software_nd_control.selected);
    if(duration && software_nd_rational_tv(duration,1000,&tv)) {
        software_nd.status=-34;
        FM_PictureMetadata_exposureTime(0,0);
    } else FM_PictureMetadata_exposureTime(duration,tv);
}
static int plan_shutter(unsigned int shift)
{
    if(!++plan_generation)++plan_generation;
    int status=calculate_shutter(shift,plan_generation,&exposure);
    exposure_valid=status==0;
    software_nd_share_exposure();
    return status;
}
int software_nd_candidate_tv(unsigned int stops,int *tv)
{
    struct software_nd_exposure candidate;
    int status;
    if(!tv || stops>SOFTWARE_ND_MAX_STOPS)return -22;
    status=calculate_shutter(stops,1,&candidate);
    if(!status)*tv=candidate.actual_tv;
    return status;
}
int software_nd_select_exposure(unsigned int stops)
{
    int status;
    if((!software_nd.active && !software_nd_user_selected) || stops>SOFTWARE_ND_MAX_STOPS)return -22;
    status=plan_shutter(stops);
    if(!status)software_nd.shift=stops;
    return software_nd.status=status;
}

int software_nd_prepare_exposure(void)
{
    int status;
    if (!software_nd.active && !software_nd_user_selected) return -16;
    status=plan_shutter(software_nd.shift);
    return software_nd.status=status;
}
int software_nd_publish_exposure(void)
{
    return software_nd.status=FM_BurstSettings_publish();
}
int software_nd_publish_lock(void)
{
    lock_enabled=1;
    software_nd_share_exposure();
    FM_FrameExposure_lock();
    return software_nd.status=FM_BurstSettings_publish();
}
static struct FM_ShootingTimer restoration_timer;
static void restore_posted(void);
static void restore_poll(void)
{
    int status;
    x70_callback_issued();
    status=FM_ShootingRequests_post(restore_posted);
    if(status){software_nd_user_restore_failed(status);x70_callback_returned();}
}
static void restore_posted(void)
{
    int status;
    FM_ShootingRequests_stop(&restoration_timer);
    /* A quick S1 release can precede the half-press completion. Drain it
     * and S1-off's independent parameter request before issuing our own
     * restoration; stock can otherwise supersede our completion token. */
    if(FM_ShootingRequests_state() & (FM_ShootingState_HALF_PRESS | FM_ShootingState_HALF_RELEASE |
                                      FM_ShootingState_SETTINGS)) {
        status=FM_ShootingRequests_after(&restoration_timer,10,restore_poll);
        if(status)software_nd_user_restore_failed(status);
    } else {
        FM_FrameExposure_unlock();
        software_nd.status=FM_BurstSettings_publish();
        if(software_nd.status)software_nd_user_restore_failed(software_nd.status);
    }
    x70_callback_returned();
}
/* Reserve the complete streaming working set before S1 starts. */
int software_nd_begin(unsigned int shift)
{
    int status;
    if(software_nd.active || shift>SOFTWARE_ND_MAX_STOPS)return -1;
    if(FM_ShootingRequests_ready())return -16;
    status=FM_BurstStack_storageStatus();
    if(status)return software_nd.status=status;
    status=plan_shutter(shift);
    if(status)return software_nd.status=status;
    if(FM_BurstStack_retained())return software_nd.status=-16;
    software_nd.active=1;
    capture_hold=FM_ShootingRequests_hold(retain_capture);
    if(capture_hold<0) {software_nd.active=0;return capture_hold;}
    status=FM_BurstStack_reserve(plan_generation);
    if(status) {
        software_nd.active=0;
        software_nd_share_exposure();
        FM_ShootingRequests_unhold(capture_hold);capture_hold=0;
        return software_nd.status=status;
    }
    lock_enabled=0;
    software_nd.shift=shift;
    software_nd_share_exposure();
    return software_nd.status=0;
}
int software_nd_end(void)
{
    int status;
    if(!__sync_bool_compare_and_swap(&processing_owned,0,1))return -16;
    if(FM_BurstStack_retained() || FM_BurstStack_active()) {processing_owned=0;return -16;}
    status=FM_BurstStack_release();
    if(status) {processing_owned=0;return software_nd.status=status;}
    software_nd.active=0;
    if(software_nd_user_selected)(void)software_nd_prepare_exposure();
    else software_nd_share_exposure();
    software_nd_user_restoring(1);
    x70_callback_issued();
    status=FM_ShootingRequests_post(restore_posted);
    if(status)x70_callback_returned();
    if(capture_hold>0) {FM_ShootingRequests_unhold(capture_hold);capture_hold=0;}
    processing_owned=0;
    return status;
}
unsigned int software_nd_duration_ms(void) { return FM_FrameExposure_selectedMs(); }
