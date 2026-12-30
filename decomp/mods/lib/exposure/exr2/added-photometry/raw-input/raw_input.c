/* The effective input of RAW HIGHLIGHT (PHOTOMETRY value 4), without changing
 * the saved DYNAMIC RANGE and ISO. */
#include "api.h"
#include "x70mod.h"
#include "../../../include/fm_exposure_added_photometry.h"
#include "ui/record/ui_input_settings.h"
#include "raw_input_target.generated.h"
#if FM_RAW_PHOTOMETRY_PACKED_PREFERENCE
#include "fm_event.h"
#include "x70_mod_settings.h"
#endif

static int raw_added;

void raw_highlight_stock_drange(int value);
void raw_highlight_stock_iso(int value);
void raw_highlight_stock_photometry(int value);
void raw_highlight_stock_ccd_raw(int value);
int ui_read_available_iso_profile_code(int record_mode);

static int has_raw(int value) { return value == 1 || value == 2; }
static int active(void)
{
    return ui_input_settings.photometry == 4 && has_raw(ui_input_settings.ccd_raw);
}

void raw_highlight_set_drange(int value)
{
    raw_highlight_stock_drange(active() ? 1 : value);
}
void raw_highlight_set_iso(int value)
{
    /* Effective input codes0..5 are automatic; native profile indices28..30
     * use a separate domain. Preserve every other input code, including the
     * reserved6/9 gaps in the checked conversion tables. Use the saved Auto
     * profile's native base as the effective fixed input, without changing it. */
    if (active() && value >= 0 && value < 6) {
        int mode = ui_input_settings.record_mode;
        unsigned int column = uicom_iso_value_to_setting_value(ui_read_available_iso_profile_code(mode));
        /* The mod region can lie beyond branch reach of this stock function: call it
         * through a register so the linker needs no branch stub. */
        int (*volatile auto_iso_base)(int, unsigned int) = ui_get_record_mode_auto_iso_base;
        value = auto_iso_base(mode, column);
    }
    raw_highlight_stock_iso(value);
}
void raw_highlight_set_photometry(int value)
{
    int before = ui_input_settings.photometry;
    /* Adjust effective input only. A packed native photometry bank cannot
     * persist value4 without the named extra-choice owner below. This setter
     * changes effective input; the shared owner holds the logical preference. */
    if (value == 4 && !has_raw(ui_input_settings.ccd_raw)) value = 3;
    raw_highlight_stock_photometry(value);
    if ((before == 4) != (value == 4)) {
        /* Reapply saved DR/ISO through native availability. The surrounding
         * native setting action publishes one ordinary recording snapshot. */
        ui_apply_available_dynamic_range(ui_input_settings.record_mode);
        ui_apply_available_iso_and_limits(ui_input_settings.record_mode);
    }
}

void raw_highlight_set_ccd_raw(int value)
{
    int before = has_raw(ui_input_settings.ccd_raw);
    raw_highlight_stock_ccd_raw(value);
    if (before != has_raw(value) &&
        ui_setting_get_current_profile_value_forward(FM_RAW_PHOTOMETRY_SETTING, 0) == 4)
        ui_apply_available_photometry(ui_input_settings.record_mode);
}

#if FM_RAW_PHOTOMETRY_PACKED_PREFERENCE
/* Only RAW key 4 exceeds the native two-bit bank. HIGHLIGHT key 3 remains
 * stock-backed. The existing owner keeps the logical choice independently
 * of JPEG's effective HIGHLIGHT fallback; no native bank bits are borrowed. */
X70_SHARED unsigned int FM_RawPhotometry_selected;
X70_SHARED unsigned int FM_RawPhotometry_registration;
static X70_SHARED unsigned int FM_RawPhotometry_initialized;

static unsigned int FM_RawPhotometry_remembered(void *context)
{
    (void)context;
    return FM_RawPhotometry_selected ? 4 : X70_MOD_VALUE_NONE;
}
static unsigned int FM_RawPhotometry_current(void *context)
{
    return active() ? FM_RawPhotometry_remembered(context) : X70_MOD_VALUE_NONE;
}
static void FM_RawPhotometry_apply(void *context, unsigned int key)
{
    (void)context;
    if (key != 4) return;
    FM_RawPhotometry_selected = 1;
    /* The shared preference forwarder now supplies this genuine remembered
     * key to native availability. Its ordinary stock underlay stays intact. */
    ui_apply_available_photometry(ui_input_settings.record_mode);
}
static void FM_RawPhotometry_clear(void *context, unsigned int key)
{
    (void)context; (void)key;
    /* Ordinary Apply or native preview rollback owns the stock input copy. */
    FM_RawPhotometry_selected = 0;
}
extern int x70_settings_availability_stock(unsigned int, unsigned int);
static int FM_RawPhotometry_status(void *context, unsigned int key)
{
    (void)context;
    return x70_settings_availability_stock(FM_RAW_PHOTOMETRY_SETTING, key);
}
static const char *const FM_RawPhotometry_names[] = {"raw_highlight"};
X70_STOCK_CHOICE(FM_RawPhotometry, FM_RAW_PHOTOMETRY_SETTING, 4,
    "photometry", FM_RawPhotometry_names, .current=FM_RawPhotometry_current,
    .apply=FM_RawPhotometry_apply, .clear=FM_RawPhotometry_clear,
    .status=FM_RawPhotometry_status, .remembered=FM_RawPhotometry_remembered);

static void FM_RawPhotometry_initialize(void)
{
    if (!raw_added || FM_RawPhotometry_initialized) return;
    FM_RawPhotometry_registration = FM_RawPhotometry_register();
    if (!FM_RawPhotometry_registration) FM_RawPhotometry_initialized = 1;
}
FM_ON(FM_BootScreenOn, FM_RawPhotometry_initialize);

static void FM_RawPhotometry_fini(void)
{
    unsigned int reapply = FM_RawPhotometry_selected || ui_input_settings.photometry == 4;
    /* There is no per-owner unregister API. Whole-region TEARDOWN invokes
     * FINI while shared callbacks and native hooks still exist. Clear first
     * so any remaining saved getter delegates to the unchanged native bank,
     * then reapply before hooks are rolled back and the region is freed.
     * Do not request a save: unloading must not erase the remembered SD key. */
    FM_RawPhotometry_selected = 0;
    if (reapply) ui_apply_available_photometry(ui_input_settings.record_mode);
}
X70_FINI(FM_RawPhotometry_fini);
#endif

void FM_Exposure_offerRawPhotometry(bool offered)
{
    /* The generated PHOTOMETRY rows place RAW HIGHLIGHT after HIGHLIGHT, which
     * shows and hides both. A withdrawn choice keeps its saved value. */
    (void)offered;
    raw_added = 1;
}
