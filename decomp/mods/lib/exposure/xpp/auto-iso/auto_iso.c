/* Three stock functions give the auto ISO values to every reader: the exposure
 * inputs (ui_apply_available_iso_and_limits), the ISO displays and the AUTO ISO
 * SETTING rows. Each takes the record mode and a column, 0..2 for AUTO1..AUTO3,
 * and returns the native code (c2) of a row of the setting's conversion table.
 * While limits are supplied and AUTO3 is the selected ISO they answer for AUTO3
 * with the supplied values' codes; otherwise the stock function runs unchanged.
 * X100F 2.12, static: base 0xc190b4, maximum 0xc1916c, shutter 0xc19224. */
#include "x70mod.h"
#include "fm_hook.h"
#include "../../include/fm_exposure_auto_iso.h"
#include "gen/exposure_xpp_auto_iso_target.generated.h"

extern const unsigned int *const setp_conv_tables[];
extern const unsigned char input_settings[];
extern volatile unsigned char ui_mode;
unsigned int ui_read_available_iso_profile_code(unsigned int record_mode);
unsigned int uicom_iso_value_is_auto_variant(unsigned int key);
unsigned int uicom_iso_value_to_setting_value(unsigned int key);
void ui_apply_available_iso_and_limits(unsigned int record_mode);

enum { AUTO3 = 2, SHOOTING = 3, TERMINATOR = 0xffff, ROWS_MAX = 48, CODE_BITS = 10, NO_CODE = (1 << CODE_BITS) - 1 };
enum { BASE, MAXIMUM = CODE_BITS, SHUTTER = 2 * CODE_BITS, SUPPLIED = 1 << 30 };

/* Any task reads the limits while the UI task replaces them, so they are one
 * word: a code for each value, NO_CODE for the owner's, and SUPPLIED. */
X70_SHARED static volatile unsigned int supplied;

/* The code of the row whose value (c3) is `value`. */
static unsigned int row_code(unsigned int setting, unsigned int value)
{
    const unsigned int *row = setp_conv_tables[setting];
    for (int i = 0; row && i < ROWS_MAX; ++i, row += 4) {
        if (row[0] == TERMINATOR && row[1] == TERMINATOR && row[2] == TERMINATOR && row[3] == TERMINATOR) break;
        if (row[3] == value) return row[2] < NO_CODE ? row[2] : NO_CODE;
    }
    return NO_CODE;
}

/* The shutter rows' value is the time in 10 us. */
static unsigned int shutter_code(unsigned int denominator)
{
    return row_code(XPP_SETP_AUTO3_SHUTTER, (200000u / denominator + 1u) / 2u);
}

bool FM_Exposure_offersAutoIso(const struct FM_AutoIsoLimits *limits)
{
    return row_code(XPP_SETP_AUTO3_MAX, limits->maximum) != NO_CODE &&
           (!limits->slowest_shutter || shutter_code(limits->slowest_shutter) != NO_CODE);
}

bool FM_Exposure_supplyAutoIso(const struct FM_AutoIsoLimits *limits)
{
    if (!limits || !FM_Exposure_offersAutoIso(limits)) {
        supplied = 0;
        return !limits;
    }
    supplied = SUPPLIED | row_code(XPP_SETP_AUTO3_BASE, limits->base) << BASE |
               row_code(XPP_SETP_AUTO3_MAX, limits->maximum) << MAXIMUM |
               (limits->slowest_shutter ? shutter_code(limits->slowest_shutter) : NO_CODE) << SHUTTER;
    return true;
}

static bool in_effect(unsigned int record_mode, unsigned int column)
{
    if (!supplied || column != AUTO3) return false;
    if (EXPOSURE_XPP_AUTO_ISO_AUTO_ISO_SHOOTING_ONLY && ui_mode != SHOOTING) return false;
    const unsigned int key = ui_read_available_iso_profile_code(record_mode);
    return uicom_iso_value_is_auto_variant(key) && uicom_iso_value_to_setting_value(key) == AUTO3;
}

bool FM_Exposure_autoIsoSupplied(void) { return in_effect(input_settings[0], AUTO3); }

void FM_Exposure_refreshAutoIso(void) { ui_apply_available_iso_and_limits(input_settings[0]); }

static int answer(unsigned int *args, unsigned int shift)
{
    if (!in_effect(args[0], args[1])) return 0;
    const unsigned int now = supplied, code = now >> shift & NO_CODE;
    if (!now || code == NO_CODE) return 0;      /* withdrawn meanwhile, or the owner's */
    args[0] = code;
    return 1;
}

int FM_ExposureXpp_autoIsoBase(unsigned int *args) { return answer(args, BASE); }
int FM_ExposureXpp_autoIsoMaximum(unsigned int *args) { return answer(args, MAXIMUM); }
int FM_ExposureXpp_autoIsoShutter(unsigned int *args) { return answer(args, SHUTTER); }
/* Long forms: the mod region can lie beyond branch reach of these functions. */
FM_ARM32_LONG_ENTRY_ARGS(ui_get_record_mode_auto_iso_base, FM_ExposureXpp_autoIsoBase);
FM_ARM32_LONG_ENTRY_ARGS(ui_get_record_mode_auto_iso_max, FM_ExposureXpp_autoIsoMaximum);
FM_ARM32_LONG_ENTRY_ARGS(ui_get_record_mode_slow_shutter_limit, FM_ExposureXpp_autoIsoShutter);
