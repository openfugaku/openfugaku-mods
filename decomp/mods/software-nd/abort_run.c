#include "fm_burst_stack.h"
#include "fm_event.h"
#include "fm_input.h"
#include "fm_lifetime_drain.h"
#include "abort.h"
#include "capture.h"
#include "sequence.h"
#include "fm_shooting_requests.h"

extern struct software_nd_sequence software_nd_sequence;
struct software_nd_abort software_nd_abort;
static unsigned int posted, back_down;
static int binding_status;
static struct FM_ShootingTimer timer;

int software_nd_abort_active(void)
{
    return software_nd_abort.phase != ND_ABORT_IDLE && software_nd_abort.phase != ND_ABORT_DONE;
}
static int retain(void *unused)
{
    (void)unused;
    return software_nd_abort_active() ? 1 : 0;
}
static void work(void)
{
    int ready;
    posted=0;
    /* The sustained capture owner stops and drains a running producer. An
     * S1-only cancellation can restore immediately through the same backend. */
    if(!FM_BurstStack_active() && software_nd_capture_active()) {
        int status=software_nd_end();
        if(status)software_nd_abort.error=status;
    }
    ready=software_nd_user_restore_ready();
    if(!software_nd_capture_active() && ready) {
        software_nd_abort.phase=ready<0 ? ND_ABORT_ERROR : ND_ABORT_DONE;
        software_nd_abort.error=ready<0 ? ready : 0;
        software_nd_user_capture_finished();
        FM_ShootingRequests_stop(&timer);
    }
    x70_callback_returned();
}
static void poll(void)
{
    if (!software_nd_abort_active() || !__sync_bool_compare_and_swap(&posted,0,1)) return;
    x70_callback_issued();
    if (FM_ShootingRequests_post(work)) {posted=0;x70_callback_returned();}
}
int software_nd_cancel(int reason)
{
    int status;
    if (binding_status || !software_nd_capture_active() ||
        software_nd_sequence.phase==ND_SEQUENCE_SAVE ||
        software_nd_sequence.phase==ND_SEQUENCE_FINISHING) return -16;
    if(software_nd_abort_active())return -16;
    if(FM_BurstStack_active()) {
        status=FM_BurstStack_cancel(reason);
        if(status)return status;
    }
    software_nd_abort=(struct software_nd_abort){.phase=ND_ABORT_DRAIN,
        .reason=reason ? reason : -125};
    software_nd_user_cancel_planning();
    status=FM_ShootingRequests_repeat(&timer,100,poll);
    if (status) {software_nd_abort.phase=ND_ABORT_ERROR;software_nd_abort.error=status;return status;}
    poll();
    return 0;
}
static int key(unsigned int code,unsigned int operation,unsigned int phase)
{
    unsigned int active=software_nd_capture_active() &&
        ((software_nd_sequence.phase>=ND_SEQUENCE_CAPTURE &&
        software_nd_sequence.phase<=ND_SEQUENCE_SHOOTING) || software_nd_user_arming_active());
    (void)operation;
    if (code!=9 || (!back_down && !active && !software_nd_abort_active())) return 0;
    if (phase==FM_INPUT_KEY_RELEASE) back_down=0;
    else if (!phase && !back_down) {
        back_down=1;
        if (!software_nd_abort_active()) (void)software_nd_cancel(-125);
    }
    return 1;
}
static void initialize(void)
{
    if(!FM_BurstStack_supported())return;
    int hold=FM_ShootingRequests_hold(retain);
    binding_status=hold<0 ? hold : FM_Input_keyFilterRegister(key);
}
FM_ON(FM_BootScreenOn, initialize);
