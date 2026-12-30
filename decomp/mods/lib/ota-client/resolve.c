/* coreHTTP's resolver hook: an IPv4 literal as is, any other name through
 * the NuttX DNS client. */
#include <stddef.h>

#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>

#include "fm_corehttp_platform.h"
#include "nuttx_net.h"

int fm_corehttp_resolve_ipv4(const char *hostname, struct in_addr *addresses,
                             size_t capacity, size_t *count)
{
    unsigned int written = 0;
    int result;
    if (!hostname || !addresses || !count || !capacity) return -1;
    if (inet_pton(AF_INET, hostname, &addresses[0]) == 1) {
        *count = 1;
        return 0;
    }
    if (capacity > 65535U) capacity = 65535U;
    result = nuttx_net_dns_lookup(hostname, addresses, (unsigned int)capacity,
                                  &written);
    *count = written;
    return result < 0 || written == 0 ? -1 : 0;
}
