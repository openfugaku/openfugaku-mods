/* DNS nameserver binding. */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stddef.h>
#include <string.h>
#include <sys/socket.h>

#include "fm_net_platform.h"
#include "nuttx_net.h"

static void make_server(struct sockaddr_in *server, uint32_t address)
{
    memset(server, 0, sizeof(*server));
    server->sin_family = AF_INET;
    server->sin_port = htons(53);
    server->sin_addr.s_addr = address;
}

int fm_net_platform_dns_from_lease(const struct fm_net_lease_dns *lease)
{
    struct sockaddr_in storage[3];
    const struct sockaddr *servers[3];
    unsigned int count = 0;
    unsigned int index;

    if (lease == NULL) {
        return -EINVAL;
    }

    for (index = 0; index < 2; ++index) {
        uint32_t host_address = lease->dns[index];
        uint32_t address = htonl(host_address);
        unsigned int seen;

        if (host_address == 0) {
            continue;
        }
        for (seen = 0; seen < count; ++seen) {
            if (storage[seen].sin_addr.s_addr == address) {
                break;
            }
        }
        if (seen == count) {
            make_server(&storage[count], address);
            servers[count] = (const struct sockaddr *)&storage[count];
            count++;
        }
    }

    for (index = 0; index < count; ++index) {
        if (storage[index].sin_addr.s_addr == htonl(FM_NET_DNS_FALLBACK)) {
            break;
        }
    }
    if (index == count) {
        make_server(&storage[count], htonl(FM_NET_DNS_FALLBACK));
        servers[count] = (const struct sockaddr *)&storage[count];
        count++;
    }

    return nuttx_net_dns_set_servers(servers, count);
}
