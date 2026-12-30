/* Auto ISO's minimum shutter speed while MIN. SHUTTER SPEED is AUTO. Stock takes it
 * from the lens's focal length and a fastest limit in the configuration data. Its
 * three calls for these get other answers here; the configuration data itself is
 * never written. X-H2S 7.30.
 * af_drive_range_value_clamped is stock's minimum shutter function: its name in
 * the ledger is historical. */
#include "api.h"
#include "fm_auto_min_shutter.h"
#include "fm_hook.h"
#include "../include/fm_exposure_auto_min_shutter.h"

enum { MOVIE = 0x2d };

static uint32_t current; /* zero is STOCK */

int FM_Exposure_autoMinShutter(void)
{
    return (int)__atomic_load_n(&current, __ATOMIC_RELAXED);
}

bool FM_Exposure_setAutoMinShutter(int choice)
{
    if (choice < 0 || choice >= FM_AUTO_MIN_SHUTTER_CHOICES)
        return false;
    __atomic_store_n(&current, (uint32_t)choice, __ATOMIC_RELAXED);
    return true;
}

/* Movie stays stock. */
static int choiceInUse(void)
{
    return ui_record_mode == MOVIE ? FM_AUTO_MIN_SHUTTER_STOCK : FM_Exposure_autoMinShutter();
}

/* The 35 mm equivalent in 0.01 mm to a speed in 0.01 stop. Lenses with and
 * without contacts both come through here. */
static int focalLengthToSpeed(uint32_t focalLength)
{
    return af_scale_to_stops_x100(FM_AutoMinShutter_focalLength(choiceInUse(), focalLength));
}
FM_HOOK_CALL(af_drive_range_value_clamped, af_scale_to_stops_x100, 1, focalLengthToSpeed);

/* Stock reads the limit twice: to compare, then for the result. */
static int fastestLimit(uint32_t key)
{
    return FM_AutoMinShutter_fastest(choiceInUse(), read_config_signed_byte_alt(key));
}
FM_HOOK_CALL(af_drive_range_value_clamped, read_config_signed_byte_alt, 1, fastestLimit);
FM_HOOK_CALL(af_drive_range_value_clamped, read_config_signed_byte_alt, 2, fastestLimit);
