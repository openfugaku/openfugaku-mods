/* Stock adapter: the names below resolve through the mod builder's symbol
 * table. No numeric guest addresses appear here. */

#include "private/x70_bsd_stock.h"

/* XP4's network overlay is outside the ARM branch range of the SD image. */
#if defined(XP4_TARGET) && defined(__arm__)
#define FAR __attribute__((long_call))
#else
#define FAR
#endif

extern FAR int netx_create_socket(int family, int type, unsigned int protocol);
extern FAR int x70_socket_bind_address(int socket,
                                   const struct x70_bsd_stock_address *address,
                                   unsigned int length);
extern FAR int netx_connect_socket(int socket,
                               const struct x70_bsd_stock_address *address,
                               unsigned int length);
extern FAR int netx_listen_socket(int socket, int backlog);
extern FAR int netx_accept_socket(int socket, struct x70_bsd_stock_address *address,
                              unsigned int *length);
extern FAR int send_network_socket_data(int socket, const void *buffer,
                                    unsigned int length, int flags);
extern FAR int receive_network_connection_bytes(int socket, void *buffer, int length,
                                            unsigned int flags);
extern FAR int netx_send_datagram_bytes(int socket, const void *buffer,
                                    unsigned int length, unsigned int flags,
                                    const struct x70_bsd_stock_address *address,
                                    unsigned int address_length);
extern FAR int netx_receive_datagram_bytes(int socket, void *buffer,
                                       unsigned int length, unsigned int flags,
                                       struct x70_bsd_stock_address *address,
                                       unsigned int *address_length);
extern FAR int select_network_socket_sets(int limit, unsigned int *read_set,
                                      unsigned int *write_set,
                                      unsigned int *error_set,
                                      const struct x70_bsd_stock_timeval *timeout);
extern FAR int netx_close_socket(int socket);
extern FAR int set_network_socket_option(int socket, int level, int option,
                                     const void *value, unsigned int length);
extern FAR int get_network_socket_peer_address(
    unsigned int socket, struct x70_bsd_stock_address *address,
    const int *length);
extern FAR int get_network_socket_local_address(
    unsigned int socket, struct x70_bsd_stock_address *address,
    const int *length);
extern FAR int get_network_socket_error(int socket);
extern FAR int set_network_socket_wait_mode(int socket, int mode);
#ifdef XP4_TARGET
extern FAR int dispatch_get_milliseconds(int *milliseconds);
#else
extern FAR int read_network_connection_clock(struct x70_bsd_stock_clock *time);
#endif

int x70_bsd_stock_create(int domain, int type, int protocol)
{
    return netx_create_socket(domain, type, (unsigned int)protocol);
}

int x70_bsd_stock_bind(int socket, const struct x70_bsd_stock_address *address,
                       unsigned int length)
{
    return x70_socket_bind_address(socket, address, length);
}

int x70_bsd_stock_connect(int socket,
                          const struct x70_bsd_stock_address *address,
                          unsigned int length)
{
    return netx_connect_socket(socket, address, length);
}

int x70_bsd_stock_listen(int socket, int backlog)
{
    return netx_listen_socket(socket, backlog);
}

int x70_bsd_stock_accept(int socket, struct x70_bsd_stock_address *address,
                         unsigned int *length)
{
    return netx_accept_socket(socket, address, length);
}

int x70_bsd_stock_send(int socket, const void *buffer, unsigned int length,
                       unsigned int flags)
{
    return send_network_socket_data(socket, buffer, length, (int)flags);
}

int x70_bsd_stock_recv(int socket, void *buffer, unsigned int length,
                       unsigned int flags)
{
    if (length > 2147483647u)
        return -1;
    return receive_network_connection_bytes(socket, buffer, (int)length, flags);
}

int x70_bsd_stock_sendto(int socket, const void *buffer, unsigned int length,
                         unsigned int flags,
                         const struct x70_bsd_stock_address *address,
                         unsigned int address_length)
{
    return netx_send_datagram_bytes(socket, buffer, length, flags, address,
                                    address_length);
}

int x70_bsd_stock_recvfrom(int socket, void *buffer, unsigned int length,
                           unsigned int flags,
                           struct x70_bsd_stock_address *address,
                           unsigned int *address_length)
{
    return netx_receive_datagram_bytes(socket, buffer, length, flags, address,
                                       address_length);
}

int x70_bsd_stock_select(int limit, unsigned int *read_set,
                         unsigned int *write_set, unsigned int *error_set,
                         const struct x70_bsd_stock_timeval *timeout)
{
    return select_network_socket_sets(limit, read_set, write_set, error_set,
                                      timeout);
}

int x70_bsd_stock_close(int socket)
{
    return netx_close_socket(socket);
}

int x70_bsd_stock_set_option(int socket, int level, int option,
                             const void *value, unsigned int length)
{
    return set_network_socket_option(socket, level, option, value, length);
}

int x70_bsd_stock_peer_address(int socket,
                               struct x70_bsd_stock_address *address)
{
    int length = 16;
    return get_network_socket_peer_address((unsigned int)socket, address,
                                           &length);
}

int x70_bsd_stock_local_address(int socket,
                                struct x70_bsd_stock_address *address)
{
    int length = 16;
    return get_network_socket_local_address((unsigned int)socket, address,
                                            &length);
}

int x70_bsd_stock_error(int socket)
{
    return get_network_socket_error(socket);
}

int x70_bsd_stock_wait_mode(int socket, int mode)
{
    return set_network_socket_wait_mode(socket, mode);
}

unsigned int x70_bsd_stock_milliseconds(void)
{
#ifdef XP4_TARGET
    int milliseconds = 0;
    (void)dispatch_get_milliseconds(&milliseconds);
    return (unsigned int)milliseconds;
#else
    struct x70_bsd_stock_clock clock;
    clock.seconds = 0;
    clock.microseconds = 0;
    if (!read_network_connection_clock(&clock))
        return 0;
    return clock.seconds * 1000u + clock.microseconds / 1000u;
#endif
}
