/* Stock's setting UI_SETP_DATETIME_SET: 0 until the date and time are set, then 1. While it is 0 stock opens DATE/TIME
 * at a start. Read from memory; any task may ask. */
#include "api.h"
#include "calendar_xp5_clock_set_target.generated.h"
#include "../../include/fm_calendar.h"

bool FM_Calendar_isSet(void)
{
    return menu_setting_get_raw(CALENDAR_XP5_CLOCK_SET_SETTING_CLOCK_SET, 0) == 1;
}
