#ifndef FM_FREESTANDING_ERRNO_H
#define FM_FREESTANDING_ERRNO_H

extern int errno;

#define EINTR 4
#define EAGAIN 11
#define EWOULDBLOCK EAGAIN
#define ENOMEM 12
#define EINVAL 22
#define EPIPE 32
#define ECONNRESET 104
#define EINPROGRESS 115

#endif
