#include "socket.h"
#include "speed.h"
#include <netinet/in.h>
#include <sys/socket.h>

/* Stock command/file listener, socket_state_callbacks.c, not the live
 * image listener (different linger). Apply to our outgoing socket before
 * connect. A failed option must end this attempt, never spin as stock does. */
int FM_RecSocket_configure(int fd)
{
    unsigned zero = 0, one = 1, minimum_rto = 1000;
    unsigned nodelay = FM_RecSpeed_config.nodelay;
    unsigned capacity = FM_RecSpeed_config.send_bytes;
    unsigned threshold = FM_RecSpeed_config.low_water;
    struct linger linger = {1, 3};
    int ptp = FM_RecSpeed_config.ptp_options;
    if (ptp && setsockopt(fd, IPPROTO_TCP, 0x100, &zero, sizeof zero)) return 0;
    if (setsockopt(fd, IPPROTO_TCP, 1, &nodelay, sizeof nodelay)) return 0;
    if (ptp && ((ptp == 1 && setsockopt(fd, IPPROTO_TCP, 0x200, &zero, sizeof zero)) ||
                setsockopt(fd, IPPROTO_TCP, 0x4009, &minimum_rto, sizeof minimum_rto) ||
                setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one) ||
                setsockopt(fd, IPPROTO_TCP, 0x80, &one, sizeof one))) return 0;
    /* SO_SNDBUF sets the threshold to one quarter of capacity. */
    if (setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &capacity, sizeof capacity)) return 0;
    if (threshold != capacity / 4 &&
        setsockopt(fd, SOL_SOCKET, SO_SNDLOWAT, &threshold, sizeof threshold)) return 0;
    return !ptp || !setsockopt(fd, SOL_SOCKET, SO_LINGER, &linger, sizeof linger);
}
