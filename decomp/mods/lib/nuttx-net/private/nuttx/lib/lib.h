/* Allocation entry points used by the pinned NuttX sources. */
#ifndef NUTTX_NET_NUTTX_LIB_LIB_H
#define NUTTX_NET_NUTTX_LIB_LIB_H

#include <nuttx/config.h>

#include <fm_nuttx_net_platform.h>

#define lib_malloc fm_nuttx_net_malloc
#define lib_free fm_nuttx_net_free

#endif /* NUTTX_NET_NUTTX_LIB_LIB_H */
