/* Platform hooks for the pinned NuttX DNS, NTP and local-time sources.
 * The camera binds allocator and clock writes; host tests provide the same
 * symbols in tests/host_platform.c.
 */
#ifndef FM_NUTTX_NET_PLATFORM_H
#define FM_NUTTX_NET_PLATFORM_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>

void *fm_nuttx_net_malloc(size_t size);
void *fm_nuttx_net_calloc(size_t count, size_t size);
void fm_nuttx_net_free(void *memory);
char *fm_nuttx_net_strdup(const char *string);

/* Set the camera's real-time clock.  The NTP client calls this instead of
 * the C library's clock_settime.
 */
int fm_nuttx_net_clock_settime(clockid_t clock_id,
                               const struct timespec *time);

/* The real-time clock as last read or set, carried forward by stock ticks,
 * without reading the camera calendar: for tasks that must not wait on it.
 * -1 with errno EAGAIN before the first read or NTP write.
 */
int fm_nuttx_net_clock_cached(struct timespec *time);

/* An opaque token that is equal for nested calls in one task and different
 * between tasks.  The recursive DNS and time-zone locks use it.
 */
uintptr_t fm_nuttx_net_current_task(void);

/* Adapters supplied by platform/nuttx_compat.c. */
size_t fm_nuttx_net_strlcpy(char *destination, const char *source,
                            size_t size);
void fm_nuttx_net_qsort(void *base, size_t count, size_t size,
                        int (*compare)(const void *, const void *));
char *fm_nuttx_net_getenv(const char *name);
int fm_nuttx_net_access(const char *path, int mode);

#endif /* FM_NUTTX_NET_PLATFORM_H */
