/* Stock's reader copies the six fields its calendar task keeps current, under a short interrupt lock, and applies the
 * selected area's offset. It asks neither the clock nor another task. */
#include "api.h"
#include "../include/fm_calendar.h"

enum { YEAR, MONTH, DAY, HOUR, MINUTE, SECOND, FIELDS };
enum { CENTURY = 2000 }; /* stock keeps the years since 2000 */

bool FM_Calendar_read(struct FM_CalendarTime *time)
{
    uint8_t fields[FIELDS];
    if (calendar_read_wrapper(fields))
        return false;
    *time = (struct FM_CalendarTime){(uint16_t)(CENTURY + fields[YEAR]), fields[MONTH], fields[DAY],
                                     fields[HOUR], fields[MINUTE], fields[SECOND]};
    return true;
}
