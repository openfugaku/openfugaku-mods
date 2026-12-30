#ifndef X70_BSD_SYS_SELECT_H
#define X70_BSD_SYS_SELECT_H

#include <sys/types.h>
#include <sys/time.h>

#define FD_SETSIZE 64

/* Plain 32-bit words: the stock select sets are 32-bit bitsets, and the
 * camera and host test builds share this layout. */
typedef struct {
    unsigned int fds_bits[FD_SETSIZE / 32];
} fd_set;

#define FD_ZERO(set) \
    do { (set)->fds_bits[0] = 0; (set)->fds_bits[1] = 0; } while (0)
#define FD_SET(fd, set) \
    ((set)->fds_bits[(unsigned int)(fd) >> 5] |= 1u << ((unsigned int)(fd) & 31u))
#define FD_CLR(fd, set) \
    ((set)->fds_bits[(unsigned int)(fd) >> 5] &= ~(1u << ((unsigned int)(fd) & 31u)))
#define FD_ISSET(fd, set) \
    (((set)->fds_bits[(unsigned int)(fd) >> 5] & (1u << ((unsigned int)(fd) & 31u))) != 0)

int select(int nfds, fd_set *readfds, fd_set *writefds, fd_set *exceptfds,
           struct timeval *timeout);

#endif
