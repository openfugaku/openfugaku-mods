/* Drives one averaged photograph on the UI task. */
#include "fm_burst_stack.h"
#include "fm_shooting_requests.h"
#include "fm_lifetime_drain.h"
#include "sequence.h"
#include "capture.h"
#include "abort.h"

struct software_nd_sequence software_nd_sequence;
static volatile unsigned int posted;
static struct FM_ShootingTimer timer;
static void owner_tick(void)
{
    int status;
    posted=0;
    if (software_nd_sequence.phase==ND_SEQUENCE_FINISHING) {
        status=software_nd_user_restore_ready();
        if (status) {
            if(status<0)software_nd_sequence.error=status;
            software_nd_sequence.phase=software_nd_sequence.error ? ND_SEQUENCE_ERROR : ND_SEQUENCE_COMPLETE;
            software_nd_user_capture_finished();
            FM_ShootingRequests_stop(&timer);
        }
        x70_callback_returned();
        return;
    }
    status=FM_BurstStack_poll();
    software_nd_sequence.frames=FM_BurstStack_frames();
    if(FM_BurstStack_saving())software_nd_sequence.phase=ND_SEQUENCE_SAVE;
    if(status<0 && !software_nd_sequence.error)software_nd_sequence.error=status;
    /* Surface a lifecycle timeout immediately while retaining the native
     * resources until the producer and storage owners actually drain. */
    if(status<0 && FM_BurstStack_timedOut())
        software_nd_sequence.phase=ND_SEQUENCE_ERROR;
    if(status && !FM_BurstStack_active()) {
        software_nd_sequence.phase=ND_SEQUENCE_FINISHING;
        status=software_nd_end();
        if(status) {
            software_nd_sequence.error=status;
            software_nd_sequence.phase=ND_SEQUENCE_ERROR;
            FM_ShootingRequests_stop(&timer);
        }
    }
    x70_callback_returned();
}
static void poll(void)
{
    if (!__sync_bool_compare_and_swap(&posted,0,1)) return;
    x70_callback_issued();
    if (FM_ShootingRequests_post(owner_tick)) {posted=0;x70_callback_returned();}
}
int software_nd_sequence_start(unsigned int duration_ms)
{
    int status;
    if (!software_nd_capture_active() || !software_nd_user_capture_ready() ||
        FM_BurstStack_active()) return -22;
    software_nd_sequence=(struct software_nd_sequence){.phase=ND_SEQUENCE_SHOOTING,
        .target=duration_ms};
    status=FM_BurstStack_start(duration_ms,1,software_nd_user_emit);
    if(status) {
        software_nd_sequence.phase=ND_SEQUENCE_ERROR;
        software_nd_sequence.error=status;
        return status;
    }
    status=FM_ShootingRequests_repeat(&timer,10,poll);
    if(status) {
        software_nd_sequence.error=status;
        software_nd_sequence.phase=ND_SEQUENCE_ERROR;
        if(!FM_BurstStack_abortUnstarted(status))
            (void)software_nd_end();
    }
    return status;
}
