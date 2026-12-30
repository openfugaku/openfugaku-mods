/* The shutter button while ND is selected: half-press arms, full press captures. */
#include "fm_burst_settings.h"
#include "fm_burst_stack.h"
#include "fm_event.h"
#include "fm_frame_exposure.h"
#include "fm_shooting_requests.h"
#include "fm_features.h"
#include "fm_input.h"
#include "fm_lifetime_drain.h"
#include "arming.h"
#include "capture.h"
#include "sequence.h"
#include "abort.h"
#include "auto.h"
#include "control.h"
#include <string.h>

struct software_nd_arming software_nd_arming;
unsigned int software_nd_user_selected,software_nd_user_strength,software_nd_user_resolved;
static unsigned int pending_action,posted,internal[10][3];
static int binding_status;
int software_nd_user_enable_status;
static int plan_status;
static unsigned int enabling,enable_stops,disabling;
int software_nd_user_disable_status;
extern struct software_nd_sequence software_nd_sequence;
static int retain_user(void *unused)
{
    (void)unused;
    return software_nd_user_selected || enabling || disabling || posted ||
        software_nd_arming.phase!=ND_ARM_IDLE ? 1 : 0;
}
unsigned int software_nd_user_input_count;
unsigned int software_nd_user_inputs[16][6];

static unsigned int generation(void) { return FM_BurstSettings_changes()+1; }
int software_nd_user_error(void)
{
    return software_nd_user_selected && software_nd_arming.phase==ND_ARM_ERROR ? software_nd_arming.error : 0;
}
int software_nd_user_emit(unsigned int event)
{
    unsigned int code=event&~0xc0u,phase=(event&0xc0u)>>6;
    int status;
    if (code>=10 || phase>=3) return -22;
    ++internal[code][phase];
    status=FM_ShootingRequests_send(event);
    if (status) --internal[code][phase];
    return status;
}
static void work(void)
{
    unsigned int action=pending_action;
    int status=0;
    posted=0;pending_action=ND_ARM_WAIT;
    if (action==ND_ARM_PUBLISH_LOCK && software_nd_arming.phase==ND_ARM_LOCK) {
        if(!software_nd_user_strength && software_nd_auto.phase!=ND_AUTO_READY) {
            status=software_nd_arm_meter(&software_nd_arming);
            if(!status)status=software_nd_auto_start(generation(),FM_FrameExposure_manual());
            if(status){software_nd_user_metered(status,0);status=0;}
        } else status=software_nd_publish_lock();
    }
    else if (action==ND_ARM_START && software_nd_arming.phase==ND_ARM_CAPTURE) {
        status=software_nd_sequence_start(software_nd_duration_ms());
        if (!status) status=software_nd_user_emit(8);
    } else if (action==ND_ARM_PUBLISH_RESTORE && software_nd_arming.phase==ND_ARM_RESTORE)
        status=software_nd_end();
    if (status) {
        software_nd_arming.error=status;
        software_nd_arming.phase=ND_ARM_ERROR;
    }
    x70_callback_returned();
}
static void schedule(int action)
{
    int status;
    if (action<=ND_ARM_WAIT || action==ND_ARM_RESTORED) return;
    pending_action=(unsigned int)action;
    if (posted) return;
    posted=1;
    x70_callback_issued();
    status=FM_ShootingRequests_post(work);
    if (status) {
        posted=0;
        x70_callback_returned();
        software_nd_arming.error=status;
        software_nd_arming.phase=ND_ARM_ERROR;
    }
}
static void half_requested(const struct FM_HalfPressRequested *event)
{
    if (software_nd_user_selected && !software_nd_abort_active())
        (void)software_nd_arm_requested(&software_nd_arming,event->token,event->status);
}
FM_ON(FM_HalfPressRequested, half_requested);
static void half_completed(const struct FM_HalfPressCompleted *event)
{
    if (software_nd_user_selected && !software_nd_abort_active())
        schedule(software_nd_arm_completed(&software_nd_arming,event->token,generation()));
}
FM_ON(FM_HalfPressCompleted, half_completed);
static void settings_published(const struct FM_SettingsPublished *event)
{
    int action;
    if (!software_nd_user_selected && software_nd_arming.phase!=ND_ARM_RESTORE &&
        software_nd_control.phase!=ND_CONTROL_CONFIGURE) return;
    if(software_nd_control_completed(event->token))return;
    if(software_nd_auto_active()) {
        software_nd_auto_settings_completed(event->token,generation());
        return;
    }
    action=software_nd_arm_settings_completed(&software_nd_arming,event->token,generation());
    schedule(action);
    if (action==ND_ARM_RESTORED && disabling) {
        disabling=0;
        software_nd_user_disable_status=0;
    }
}
FM_ON(FM_SettingsPublished, settings_published);
static void publish_requested(const struct FM_SettingsPublishRequested *event)
{
    if(software_nd_control_requested(event->token,event->status))return;
    if(software_nd_auto_active())
        (void)software_nd_auto_settings_requested(event->token,event->status);
    else if (software_nd_user_selected || software_nd_arming.phase==ND_ARM_RESTORE)
        (void)software_nd_arm_settings_requested(&software_nd_arming,event->token,event->status);
}
FM_ON(FM_SettingsPublishRequested, publish_requested);

