#ifndef NUTTX_NET_ARM_UNISTD_H
#define NUTTX_NET_ARM_UNISTD_H

#include <sys/types.h>

#define R_OK 4

int close(int fd);
ssize_t read(int fd, void *buffer, size_t count);
ssize_t write(int fd, const void *buffer, size_t count);
int access(const char *path, int mode);
unsigned int sleep(unsigned int seconds);
int usleep(unsigned int microseconds);

#endif /* NUTTX_NET_ARM_UNISTD_H */
