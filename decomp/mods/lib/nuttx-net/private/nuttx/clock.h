/* Clock constants used by the NTP client. */
#ifndef NUTTX_NET_NUTTX_CLOCK_H
#define NUTTX_NET_NUTTX_CLOCK_H

#include <nuttx/config.h>
#include <time.h>

#define SECSPERMIN 60
#define MINSPERHOUR 60
#define HOURSPERDAY 24
#define DAYSPERWEEK 7
#define DAYSPERNYEAR 365
#define DAYSPERLYEAR 366
#define MONSPERYEAR 12

#define TM_SUNDAY 0
#define TM_MONDAY 1
#define TM_TUESDAY 2
#define TM_WEDNESDAY 3
#define TM_THURSDAY 4
#define TM_FRIDAY 5
#define TM_SATURDAY 6

#define TM_JANUARY 0
#define TM_FEBRUARY 1
#define TM_MARCH 2
#define TM_APRIL 3
#define TM_MAY 4
#define TM_JUNE 5
#define TM_JULY 6
#define TM_AUGUST 7
#define TM_SEPTEMBER 8
#define TM_OCTOBER 9
#define TM_NOVEMBER 10
#define TM_DECEMBER 11

#define TM_YEAR_BASE 1900
#define TM_WDAY_BASE TM_MONDAY

#define EPOCH_YEAR 1970
#define EPOCH_WDAY TM_THURSDAY

#ifndef NSEC_PER_SEC
#  define NSEC_PER_SEC 1000000000L
#endif
#ifndef NSEC_PER_MSEC
#  define NSEC_PER_MSEC 1000000L
#endif

#endif /* NUTTX_NET_NUTTX_CLOCK_H */
