/* File primitives used by the local-time zone loader.  The library does not
 * read zone files; the loader's open path is retained but always fails.
 */
#ifndef NUTTX_NET_NUTTX_FS_FS_H
#define NUTTX_NET_NUTTX_FS_FS_H

#include <nuttx/config.h>
#include <sys/types.h>

#ifndef R_OK
#  define R_OK 4
#endif

int access(FAR const char *path, int mode);

int _NX_OPEN(FAR const char *path, int flags, ...);
ssize_t _NX_READ(int fd, FAR void *buffer, size_t count);
int _NX_CLOSE(int fd);

#endif /* NUTTX_NET_NUTTX_FS_FS_H */
