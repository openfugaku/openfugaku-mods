/* Minimal POSIX types for the freestanding ARM32 build. */
#ifndef NUTTX_NET_ARM_SYS_TYPES_H
#define NUTTX_NET_ARM_SYS_TYPES_H

#include <stddef.h>
#include <stdint.h>

typedef long ssize_t;
typedef long off_t;
typedef int pid_t;
typedef int clockid_t;
typedef unsigned int socklen_t;
typedef uint16_t sa_family_t;
/* NuttX's network sources use 64-bit seconds.  The camera's clock hook
 * converts to the stock 32-bit date/time ABI. */
typedef int64_t time_t;

#endif /* NUTTX_NET_ARM_SYS_TYPES_H */