void software_nd_user_restore_failed(int status)
{
    software_nd_arming.error=status<0?status:-5;
    software_nd_arming.phase=ND_ARM_ERROR;
}
void software_nd_user_restoring(int borrowed)
{
    if (borrowed) (void)software_nd_arm_restore(&software_nd_arming);
    else software_nd_arming.phase=ND_ARM_IDLE;
}
int software_nd_user_restore_ready(void)
{
    if (software_nd_arming.phase==ND_ARM_IDLE) return 1;
    if (software_nd_arming.phase==ND_ARM_ERROR) return software_nd_arming.error;
    return 0;
}
static int eligible(void) { return FM_FrameExposure_shutterChosen(); }
int software_nd_user_capture_ready(void)
{
    return software_nd_user_selected && eligible() &&
        software_nd_arming.phase==ND_ARM_CAPTURE &&
        software_nd_arming.generation==generation() &&
        software_nd_arming.half_token && software_nd_arming.settings_token;
}
/* Auto may need several stops before a long requested shutter fits the
 * electronic range. Its provisional exposure must itself be supported. */
static int provisional(unsigned int policy,unsigned int *stops)
{
    unsigned int i;
    int tv,status=-34;
    if(policy){*stops=policy;return 0;}
    for(i=0;i<SOFTWARE_ND_CANDIDATES;i++) {
        status=software_nd_candidate_tv(i,&tv);
        if(!status){*stops=i;return 0;}
    }
    return status;
}
static int prepare_policy(void)
{
    unsigned int stops;
    int status=eligible() ? provisional(software_nd_user_strength,&stops) : -34;
    return plan_status=status ? status : software_nd_select_exposure(stops);
}
int software_nd_user_capability(void)
{
    unsigned int stops;
    int status=eligible() ? provisional(software_nd_user_strength,&stops) : -34;
    return status ? status : plan_status;
}
static int prepare_half(void)
{
    unsigned int stops;
    int status=provisional(software_nd_user_strength,&stops);
    if(!status && !software_nd_capture_active())status=software_nd_begin(stops);
    if (!status) status=prepare_policy();
    if (!status) {
        if(!software_nd_user_strength)software_nd_auto.phase=ND_AUTO_IDLE;
        status=software_nd_arm_half(&software_nd_arming,generation());
    }
    /* Admission failed before S1/lock ownership. Keep the picker and future
     * half-press usable; there is no armed generation to restore here. */
    if (status) software_nd_arming.error=status;
    return status;
}
static void half_starting(void)
{
    if(internal[7][0])--internal[7][0];
    if (!software_nd_control_closing() && software_nd_user_selected && software_nd_arming.phase==ND_ARM_IDLE && eligible())
        (void)prepare_half();
}
FM_ON(FM_HalfPressStarting, half_starting);
static void half_releasing(const struct FM_HalfPressReleasing *event)
{
    if(software_nd_user_selected && software_nd_arming.full_requested &&
       !software_nd_abort_active() && (software_nd_arming.phase==ND_ARM_HALF ||
       software_nd_arming.phase==ND_ARM_LOCK || software_nd_arming.phase==ND_ARM_METER)) {
        (void)software_nd_arm_release(&software_nd_arming);
        *event->keep=1;
    } else if(software_nd_arming.phase==ND_ARM_CAPTURE && FM_BurstStack_active() &&
              !FM_BurstStack_stopping())*event->keep=1;
}
FM_ON(FM_HalfPressReleasing, half_releasing);
static void half_released(const struct FM_HalfPressReleased *event)
{
    if(!event->status)FM_BurstStack_keysReleased();
    if(internal[7][2])--internal[7][2];
    if (software_nd_user_selected) schedule(software_nd_arm_release(&software_nd_arming));
}
FM_ON(FM_HalfPressReleased, half_released);
static int input(unsigned int code,unsigned int operation,unsigned int phase)
{
    int action;
    (void)operation;
    if ((code==7 || code==8) && software_nd_user_input_count<16) {
        unsigned int *row=software_nd_user_inputs[software_nd_user_input_count++];
        row[0]=code;row[1]=phase;row[2]=software_nd_arming.phase;
        row[3]=software_nd_user_selected;row[4]=eligible();
        row[5]=(phase>>6)<3 ? internal[code][phase>>6] : 0;
    }
    if (code<10 && (phase>>6)<3 && internal[code][phase>>6]) {
        --internal[code][phase>>6];return 0;
    }
    if (!software_nd_user_selected || (code!=7 && code!=8)) return 0;
    if (code==8) {
        if (!phase && eligible()) schedule(software_nd_arm_full(&software_nd_arming));
        return 1;
    }
    if (phase==FM_INPUT_KEY_RELEASE) {
        unsigned int committed=software_nd_arming.full_requested;
        action=software_nd_arm_release(&software_nd_arming);
        if(software_nd_arming.phase==ND_ARM_CANCEL_METER)software_nd_auto_stop(0);
        schedule(action);
        return committed!=0;
    }
    if (phase || software_nd_arming.phase!=ND_ARM_IDLE) return 1;
    if (!eligible()) return 1;
    /* The native S1 action prepares the authoritative half-press, including
     * events replayed from stock history. */
    return 0;
}
void software_nd_user_capture_finished(void)
{
    memset(internal,0,sizeof internal);
    software_nd_arming.full_requested=0;
}
static void changed(unsigned int ignored)
{
    (void)ignored;
    if (!software_nd_user_selected) return;
    if (software_nd_arming.phase==ND_ARM_IDLE) {
        (void)prepare_policy();
    } else if (software_nd_arming.phase==ND_ARM_CAPTURE) {
        software_nd_arming.error=-116;software_nd_arming.phase=ND_ARM_ERROR;
    } else {
        int action=software_nd_arm_invalidate(&software_nd_arming);
        if(software_nd_arming.phase==ND_ARM_CANCEL_METER)software_nd_auto_stop(-116);
        schedule(action);
    }
}
static void initialize(void)
{
    if(!FM_BurstStack_supported()){binding_status=-95;return;}
    int hold=FM_ShootingRequests_hold(retain_user);
    binding_status=hold<0 ? hold : FM_BurstSettings_ready();
    if (!binding_status) binding_status=FM_Input_keyFilterRegister(input);
    if (!binding_status) binding_status=FM_BurstSettings_observeChanges(changed);
}
FM_ON(FM_BootScreenOn, initialize);

