/* Silent mode on the X-H2S 7.30: hold LIGHT and stock's manner setting reads 1,
 * and the camera's engine gets the electronic shutter. Only a word in RAM says
 * so. No stock setting is written. */
#include "api.h"
#include "fm_hook.h"
#include "fm_silent_mode.h"
#include "../include/fm_quiet_shooting.h"
#include "fm_stock_screens.h"

enum { MOVIE = 0x2d, KEY_S1 = 7, KEY_S2 = 8, DRIVE = 0x873, DRIVE_SINGLE = 0 };

/* Requests to the recorder, as fuji_transaction_pending takes them. */
#define REQUEST_SET_PARAMETERS (0x20cu << 16)
#define REQUEST_EXPOSURE (0x20du << 16)
#define REQUEST_CONTINUOUS (0x203u << 16)

/* Only the place of its call to ui_event_gate, ui_main_task_after_gate in the
 * ledger. The build checks this function's bytes. */
extern void ui_main_task_entry(void);
enum { AFTER_GATE = 0x54 };

static uint32_t silentOn; /* stock's UI main task writes it, any task reads it */

int FM_QuietShooting_on(void)
{
    return (int)__atomic_load_n(&silentOn, __ATOMIC_RELAXED);
}

static __attribute__((noinline)) int readManner(int index)
{
    int value;
    if (FM_SilentMode_setting(FM_QuietShooting_on(), FM_SILENT_MODE_MANNER, &value))
        return value;
    return ui_setting_get_current_profile_value(FM_SILENT_MODE_MANNER, index);
}

/* Thousands of stock calls come through here, on several tasks. */
static int readSetting(int setting, int index)
{
    if (__builtin_expect(setting == FM_SILENT_MODE_MANNER, 0))
        return readManner(index);
    return ui_setting_get_current_profile_value(setting, index);
}
FM_HOOK_CALL(ui_setting_get_current_profile_value_forward, ui_setting_get_current_profile_value, 1, readSetting);

/* On the way to the engine only. Stock checks the type for the mode right after. */
static int readShutterType(int setting, int index)
{
    const int type = ui_setting_get_current_profile_value_forward(setting, index);
    if (setting != FM_SILENT_MODE_SHUTTER_TYPE || index != 0)
        return type;
    return FM_SilentMode_shutterType(ui_setting_get_current_profile_value_forward(FM_SILENT_MODE_MANNER, 0), type);
}
FM_HOOK_CALL(ui_input_apply_shutter_type, ui_setting_get_current_profile_value_forward, 1, readShutterType);

/* A request to the recorder is on its way: wait for it. */
static int busy(void)
{
    return fuji_transaction_pending(REQUEST_SET_PARAMETERS) != 0 || fuji_transaction_pending(REQUEST_EXPOSURE) != 0 ||
           fuji_transaction_pending(REQUEST_CONTINUOUS) != 0;
}

/* A still mode standing by for one picture, with the shutter button up. In a
 * burst drive stock derives the speed, the burst mode and the crop from the
 * shutter type, in the step this file leaves out: a switch there would send a type
 * and a speed that do not go together. */
static int mayToggle(void)
{
    return FM_StockScreens_stillStandby() && ui_record_mode != MOVIE && ui_input_continuous_mode == 0 &&
           ui_input_self_timer == 0 && ui_setting_get_current_profile_value(DRIVE, 0) == DRIVE_SINGLE &&
           ui_key_flag_is_set(KEY_S1) == 0 && ui_key_flag_is_set(KEY_S2) == 0;
}

/* Returns 0 with nothing changed when manner does not read as expected. */
static int setOn(int on)
{
    if (on) {
        const int saved = ui_setting_get_current_profile_value(FM_SILENT_MODE_MANNER, 0);
        if (saved != 0 && saved != 1)
            return 0;
    }
    __atomic_store_n(&silentOn, (uint32_t)on, __ATOMIC_RELAXED);
    if (on && ui_setting_get_current_profile_value_forward(FM_SILENT_MODE_MANNER, 0) != 1) {
        __atomic_store_n(&silentOn, 0u, __ATOMIC_RELAXED);
        return 0;
    }
    return 1;
}

/* What stock runs when manner changes, without its call that can save settings. */
static void applyInputs(int on)
{
    const uint32_t mode = ui_record_mode;
    ui_input_apply_manner_mode(mode);
    ui_input_apply_shutter_type(mode);
    ui_input_refresh_shutter_volume(mode);
    ui_input_apply_af_assist_led_mode(mode);
    if (!on)
        ui_input_refresh_flash_inputs(mode);
    ui_rec_setparam(); /* sends them all to the recorder */
}

/* One event on stock's UI main task, before stock handles it. The event stays as
 * it is: stock always sees the press and the release. */
static __attribute__((noinline)) void handleEvent(void)
{
    static struct FM_SilentModeHold hold;
    static uint32_t lightAtPress;
    const uint32_t code = ui_event_code;
    const unsigned phase = ui_event_phase;
    if (code == FM_SILENT_MODE_KEY && phase == FM_SILENT_MODE_PRESS)
        lightAtPress = ui_top_light_on;
    if (!FM_SilentMode_hold(&hold, code, phase, (uint32_t)tx_time_get()) || busy() || !mayToggle())
        return; /* asked again at the next event while the key is down */
    hold.armed = 0;
    const int on = !FM_QuietShooting_on();
    if (!setOn(on))
        return;
    /* The press has switched the top display's light: put it back. */
    if ((ui_top_light_on ^ lightAtPress) == 1u)
        ui_toggle_top_light();
    applyInputs(on);
    FM_StockScreens_redrawShooting();
}

/* Stock's function returns 0 and nothing else. It has many callers. */
int ui_event_gate(void)
{
    if ((uintptr_t)__builtin_return_address(0) == (uintptr_t)&ui_main_task_entry + AFTER_GATE)
        handleEvent();
    return 0;
}
FM_OVERRIDE(ui_event_gate);
