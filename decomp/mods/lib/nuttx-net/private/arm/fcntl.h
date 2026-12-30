#ifndef NUTTX_NET_ARM_FCNTL_H
#define NUTTX_NET_ARM_FCNTL_H
#define O_RDONLY 0
#define O_CLOEXEC 0
int open(const char *path, int flags, ...);
#endif
