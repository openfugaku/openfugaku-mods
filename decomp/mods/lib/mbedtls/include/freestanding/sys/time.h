#ifndef FM_FREESTANDING_SYS_TIME_H
#define FM_FREESTANDING_SYS_TIME_H

#include <sys/types.h>

typedef long suseconds_t;

struct timeval {
    long tv_sec;
    suseconds_t tv_usec;
};

#define FD_SETSIZE 64

typedef struct {
    unsigned long bits[FD_SETSIZE / (8 * sizeof(unsigned long))];
} fd_set;

#define FD_WORD(fd) ((fd) / (8 * sizeof(unsigned long)))
#define FD_BIT(fd) ((fd) % (8 * sizeof(unsigned long)))
#define FD_ZERO(set) do { \
    unsigned int fd_i; \
    for (fd_i = 0; fd_i < FD_SETSIZE / (8 * sizeof(unsigned long)); fd_i++) { \
        (set)->bits[fd_i] = 0; \
    } \
} while (0)
#define FD_SET(fd, set) ((set)->bits[FD_WORD(fd)] |= 1UL << FD_BIT(fd))
#define FD_ISSET(fd, set) (((set)->bits[FD_WORD(fd)] >> FD_BIT(fd)) & 1UL)

int select(int count, fd_set *read_set, fd_set *write_set,
           fd_set *error_set, struct timeval *timeout);

#endif
