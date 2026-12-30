/* Runs on menu choices, DRIVE changes and at POWER off, not per frame: built for size. */
#pragma GCC optimize("Os")
#include "fm_event.h"
#include "fm_burst_stack.h"
#include "fm_drive_offer.h"
#include "fm_drive_picker.h"
#include "fm_frame_exposure.h"
#include "fm_input_movie.h"
#include "fm_shooting_requests.h"
#include "fm_input.h"
#include "fm_lifetime_drain.h"
#include "context.h"
#include "control.h"
#include "capture.h"
#include "sequence.h"
#include "arming.h"
#include "abort.h"
extern struct software_nd_sequence software_nd_sequence;
extern struct software_nd_arming software_nd_arming;
extern int software_nd_user_disable_status,software_nd_user_enable_status;
extern unsigned int software_nd_user_strength;
struct software_nd_context software_nd_context;
static unsigned int posted,forward_mask,entry_generation,resume_strength;
static int binding_status;
static unsigned int returning;
static unsigned int focal_drive_open, focal_drive_seen, focal_drive_changed;

static void note_drive_picker(const struct FM_DrivePickerChanged *event)
{
    switch (event->phase) {
    case FM_DRIVE_PICKER_OPENED:
        focal_drive_open = focal_drive_seen = 1;
        break;
    case FM_DRIVE_PICKER_APPLIED:
        focal_drive_changed = 1;
        break;
    case FM_DRIVE_PICKER_CLOSED:
        focal_drive_open = 0;
        break;
    }
}
FM_ON(FM_DrivePickerChanged, note_drive_picker);
static struct FM_ShootingTimer timer;
static int retain(void *unused)
{
    (void)unused;
    return software_nd_context.phase!=ND_CONTEXT_IDLE || posted ? 1 : 0;
}
static void work(void)
{
    struct software_nd_context_input in={0};
    unsigned int phase=software_nd_sequence.phase,context_phase=software_nd_context.phase;
    const unsigned int state=FM_ShootingRequests_state();
    int action,status=0;
    posted=0;
    in.active=software_nd_capture_active();
    in.arming=software_nd_arming.phase!=ND_ARM_IDLE;
    in.capturing=phase>=ND_SEQUENCE_CAPTURE && phase<=ND_SEQUENCE_SHOOTING;
    in.saving=phase==ND_SEQUENCE_SAVE || phase==ND_SEQUENCE_FINISHING;
    in.aborting=software_nd_abort_active();
    in.transitioning=software_nd_control.phase==ND_CONTROL_CONFIGURE ||
        software_nd_control.phase==ND_CONTROL_ENABLE || software_nd_control.phase==ND_CONTROL_ENABLING ||
        software_nd_control.phase==ND_CONTROL_DISABLING;
    in.selected=software_nd_user_selected;
    in.disable_status=software_nd_user_disable_status;
    in.enable_status=software_nd_user_enable_status;
    const int drive = software_nd_context.key == 23;
    in.away=software_nd_context.key==51 ? (state & FM_ShootingState_MOVIE)!=0 :
        drive ? focal_drive_seen || (state & FM_ShootingState_DRIVE)!=0 : (state & FM_ShootingState_PLAYBACK)!=0;
    in.ready=(!drive || !focal_drive_open) && !(state & (FM_SHOOTING_BUSY | FM_ShootingState_MOVIE));
    in.compatible=FM_FrameExposure_shutterChosen() && software_nd_control.phase==ND_CONTROL_IDLE;
    in.changed=(drive && focal_drive_changed) || FM_DriveOffer_commits()!=entry_generation;
    if(software_nd_control_closing()) {
        in.compatible=0;
        /* No need to enter another context when shutdown overtakes its
         * initial drain. Once away, return through the native input owner. */
        if(context_phase<=ND_CONTEXT_REPLAY && !in.active && !in.arming &&
           !in.capturing && !in.saving && !in.aborting && !in.selected && !in.transitioning) {
            software_nd_context=(struct software_nd_context){0};
            FM_ShootingRequests_stop(&timer);
            x70_callback_returned();
            return;
        }
        if(in.away && !returning && (software_nd_context.key==11 || software_nd_context.key==51)) {
            returning=1;forward_mask=3;
            status=FM_ShootingRequests_send(software_nd_context.key);
            if(!status)status=FM_ShootingRequests_send(software_nd_context.key|FM_INPUT_KEY_RELEASE);
            if(status){software_nd_context.phase=ND_CONTEXT_ERROR;software_nd_context.error=status;}
        }
    }
    action=software_nd_context_poll(&software_nd_context,&in);
    if(context_phase==ND_CONTEXT_RETURN && software_nd_context.phase==ND_CONTEXT_IDLE)
        software_nd_control_context_changed(0);
    if(action==ND_CONTEXT_CANCEL)status=software_nd_cancel(-125);
    else if(action==ND_CONTEXT_OFF)status=software_nd_user_disable();
    else if(action==ND_CONTEXT_RESUME)status=software_nd_user_enable(resume_strength);
    else if(action==ND_CONTEXT_FORWARD) {
        forward_mask=3;
        status=FM_ShootingRequests_send(software_nd_context.key);
        if(!status)status=FM_ShootingRequests_send(software_nd_context.key|FM_INPUT_KEY_RELEASE);
    }
    if(action>ND_CONTEXT_WAIT)
        (void)software_nd_context_result(&software_nd_context,(unsigned int)action,status);
    if(software_nd_context.phase==ND_CONTEXT_IDLE || software_nd_context.phase==ND_CONTEXT_ERROR)
        FM_ShootingRequests_stop(&timer);
    x70_callback_returned();
}
static void poll(void)
{
    if(!__sync_bool_compare_and_swap(&posted,0,1))return;
    x70_callback_issued();
    if(FM_ShootingRequests_post(work)){posted=0;x70_callback_returned();}
}
static void begin(unsigned int code,unsigned int down)
{
    int status;
    entry_generation=FM_DriveOffer_commits();
    focal_drive_seen = focal_drive_changed = 0;
    resume_strength=software_nd_user_strength;
    status=software_nd_context_begin(&software_nd_context,code);
    if(!status) {
        software_nd_context.down=down;
        status=FM_ShootingRequests_repeat(&timer,100,poll);
    }
    if(status){software_nd_context.phase=ND_CONTEXT_ERROR;software_nd_context.error=status;}
    else poll();
}
/* The movie action may come from any button; it skips the key filters. */
static void movie_asked(const struct FM_MovieActionAsked *asked)
{
    if(software_nd_control_closing()) {*asked->taken=1;return;}
    if(binding_status || (!software_nd_user_selected && software_nd_control.phase==ND_CONTROL_IDLE))return;
    if(!asked->phase && software_nd_context.phase==ND_CONTEXT_IDLE)begin(51,0);
    *asked->taken=1;
}
FM_ON(FM_MovieActionAsked, movie_asked);
int software_nd_context_key(unsigned int code,unsigned int operation,unsigned int phase)
{
    unsigned int bit=phase==FM_INPUT_KEY_PRESS ? 1 : phase==FM_INPUT_KEY_RELEASE ? 2 : 0;
    (void)operation;
    if(code==software_nd_context.key && bit && (forward_mask&bit)) {
        forward_mask&=~bit;
        if(!forward_mask)software_nd_context_forwarded(&software_nd_context);
        return 0;
    }
    if(software_nd_control_closing() && (code==11 || code==23 || code==51))return 1;
    if(software_nd_context.phase==ND_CONTEXT_AWAY || software_nd_context.phase==ND_CONTEXT_RETURN) {
        /* Native controls must be able to leave playback, DRIVE or movie.
         * S2 waits until the selected capture owner has been restored. */
        return code==8;
    }
    if(software_nd_context.phase!=ND_CONTEXT_IDLE) {
        if((code==7 || code==8) && !phase)return 1;
        if(code!=11 && code!=23 && code!=51)return 0;
        if(code==software_nd_context.key && phase==FM_INPUT_KEY_RELEASE)
            software_nd_context_released(&software_nd_context);
        return 1;
    }
    if(binding_status || (!software_nd_user_selected && software_nd_control.phase==ND_CONTROL_IDLE) ||
       (code!=11 && code!=23 && code!=51))return 0;
    if(phase)return 1;
    begin(code,1);
    return 1;
}
static void initialize(void)
{
    if(!FM_BurstStack_supported())return;
    int hold=FM_ShootingRequests_hold(retain);
    binding_status=hold<0 ? hold : FM_Input_keyFilterRegister(software_nd_context_key);
}
FM_ON(FM_BootScreenOn, initialize);
