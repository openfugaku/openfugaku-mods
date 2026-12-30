/* The frames' own exposure changes only the queued REC snapshot
 * (record_limit_settings_selection_range's argument). The lock borrows the
 * native UI lock values and restores them. Neither writes stored user
 * preferences. */
#include "x70mod.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "capture/reccont/reccont.h"
#include "capture/reccont/record_configuration_update.h"
#include "ui/record/ui_input_settings.h"
#include "../../include/fm_frame_exposure.h"

#define RECORD_MODE_PROGRAM_DIAL 0x1f
#define RECORD_MODE_S 0x22
#define RECORD_MODE_M 0x24

extern void record_limit_settings_selection_range(struct reccont_settings *);
extern void record_transition_prepare_mode(void), record_initialize_record_request(void);
extern void ui_input_set_ae_af_lock(int), ui_input_set_ae_af_lock_status(int);
extern int conversion_decode_numeric_value(int, int, unsigned int, int);
extern void record_update_configuration_parameters(const struct record_configuration_update *);
extern int mode_transition_apply_record_kind(void);
extern void ui_prepare_record_transition(void), ui_caller_010578e0_helper_6(void);

/* Read where REC prepares a frame. */
X70_SHARED struct { int step; unsigned int locked, effective, limit_calls; } FM_FrameExposure_state = {.step = -1};
static bool keep_selected;
static bool lock_borrowed;
static int previous_lock, previous_lock_status;

int FM_FrameExposure_selectedStep(void) { return (int)ui_input_settings.field_00b0; }
unsigned int FM_FrameExposure_selectedMs(void)
{
    unsigned int index = ui_input_settings.field_00b0;
    int value;
    if (index < 13 || index > 40) return 0;
    /* Native negative codes are hundredths of a second; positive codes
     * are hundredths of the reciprocal shutter duration. */
    value = conversion_decode_numeric_value(index, 0, 0, 0);
    if (value < 0) return (unsigned int)(-value) * 10;
    return value ? (100000u + (unsigned int)value / 2) / (unsigned int)value : 0;
}
bool FM_FrameExposure_shutterChosen(void)
{
    return !ui_input_settings.auto_lever &&
        (ui_input_settings.record_mode == RECORD_MODE_S || ui_input_settings.record_mode == RECORD_MODE_M ||
         (ui_input_settings.record_mode == RECORD_MODE_PROGRAM_DIAL &&
          (ui_input_settings.record_func_option == 2 || ui_input_settings.record_func_option == 3)));
}
bool FM_FrameExposure_manual(void)
{
    return ui_input_settings.record_mode == RECORD_MODE_M ||
        (ui_input_settings.record_mode == RECORD_MODE_PROGRAM_DIAL && ui_input_settings.record_func_option == 3);
}

void FM_FrameExposure_use(int step, bool locked)
{
    WRITE(FM_FrameExposure_state.locked, locked);
    WRITE(FM_FrameExposure_state.step, step);
}
static void limit(struct reccont_settings *settings)
{
    const int step = READ(FM_FrameExposure_state.step);
    if (step >= 0) {
        settings->value_b0 = step;
        settings->unknown_bc = 1;
        FM_FrameExposure_state.effective = settings->value_b0;
        FM_FrameExposure_state.limit_calls++;
    }
    if (READ(FM_FrameExposure_state.locked)) {
        settings->unknown_b8 = 2;
        settings->unknown_120 = 1;
    }
    record_limit_settings_selection_range(settings);
}
FM_HOOK_CALL(record_transition_prepare_mode, record_limit_settings_selection_range, 1, limit);
FM_HOOK_CALL(record_initialize_record_request, record_limit_settings_selection_range, 1, limit);

void FM_FrameExposure_keepSelected(bool keep) { keep_selected = keep; }
/* Stock clamps the UI shutter to the sensor's ES bounds during each record
 * transition. The feature validates the shorter frames separately; retain the
 * photographer's finite shutter in the UI. */
static void preserve_selected(void)
{
    if (keep_selected && FM_FrameExposure_shutterChosen() &&
        ui_input_settings.field_00b0 >= 13 && ui_input_settings.field_00b0 <= 74) return;
    ui_caller_010578e0_helper_6();
}
FM_HOOK_CALL(ui_prepare_record_transition, ui_caller_010578e0_helper_6, 1, preserve_selected);

void FM_FrameExposure_lock(void)
{
    if (!lock_borrowed) {
        previous_lock = ui_input_settings.ae_af_lock;
        previous_lock_status = ui_input_settings.ae_af_lock_status;
        lock_borrowed = true;
    }
    ui_input_set_ae_af_lock(2);
    ui_input_set_ae_af_lock_status(1);
}
void FM_FrameExposure_unlock(void)
{
    if (!lock_borrowed) return;
    ui_input_set_ae_af_lock(previous_lock);
    ui_input_set_ae_af_lock_status(previous_lock_status);
    lock_borrowed = false;
}

/* The meter reports on stock's metering task: one writer, a sequence count
 * that is odd while it writes. */
X70_SHARED static volatile unsigned int version;
X70_SHARED static int meter_tv, meter_status, meter_residual;
X70_SHARED static volatile unsigned int watching, posted;
X70_SHARED static void (*meter_arrived)(void);

void FM_FrameExposure_watchMeter(bool on, void (*arrived)(void))
{
    if (on) meter_arrived = arrived;
    __sync_synchronize();
    watching = on;
}
unsigned int FM_FrameExposure_meterReports(void)
{
    unsigned int value = version;
    __sync_synchronize();
    return (value + 1) & ~1u;
}
bool FM_FrameExposure_meter(struct FM_FrameMeter *out)
{
    const unsigned int before = version;
    __sync_synchronize();
    if (before & 1) return false;
    out->report = before;
    out->tv = READ(meter_tv);
    out->status = READ(meter_status);
    out->residual = READ(meter_residual);
    __sync_synchronize();
    return version == before;
}
static void deliver(void)
{
    posted = 0;
    if (watching) meter_arrived();
    x70_callback_returned();
}
static void metered(const struct record_configuration_update *input)
{
    const int status = input->selection, tv = input->modifier, residual = input->auxiliary;
    record_update_configuration_parameters(input);
    if (!watching) return;
    __sync_add_and_fetch(&version, 1);
    WRITE(meter_status, status);
    WRITE(meter_tv, tv);
    WRITE(meter_residual, residual);
    __sync_synchronize();
    __sync_add_and_fetch(&version, 1);
    if (!__sync_bool_compare_and_swap(&posted, 0, 1)) return;
    x70_callback_issued();
    if (x70_menu_post(deliver)) {
        posted = 0;
        x70_callback_returned();
    }
}
FM_HOOK_CALL(mode_transition_apply_record_kind, record_update_configuration_parameters, 1, metered);
