#include "xpp/xpp_focal_body.h"

extern void calendar_read(unsigned char dst[6]);
extern volatile unsigned char datetime_staging[];
extern int datetime_commit(void);

int FM_XppFocal_BodyCalendarRead(struct FM_XppCalendar *out)
{
    unsigned char clock[6];
    calendar_read(clock);
    *out = (struct FM_XppCalendar){
        .year = (unsigned short)(2000u + clock[0]),
        .month = clock[1],
        .day = clock[2],
        .hour = clock[3],
        .minute = clock[4],
        .second = clock[5],
    };
    return 1;
}

void FM_XppFocal_BodyCalendarWrite(const struct FM_XppCalendar *value)
{
    datetime_staging[0] = (unsigned char)value->year;
    datetime_staging[1] = (unsigned char)(value->year >> 8);
    datetime_staging[2] = value->month;
    datetime_staging[3] = value->day;
    datetime_staging[4] = value->hour;
    datetime_staging[5] = value->minute;
    (void)datetime_commit();
}
