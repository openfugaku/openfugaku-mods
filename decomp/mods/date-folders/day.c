#include "day.h"

enum { FIRST_YEAR = 2000, LAST_YEAR = 2099 };

bool FM_DateFolders_characters(const struct FM_CalendarTime *time, char characters[FM_PICTURE_FOLDER_CHARACTERS])
{
    static const uint8_t month_days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    /* Every fourth year from 2000 to 2099 is a leap year. */
    const bool leap_day = time->year % 4 == 0 && time->month == 2;
    if (time->year < FIRST_YEAR || time->year > LAST_YEAR || time->month < 1 || time->month > 12 ||
        time->day < 1 || time->day > month_days[time->month - 1] + leap_day)
        return false;
    characters[0] = '_';
    characters[1] = (char)('0' + time->month / 10);
    characters[2] = (char)('0' + time->month % 10);
    characters[3] = (char)('0' + time->day / 10);
    characters[4] = (char)('0' + time->day % 10);
    return true;
}
