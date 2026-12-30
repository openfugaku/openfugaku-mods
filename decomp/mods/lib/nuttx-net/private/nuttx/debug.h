/* NuttX diagnostic shims: the library is built with debugging off. */
#ifndef NUTTX_NET_NUTTX_DEBUG_H
#define NUTTX_NET_NUTTX_DEBUG_H

#define DEBUGASSERT(expression) ((void)0)
#define nerr(...) ((void)0)
#define nwarn(...) ((void)0)
#define ninfo(...) ((void)0)
#define ndebug(...) ((void)0)

#endif /* NUTTX_NET_NUTTX_DEBUG_H */
