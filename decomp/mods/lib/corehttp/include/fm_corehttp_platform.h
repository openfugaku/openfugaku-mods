#ifndef FM_COREHTTP_PLATFORM_H
#define FM_COREHTTP_PLATFORM_H

#include <netinet/in.h>
#include <stddef.h>

/* Resolve hostname to IPv4 addresses in network byte order. Return zero and
 * the number written to count, or a negative errno value. The camera binds
 * this to the NuttX resolver; the host test uses getaddrinfo().
 */
int fm_corehttp_resolve_ipv4(const char *hostname, struct in_addr *addresses,
                             size_t capacity, size_t *count);

#endif /* FM_COREHTTP_PLATFORM_H */
