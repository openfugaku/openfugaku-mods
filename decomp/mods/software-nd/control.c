/* Runs on menu choices, DRIVE changes and at POWER off, not per frame: built for size. */
#pragma GCC optimize("Os")
#include "fm_event.h"
#include "fm_features.h"
#include "fm_input.h"
#include "fm_lifetime_drain.h"
#include "fm_burst_settings.h"
#include "fm_burst_stack.h"
#include "fm_drive_mode_records.h"
#include "fm_shooting_requests.h"
#include "control.h"
#include "strength.h"
#include "context.h"
extern struct software_nd_context software_nd_context;
#include "capture.h"
#include "sequence.h"
#include "arming.h"
#include "abort.h"
extern struct software_nd_sequence software_nd_sequence;
extern struct software_nd_arming software_nd_arming;
extern unsigned int software_nd_user_strength;
extern int software_nd_user_disable_status,software_nd_user_enable_status;
struct software_nd_control software_nd_control;
static unsigned int posted,config_generation,config_selected,view_generation;
static int binding_status;
static FM_BurstSettingsApply native_apply;
static const void *native_context;
static unsigned int native_key;
static unsigned int closing,saved_choice;
static struct x70_lifetime_drain drain;
static struct FM_ShootingTimer timer;
static void poll(void);
static int retain(void *unused)
{
    (void)unused;
    return software_nd_control.selected || software_nd_control.phase!=ND_CONTROL_IDLE || posted ? 1 : 0;
}
static void fail(int status)
{ software_nd_control.error=status<0?status:-5;software_nd_control.phase=ND_CONTROL_ERROR; }
static int ui_ready(void) { return !(FM_ShootingRequests_state() & FM_SHOOTING_BUSY); }
/* A stock menu covers the shooting display. */
static int menu_covers(void)
{
    return (FM_ShootingRequests_state() & (FM_ShootingState_NOT_SHOOTING | FM_ShootingState_MENU)) == FM_ShootingState_MENU;
}
static void configure(void)
{
    int status=0;
    config_generation=software_nd_control.generation;
    config_selected=software_nd_control.selected;
    if(config_selected)status=FM_BurstSettings_borrow();
    else {
        FM_BurstSettingsApply apply=native_apply;
        native_apply=0;
        FM_BurstSettings_giveBack(apply,native_context,native_key);
    }
    if(status){fail(status);return;}
    software_nd_control.phase=ND_CONTROL_CONFIGURE;
    status=FM_BurstSettings_publish();
    if(status)fail(status);
}
static void work(void)
{
    unsigned int phase=software_nd_control.phase;
    int status=0;
    posted=0;
    if(closing && menu_covers() &&
       !(software_nd_context.phase==ND_CONTEXT_AWAY && software_nd_context.key==23)) {
        /* Let native BACK close the picker before starting abort. An active
         * abort consumes BACK and would swallow this close request. */
        FM_ShootingRequests_closeMenu();
        goto done;
    }
    if(software_nd_context.phase!=ND_CONTEXT_IDLE) {
        if(phase==ND_CONTROL_ENABLE)software_nd_control.phase=ND_CONTROL_DRAIN;
        if(phase==ND_CONTROL_DRAIN || phase==ND_CONTROL_ENABLE)goto done;
    }
    if(phase==ND_CONTROL_DRAIN) {
        if(software_nd_sequence.phase==ND_SEQUENCE_SAVE || software_nd_sequence.phase==ND_SEQUENCE_FINISHING ||
           software_nd_abort_active())goto done;
        if(software_nd_capture_active()) {status=software_nd_cancel(-125);if(status)fail(status);goto done;}
        /* Parameters published over an open menu never complete. */
        if(software_nd_arming.phase!=ND_ARM_IDLE || !ui_ready())goto done;
        if(software_nd_user_selected) {
            status=software_nd_user_disable();
            if(!status)software_nd_control.phase=ND_CONTROL_DISABLING;
        } else configure();
    } else if(phase==ND_CONTROL_DISABLING) {
        status=software_nd_user_disable_status;
        if(status==-115){status=0;goto done;}
        if(!status)software_nd_control.phase=ND_CONTROL_DRAIN;
    } else if(phase==ND_CONTROL_ENABLE) {
        status=software_nd_user_enable(software_nd_control.strength);
        if(!status)software_nd_control.phase=ND_CONTROL_ENABLING;
    } else if(phase==ND_CONTROL_ENABLING) {
        status=software_nd_user_enable_status;
        if(status==-115){status=0;goto done;}
        if(!status) {
            if(software_nd_control.token)goto done;
            software_nd_control.applied=config_generation;
            software_nd_control.phase=software_nd_control.generation==config_generation ? ND_CONTROL_IDLE : ND_CONTROL_DRAIN;
        }
    }
    if(status)fail(status);
done:
    if(software_nd_control.phase==ND_CONTROL_IDLE && software_nd_control.applied!=view_generation) {
        view_generation=software_nd_control.applied;
        FM_ShootingRequests_redraw();
    }
    if(software_nd_control.phase==ND_CONTROL_IDLE || software_nd_control.phase==ND_CONTROL_ERROR)
        FM_ShootingRequests_stop(&timer);
    x70_callback_returned();
}
static void poll(void)
{
    if(!__sync_bool_compare_and_swap(&posted,0,1))return;
    x70_callback_issued();
    if(FM_ShootingRequests_post(work)){posted=0;x70_callback_returned();}
}
unsigned int software_nd_control_choice(void)
{ return software_nd_control.selected ? software_nd_control.strength+1 : 0; }
static int request(unsigned int choice,void (*apply)(const void *,unsigned int),const void *context,unsigned int key)
{
    int status;
    if(binding_status || choice>5)return -22;
    if(software_nd_control.phase==ND_CONTROL_ERROR && software_nd_control.token)return -16;
    native_apply=apply;native_context=context;native_key=key;
    software_nd_control.selected=choice!=0;
    software_nd_share_exposure();
    if(choice)software_nd_control.strength=choice-1;
    if(!++software_nd_control.generation)++software_nd_control.generation;
    software_nd_control.error=0;
    if(!closing)software_nd_settings_changed();
    if(software_nd_control.phase==ND_CONTROL_IDLE || software_nd_control.phase==ND_CONTROL_ERROR)
        software_nd_control.phase=ND_CONTROL_DRAIN;
    status=FM_ShootingRequests_repeat(&timer,100,poll);
    if(status)fail(status);else poll();
    return status;
}
int software_nd_control_choose(unsigned int choice)
{return closing ? -108 : request(FM_FEATURE_HIDDEN() ? 0 : choice,0,0,0);}
int software_nd_control_leave(void (*apply)(const void *,unsigned int),const void *context,unsigned int key)
{
    if(closing)return -108;
    if(!apply)return -22;
    if(!software_nd_control.selected && software_nd_control.phase==ND_CONTROL_IDLE &&
       !software_nd_user_selected && !software_nd_capture_active()) {
        apply(context,key);return 0;
    }
    return request(0,apply,context,key);
}
int software_nd_control_requested(unsigned int token,int status)
{
    if(software_nd_control.phase!=ND_CONTROL_CONFIGURE && software_nd_control.phase!=ND_CONTROL_ENABLING)return 0;
    if(status || token>>16!=0x20d || software_nd_control.token)fail(status?status:-22);
    else software_nd_control.token=token;
    return 1;
}
int software_nd_control_completed(unsigned int token)
{
    if((software_nd_control.phase!=ND_CONTROL_CONFIGURE && software_nd_control.phase!=ND_CONTROL_ENABLING) ||
       !token || token!=software_nd_control.token)return 0;
    software_nd_control.token=0;
    if(software_nd_control.phase==ND_CONTROL_ENABLING) {poll();return 1;}
    if(software_nd_control.generation!=config_generation)software_nd_control.phase=ND_CONTROL_DRAIN;
    else if(config_selected)software_nd_control.phase=ND_CONTROL_ENABLE;
    else {
        software_nd_control.applied=config_generation;
        software_nd_control.phase=ND_CONTROL_IDLE;
    }
    poll();return 1;
}
void software_nd_control_context_changed(int stock)
{
    /* DRIVE is still ND's when a mode change ended it, and the user's after a
     * stock choice. Both leave through the same drain and way back. */
    if(software_nd_control.phase==ND_CONTROL_IDLE && (software_nd_control.selected || FM_BurstSettings_lent()))
        (void)request(0,stock ? FM_BurstSettings_driveChosen : 0,0,0);
}
/* RESET's values are the user's settings now, DRIVE included. */
static void settings_reset(void) { if(software_nd_control.selected)(void)request(0,0,0,0); }
FM_ON(FM_ShootingSettingsReset, settings_reset);
int software_nd_control_closing(void) { return closing!=0; }
int software_nd_control_idle(void) { return software_nd_control.phase == ND_CONTROL_IDLE; }
unsigned int software_nd_control_persistent_choice(void)
{ return closing ? saved_choice : software_nd_control_choice(); }
static int quiesce(void *unused)
{
    (void)unused;
    if(!closing) {
        saved_choice=software_nd_control_choice();
        closing=1;
        /* Keep an already pending stock-mode handoff. Otherwise use the same
         * owner drain and parameter restoration as selecting Off. */
        if(software_nd_control.selected ||
           (software_nd_control.phase==ND_CONTROL_IDLE &&
            (software_nd_user_selected || software_nd_capture_active() || FM_BurstSettings_lent())))
            (void)request(0,0,0,0);
    }
    if(menu_covers())poll();
    return posted || (FM_ShootingRequests_state() & FM_ShootingState_MENU) || software_nd_control.selected ||
        software_nd_control.phase!=ND_CONTROL_IDLE || software_nd_user_selected ||
        software_nd_capture_active() || software_nd_arming.phase!=ND_ARM_IDLE ||
        software_nd_abort_active() || software_nd_context.phase!=ND_CONTEXT_IDLE;
}
static int key(unsigned int code,unsigned int operation,unsigned int phase)
{
    (void)operation;
    return (code==7 || code==8) && phase!=FM_INPUT_KEY_RELEASE &&
        (closing || (software_nd_control.phase!=ND_CONTROL_IDLE && !(FM_ShootingRequests_state() & FM_ShootingState_MENU)));
}
static void initialize(void)
{
    if(!FM_BurstStack_supported()){binding_status=-95;return;}
    int hold=FM_ShootingRequests_hold(retain);
    binding_status=hold<0 ? hold : FM_Input_keyFilterRegister(key);
    drain.drain=quiesce;
    if(!binding_status)binding_status=x70_lifetime_drain_register(&drain);
}
FM_ON(FM_BootScreenOn, initialize);

#if !defined(FM_DRIVE_MODE_RECORDS)
unsigned int software_nd_choice(void) { return software_nd_control_choice(); }
int software_nd_choose(unsigned int choice) { return software_nd_control_choose(choice); }
unsigned int software_nd_saved_strength(void) { return software_nd_control.strength; }
int software_nd_touched(void) { return software_nd_control.generation!=0; }
int software_nd_load(unsigned int strength,int selected)
{
    software_nd_control.strength=strength;
    return selected || software_nd_control.generation ? software_nd_control_choose(selected ? strength+1 : 0) : 0;
}
#endif
