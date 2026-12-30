#ifndef X70_BSD_FCNTL_H
#define X70_BSD_FCNTL_H

#include <sys/types.h>

#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_NONBLOCK 0x0008
#define O_APPEND 0x0400
#define O_CREAT 0x0040
#define O_TRUNC 0x0200
#define O_CLOEXEC 0x80000

#define F_DUPFD 0
#define F_GETFD 1
#define F_SETFD 2
#define F_GETFL 3
#define F_SETFL 4

#define FD_CLOEXEC 1

int fcntl(int socket, int command, ...);

#endif
