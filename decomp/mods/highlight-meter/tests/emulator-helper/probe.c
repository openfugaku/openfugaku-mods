/* Test-only executable observers/control. No evaluator, sensor, motor or
 * report replacement. Linked explicitly into the declared scenario build. */
#include "fm_event.h"
#include "api.h"
#include "x70mod.h"
#include "session_ui.h"
#include "settings/configuration_snapshot.h"
#include "ui/record/ui_input_settings.h"
extern struct shared_ui_input_settings ui_input_settings;
extern volatile unsigned int highlight_session_enabled;
void ui_apply_setting(unsigned int,unsigned int);
int ui_apply_record_params_after_avout(void);
unsigned int ui_setting_current_value(unsigned int);
void ui_setting_set_current_profile_value(int,int,int);
int ui_setting_get_current_profile_value(int,int);
void ui_apply_available_photometry(int);
int profile_prepare_storage(void);
int dispatch_current_task(void);
int dispatch_send_message(unsigned int,const struct configuration_message *);
/* requested, completed, status, task, input/code, saved, flash input/code,
 * entry roots. Only instrumentation data is initialized at boot. */
X70_SHARED volatile unsigned int meter_probe_state[10];
static int meter_probe_execute(unsigned int command)
{
    unsigned int op=(command>>8)&255,mode=command&255;
    int status=0;
    meter_probe_state[3]=dispatch_current_task();
    highlight_session_enabled=1;
    if(op==1) {
        ui_apply_setting(0x280,mode);
        if(command&0x10000) ui_apply_setting(0x2d0,uicom_map_setting_code(0x2d0,2,3,0));
        status=ui_apply_record_params_after_avout();
    } else if(op==2) {
        ui_setting_set_current_profile_value(0x280,mode,0);
        status=profile_prepare_storage();
    } else if(op==3) {
        ui_apply_available_photometry(ui_input_settings.record_mode);
        status=ui_apply_record_params_after_avout();
    } else if(op==4) {
        ui_apply_setting(0xe0,uicom_map_setting_code(0xe0,0,3,0));
        ui_apply_setting(0x20,0);
        ui_apply_setting(0x2d0,uicom_map_setting_code(0x2d0,6,3,0));
        ui_apply_setting(0x22,uicom_map_setting_code(0x22,1,3,0));
        status=ui_apply_record_params_after_avout();
    } else if(op==5) {
        ui_apply_setting(0x22,uicom_map_setting_code(0x22,1,3,0));
        status=ui_apply_record_params_after_avout();
    } else status=-30;
    meter_probe_state[4]=ui_setting_current_value(0x280);
    meter_probe_state[5]=op==4?ui_input_settings.ae_af_lock:ui_setting_get_current_profile_value(0x280,0);
    meter_probe_state[6]=ui_input_settings.camera_flash_mode;
    meter_probe_state[7]=ui_setting_current_value(op==4?0x20:0x2d0);
    meter_probe_state[2]=status;
    __asm__ volatile("dmb" ::: "memory");
    meter_probe_state[1]=meter_probe_state[0];
    return status;
}
unsigned int meter_probe_submit(unsigned int command)
{
    static const unsigned char noop[84]={0};
    struct configuration_message wake={0,0,1,84,noop};
    if(meter_probe_state[0]!=meter_probe_state[1]) return 1;
    ++meter_probe_state[0];
    meter_probe_state[2]=99;
    __asm__ volatile("dmb" ::: "memory");
    int status=dispatch_send_message(1,&wake);
    if(!status) status=task_exec_post(1,meter_probe_execute,command);
    if(status) { meter_probe_state[2]=status;meter_probe_state[1]=meter_probe_state[0]; }
    return status;
}
/* Image builds discard camera-only .text.x70mod_runtime entries. Keep these
 * test entry points through explicit initializer roots in both build modes. */
void meter_probe_initialize(void)
{
    meter_probe_state[8]=(unsigned int)meter_probe_submit;
    meter_probe_state[9]=(unsigned int)meter_probe_execute;
    /* Observe the first image-boot report without a post-boot UI command. */
    highlight_session_enabled=1;
}
FM_ON(FM_BootSettings, meter_probe_initialize);
