/* Network utility hooks used by the one-shot NTP client. */
#ifndef NUTTX_NET_NETUTILS_NETLIB_H
#define NUTTX_NET_NETUTILS_NETLIB_H

#include <nuttx/config.h>

int netlib_check_ipconnectivity(FAR const char *ifname, int retries,
                                int delay_sec);

#endif /* NUTTX_NET_NETUTILS_NETLIB_H */
