#ifndef X70_BSD_STOCK_H
#define X70_BSD_STOCK_H

#include <stdint.h>

/* The caller-side record. */
struct x70_bsd_stock_address {
    unsigned char length;
    unsigned char family;
    unsigned short port;
    unsigned int address;
    unsigned char zero[8];
};

/* struct NetworkSelectTimeout, the stock select deadline. */
struct x70_bsd_stock_timeval {
    int seconds;
    unsigned int microseconds;
};

/* struct NetworkTimeval, the stock network clock. */
struct x70_bsd_stock_clock {
    unsigned int seconds;
    unsigned int microseconds;
};

int x70_bsd_stock_create(int domain, int type, int protocol);
int x70_bsd_stock_bind(int socket, const struct x70_bsd_stock_address *address,
                       unsigned int length);
int x70_bsd_stock_connect(int socket, const struct x70_bsd_stock_address *address,
                          unsigned int length);
int x70_bsd_stock_listen(int socket, int backlog);
int x70_bsd_stock_accept(int socket, struct x70_bsd_stock_address *address,
                         unsigned int *length);
int x70_bsd_stock_send(int socket, const void *buffer, unsigned int length,
                       unsigned int flags);
int x70_bsd_stock_recv(int socket, void *buffer, unsigned int length,
                       unsigned int flags);
int x70_bsd_stock_sendto(int socket, const void *buffer, unsigned int length,
                         unsigned int flags,
                         const struct x70_bsd_stock_address *address,
                         unsigned int address_length);
int x70_bsd_stock_recvfrom(int socket, void *buffer, unsigned int length,
                           unsigned int flags,
                           struct x70_bsd_stock_address *address,
                           unsigned int *address_length);
int x70_bsd_stock_select(int limit, unsigned int *read_set,
                         unsigned int *write_set, unsigned int *error_set,
                         const struct x70_bsd_stock_timeval *timeout);
int x70_bsd_stock_close(int socket);
int x70_bsd_stock_set_option(int socket, int level, int option,
                             const void *value, unsigned int length);
int x70_bsd_stock_peer_address(int socket, struct x70_bsd_stock_address *address);
int x70_bsd_stock_local_address(int socket, struct x70_bsd_stock_address *address);
int x70_bsd_stock_error(int socket);
int x70_bsd_stock_wait_mode(int socket, int mode);
unsigned int x70_bsd_stock_milliseconds(void);

/* Exposed for the host mapping test; not part of the socket API. */
int x70_bsd_errno_from_stock(int stock_error);

#ifdef X70_BSD_TEST
void x70_bsd_sockets_reset(void);
#endif

#endif
