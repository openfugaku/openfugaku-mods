#ifndef X70_BSD_SYS_TIME_H
#define X70_BSD_SYS_TIME_H

#include <sys/types.h>

struct timeval {
    long tv_sec;
    long tv_usec;
};

struct timespec {
    long tv_sec;
    long tv_nsec;
};

#endif
