/* Address helpers; the pinned sources only need these when resolv.conf is
 * enabled, which this build does not use.
 */
#ifndef NUTTX_NET_NUTTX_NET_IP_H
#define NUTTX_NET_NUTTX_NET_IP_H

#include <nuttx/config.h>
#include <netinet/in.h>
#include <string.h>

typedef uint8_t net_ipv6addr_t[16];

#define net_ipv4addr_cmp(addr1, addr2) ((addr1) == (addr2))
#define net_ipv6addr_cmp(addr1, addr2) \
  (memcmp((addr1), (addr2), sizeof(net_ipv6addr_t)) == 0)

#endif /* NUTTX_NET_NUTTX_NET_IP_H */
