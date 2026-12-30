#ifndef FM_NET_PLATFORM_H
#define FM_NET_PLATFORM_H

#include <stdint.h>

/* The resolver keeps the DHCP lease's two servers, then this one. */
#define FM_NET_DNS_FALLBACK 0x01010101u

/* The DHCP lease fields this layer needs.  Both addresses are in host order;
 * zero means the lease did not carry that server.  The resolver receives
 * network-order addresses.
 */
struct fm_net_lease_dns {
    uint32_t dns[2];
};

/* Transient buffers from the stock netstack heap the Wi-Fi stack and Mbed TLS
 * also allocate from (netx_heap_memory).  The bytes are zero, at least
 * 4-byte aligned, and null when the heap has no room.  Release what is
 * borrowed as soon as the work that needed it ends; nothing else may free
 * it.
 */
void *fm_net_platform_allocate(unsigned int bytes);
void fm_net_platform_release(void *memory);

/* Replace the resolver's nameserver list with the lease's two servers, then
 * FM_NET_DNS_FALLBACK.  Missing or duplicate entries are skipped.  Returns
 * zero or a negative errno value from the resolver.
 */
int fm_net_platform_dns_from_lease(const struct fm_net_lease_dns *lease);

/* Delete the NuttX tasks (the NTP daemon's) parked between entries, so code
 * that runs them may unload: an extension's fini calls it until it returns 0.
 * Nonzero while a task still runs an entry or has not parked. A later
 * task_create starts a fresh stock task. */
int fm_nuttx_net_stop_tasks(void);

#endif /* FM_NET_PLATFORM_H */
