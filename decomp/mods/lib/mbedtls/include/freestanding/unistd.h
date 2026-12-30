#ifndef FM_FREESTANDING_UNISTD_H
#define FM_FREESTANDING_UNISTD_H

#include <sys/types.h>

int close(int descriptor);
ssize_t read(int descriptor, void *buffer, size_t length);
ssize_t write(int descriptor, const void *buffer, size_t length);
int getpid(void);

#endif
