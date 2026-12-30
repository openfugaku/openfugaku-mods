/* Small NuttX libc adapters used by the pinned network sources.  These have
 * no platform dependency beyond fm_nuttx_net_malloc and
 * fm_nuttx_net_free, which the camera supplies.
 */
#include <nuttx/config.h>

#include <errno.h>
#include <string.h>

#include <nuttx/fs/fs.h>
#include <nuttx/mutex.h>
#include <nuttx/sched.h>

#include <fm_nuttx_net_platform.h>
#include <nuttx_net.h>

static const char *g_timezone;

void nuttx_net_set_timezone(FAR const char *tz)
{
  g_timezone = tz;
}

char *fm_nuttx_net_getenv(FAR const char *name)
{
  if (name != NULL && strcmp(name, "TZ") == 0)
    {
      return (char *)g_timezone;
    }

  return NULL;
}

void *fm_nuttx_net_calloc(size_t count, size_t size)
{
  size_t total = count * size;
  void *memory;

  if (size != 0 && total / size != count)
    {
      return NULL;
    }

  memory = fm_nuttx_net_malloc(total);
  if (memory != NULL)
    {
      memset(memory, 0, total);
    }

  return memory;
}

char *fm_nuttx_net_strdup(FAR const char *string)
{
  size_t length;
  char *copy;

  if (string == NULL)
    {
      return NULL;
    }

  length = strlen(string) + 1;
  copy = fm_nuttx_net_malloc(length);
  if (copy != NULL)
    {
      memcpy(copy, string, length);
    }

  return copy;
}

size_t fm_nuttx_net_strlcpy(FAR char *destination, FAR const char *source,
                            size_t size)
{
  size_t length = strlen(source);

  if (size != 0)
    {
      size_t copied = length < size - 1 ? length : size - 1;
      memcpy(destination, source, copied);
      destination[copied] = '\0';
    }

  return length;
}

static void swap_bytes(FAR unsigned char *left, FAR unsigned char *right,
                       size_t size)
{
  while (size-- != 0)
    {
      unsigned char temporary = *left;
      *left++ = *right;
      *right++ = temporary;
    }
}

void fm_nuttx_net_qsort(FAR void *base, size_t count, size_t size,
                        int (*compare)(FAR const void *, FAR const void *))
{
  FAR unsigned char *bytes = base;
  size_t i;

  if (size == 0)
    {
      return;
    }

  /* The NTP client sorts at most five samples; insertion sort avoids a
   * scratch allocation and keeps the library free of a generic sorter.
   */
  for (i = 1; i < count; i++)
    {
      size_t j = i;
      while (j > 0 &&
             compare(bytes + (j - 1) * size, bytes + j * size) > 0)
        {
          swap_bytes(bytes + (j - 1) * size, bytes + j * size, size);
          j--;
        }
    }
}

int fm_nuttx_net_access(FAR const char *path, int mode)
{
  (void)path;
  (void)mode;
  errno = ENOENT;
  return -1;
}

int _NX_OPEN(FAR const char *path, int flags, ...)
{
  (void)path;
  (void)flags;
  errno = ENOENT;
  return -1;
}

ssize_t _NX_READ(int fd, FAR void *buffer, size_t count)
{
  (void)fd;
  (void)buffer;
  (void)count;
  errno = EBADF;
  return -1;
}

int _NX_CLOSE(int fd)
{
  (void)fd;
  errno = EBADF;
  return -1;
}

void nxrmutex_lock(FAR rmutex_t *mutex)
{
  uintptr_t self = fm_nuttx_net_current_task();

  if (mutex->locked && mutex->owner == self)
    {
      mutex->count++;
      return;
    }

  while (__sync_lock_test_and_set(&mutex->locked, 1))
    {
    }

  mutex->owner = self;
  mutex->count = 1;
}

void nxrmutex_unlock(FAR rmutex_t *mutex)
{
  uintptr_t self = fm_nuttx_net_current_task();

  if (!mutex->locked || mutex->owner != self)
    {
      return;
    }

  if (--mutex->count == 0)
    {
      mutex->owner = 0;
      __sync_lock_release(&mutex->locked);
    }
}

void nxrmutex_breaklock(FAR rmutex_t *mutex, FAR unsigned int *count)
{
  uintptr_t self = fm_nuttx_net_current_task();

  *count = mutex->count;
  if (!mutex->locked || mutex->owner != self)
    {
      return;
    }

  mutex->count = 0;
  mutex->owner = 0;
  __sync_lock_release(&mutex->locked);
}

void nxrmutex_restorelock(FAR rmutex_t *mutex, unsigned int count)
{
  if (count == 0)
    {
      return;
    }

  nxrmutex_lock(mutex);
  mutex->count = count;
}

int nxrmutex_is_hold(FAR const rmutex_t *mutex)
{
  /* The copied local-time code uses this to refuse recursive entry.  The
   * owner token identifies the current task, so a recursive localsub() call
   * returns NULL instead of spinning forever.
   */
  return mutex->locked &&
         mutex->owner == fm_nuttx_net_current_task();
}