void software_nd_user_metered(int status,unsigned int stops)
{
    int action;
    if(software_nd_abort_active()) {
        if(software_nd_arming.phase==ND_ARM_METER || software_nd_arming.phase==ND_ARM_CANCEL_METER) {
            software_nd_arming.phase=ND_ARM_IDLE;
            software_nd_arming.settings_token=0;
        }
        return;
    }
    if(!status)software_nd_user_resolved=stops;
    action=software_nd_arm_metered(&software_nd_arming,generation(),status);
    schedule(action);
}
void software_nd_user_cancel_planning(void)
{ software_nd_auto_stop(-125); }
int software_nd_user_arming_active(void)
{
    unsigned int phase=software_nd_arming.phase;
    return software_nd_user_selected && phase!=ND_ARM_IDLE && phase!=ND_ARM_CAPTURE && phase!=ND_ARM_RESTORE;
}
static int enable_now(unsigned int stops)
{
    if (binding_status || software_nd_user_selected || disabling ||
        software_nd_arming.phase!=ND_ARM_IDLE || stops>4) return -22;
    software_nd_user_strength=stops;
    software_nd_user_resolved=stops;
    software_nd_user_selected=1;
    software_nd_share_exposure();
    /* Publish the selected exposure without claiming the capture working set.
     * The native S1 action reserves the buffers before accepting the shutter. */
    plan_status=FM_BurstStack_storageStatus();
    if(!plan_status)(void)prepare_policy();
    return plan_status ? 0 : software_nd_publish_exposure();
}

