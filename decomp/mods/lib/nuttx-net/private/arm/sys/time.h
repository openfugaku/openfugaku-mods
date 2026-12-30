#ifndef NUTTX_NET_ARM_SYS_TIME_H
#define NUTTX_NET_ARM_SYS_TIME_H

#include <sys/types.h>

struct timeval
{
  time_t tv_sec;
  long tv_usec;
};

int gettimeofday(struct timeval *time, void *timezone);

#endif
