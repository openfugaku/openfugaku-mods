/* Small recursive-mutex shim for the pinned NuttX network sources. */
#ifndef NUTTX_NET_NUTTX_MUTEX_H
#define NUTTX_NET_NUTTX_MUTEX_H

#include <nuttx/config.h>

#include <stdint.h>

typedef struct
{
  volatile int locked;
  volatile uintptr_t owner;
  volatile unsigned int count;
} rmutex_t;

#define NXRMUTEX_INITIALIZER { 0, 0, 0 }

void nxrmutex_lock(rmutex_t *mutex);
void nxrmutex_unlock(rmutex_t *mutex);
void nxrmutex_breaklock(rmutex_t *mutex, FAR unsigned int *count);
void nxrmutex_restorelock(rmutex_t *mutex, unsigned int count);
int nxrmutex_is_hold(const rmutex_t *mutex);

#endif /* NUTTX_NET_NUTTX_MUTEX_H */