static void enable_posted(void)
{
    software_nd_user_enable_status=enable_now(enable_stops);
    enabling=0;
    x70_callback_returned();
}
int software_nd_user_enable(unsigned int stops)
{
    int status;
    if(binding_status || software_nd_user_selected || disabling || FM_FEATURE_HIDDEN() ||
       software_nd_arming.phase!=ND_ARM_IDLE || stops>4)return -22;
    if(!__sync_bool_compare_and_swap(&enabling,0,1))return -16;
    enable_stops=stops;
    software_nd_user_enable_status=-115;
    x70_callback_issued();
    status=FM_ShootingRequests_post(enable_posted);
    if(status) {enabling=0;software_nd_user_enable_status=status;x70_callback_returned();}
    return status;
}

/* Disabling an idle selected mode still requires a native publication: the
 * constituent shutter modifier was also active between captures. Keep this
 * owner alive until that exact restoration completion has returned. */
static void disable_posted(void)
{
    int status;
    if (software_nd_arming.phase!=ND_ARM_IDLE || software_nd_abort_active() ||
        (software_nd_sequence.phase!=ND_SEQUENCE_IDLE &&
         software_nd_sequence.phase!=ND_SEQUENCE_COMPLETE &&
         software_nd_sequence.phase!=ND_SEQUENCE_ERROR) ||
        (FM_ShootingRequests_state() & (FM_ShootingState_HALF_PRESS | FM_ShootingState_SETTINGS))) {
        software_nd_user_disable_status=-16;
        disabling=0;
        x70_callback_returned();
        return;
    }
    software_nd_user_selected=0;
    software_nd_share_exposure();
    if (software_nd_capture_active()) status=software_nd_end();
    else {
        software_nd_user_restoring(1);
        status=software_nd_publish_exposure();
    }
    if (status) {
        software_nd_user_disable_status=status;
        software_nd_arming.error=status;
        software_nd_arming.phase=ND_ARM_ERROR;
    }
    x70_callback_returned();
}
int software_nd_user_disable(void)
{
    int status;
    if (binding_status || enabling || !software_nd_user_selected) return -22;
    if (!__sync_bool_compare_and_swap(&disabling,0,1)) return -16;
    software_nd_user_disable_status=-115;
    x70_callback_issued();
    status=FM_ShootingRequests_post(disable_posted);
    if (status) {
        disabling=0;
        software_nd_user_disable_status=status;
        x70_callback_returned();
    }
    return status;
}

/* Hidden: a selected SOFTWARE ND turns off, and enabling is refused. */
static void features_changed(void)
{
    if (FM_FEATURE_HIDDEN() && software_nd_control.selected) (void)software_nd_control_choose(0);
}
FM_ON(FM_FeaturesChanged, features_changed);
