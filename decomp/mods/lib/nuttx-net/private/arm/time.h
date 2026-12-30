/* Minimal <time.h> for the freestanding ARM32 build. */
#ifndef NUTTX_NET_ARM_TIME_H
#define NUTTX_NET_ARM_TIME_H

#include <sys/types.h>

#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1

/* A shared image includes bsd-sockets' freestanding <sys/time.h> in the same
 * translation unit; that header already declares this type.  No caller
 * passes a record between the two header sets. */
#ifndef X70_BSD_SYS_TIME_H
struct timespec
{
  time_t tv_sec;
  long tv_nsec;
};
#endif

/* bsd-sockets' <sys/types.h> takes precedence over this tree's in that
 * translation unit and does not name this type. */
#ifdef X70_BSD_SYS_TYPES_H
typedef int clockid_t;
#endif

struct tm
{
  int tm_sec;
  int tm_min;
  int tm_hour;
  int tm_mday;
  int tm_mon;
  int tm_year;
  int tm_wday;
  int tm_yday;
  int tm_isdst;
  long tm_gmtoff;
  const char *tm_zone;
};

extern char *tzname[2];

time_t time(time_t *timep);
int clock_gettime(clockid_t clock_id, struct timespec *time);
int clock_settime(clockid_t clock_id, const struct timespec *time);
int nanosleep(const struct timespec *request, struct timespec *remaining);
time_t mktime(struct tm *tm);
time_t timegm(struct tm *tm);
struct tm *gmtime(const time_t *timep);
struct tm *gmtime_r(const time_t *timep, struct tm *result);
struct tm *localtime(const time_t *timep);
struct tm *localtime_r(const time_t *timep, struct tm *result);
void tzset(void);

#endif /* NUTTX_NET_ARM_TIME_H */
