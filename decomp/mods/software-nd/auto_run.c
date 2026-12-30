#include "fm_lifetime_drain.h"
#include "fm_burst_settings.h"
#include "fm_frame_exposure.h"
#include "fm_shooting_requests.h"
#include "auto.h"
#include "capture.h"

struct software_nd_auto software_nd_auto;
static unsigned int posted,elapsed,notified;
static struct FM_ShootingTimer timer;
static void work(void);
int software_nd_auto_active(void)
{
    unsigned int phase=software_nd_auto.phase;
    return phase>=ND_AUTO_PUBLISH && phase<=ND_AUTO_FEEDBACK;
}
static int post(void)
{
    int status;
    if(!__sync_bool_compare_and_swap(&posted,0,1))return 0;
    x70_callback_issued();
    status=FM_ShootingRequests_post(work);
    if(status){posted=0;x70_callback_returned();}
    return status;
}
static void poll(void)
{
    if(!software_nd_auto_active())return;
    __sync_add_and_fetch(&elapsed,1);
    (void)post();
}
static void finish(void)
{
    if(!__sync_bool_compare_and_swap(&notified,0,1))return;
    FM_ShootingRequests_stop(&timer);
    FM_FrameExposure_watchMeter(false,0);
    software_nd_user_metered(software_nd_auto.error,software_nd_auto.selected);
}
static void apply(void)
{
    int status=software_nd_select_exposure(software_nd_auto.index);
    if(!status)status=software_nd_publish_exposure();
    if(status && software_nd_auto.phase!=ND_AUTO_ERROR) {
        (void)software_nd_auto_cancel(&software_nd_auto,status<0?status:-5);
    }
}
static void work(void)
{
    struct FM_FrameMeter meter;
    posted=0;
    if(software_nd_auto_active() && FM_BurstSettings_changes()+1!=software_nd_auto.generation)
        (void)software_nd_auto_cancel(&software_nd_auto,-116);
    if(software_nd_auto_active() && elapsed>100)
        (void)software_nd_auto_cancel(&software_nd_auto,-110);
    if(software_nd_auto.phase==ND_AUTO_FEEDBACK && FM_FrameExposure_meter(&meter))
        (void)software_nd_auto_feedback(&software_nd_auto,FM_BurstSettings_changes()+1,
            meter.report,meter.tv,meter.status,meter.residual);
    if(software_nd_auto.phase==ND_AUTO_PUBLISH)apply();
    if(software_nd_auto.phase==ND_AUTO_READY || software_nd_auto.phase==ND_AUTO_CANCELED ||
       software_nd_auto.phase==ND_AUTO_ERROR)finish();
    x70_callback_returned();
}
static void arrived(void) { if(software_nd_auto_active())(void)post(); }
int software_nd_auto_start(unsigned int generation,int manual)
{
    unsigned int i,mask=0;
    int tv[SOFTWARE_ND_CANDIDATES]={0},status;
    for(i=0;i<SOFTWARE_ND_CANDIDATES;i++)if(!software_nd_candidate_tv(i,&tv[i]))mask|=1u<<i;
    if(!mask)return -34;
    status=software_nd_auto_begin(&software_nd_auto,generation,manual,mask,tv);
    if(status<0)return status;
    elapsed=notified=0;
    FM_FrameExposure_watchMeter(true,arrived);
    status=FM_ShootingRequests_repeat(&timer,100,poll);
    if(!status)status=post();
    if(status){software_nd_auto.phase=ND_AUTO_ERROR;software_nd_auto.error=status;FM_ShootingRequests_stop(&timer);FM_FrameExposure_watchMeter(false,0);}
    return status;
}
void software_nd_auto_stop(int reason)
{
    if(!software_nd_auto_active())return;
    (void)software_nd_auto_cancel(&software_nd_auto,reason);
    (void)post();
}
int software_nd_auto_settings_requested(unsigned int token,int status)
{ return software_nd_auto_requested(&software_nd_auto,token,status); }
void software_nd_auto_settings_completed(unsigned int token,unsigned int generation)
{
    (void)software_nd_auto_completed(&software_nd_auto,token,generation,FM_FrameExposure_meterReports());
    (void)post();
}
