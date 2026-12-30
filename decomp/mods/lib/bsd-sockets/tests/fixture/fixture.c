#include "x70mod.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stddef.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

__attribute__((section(".text.x70mod_runtime")))
int bsd_sockets_fixture(int descriptor, void *buffer, unsigned int length,
                        struct sockaddr *address, socklen_t *address_length)
{
    struct timeval timeout;
    fd_set set;
    int result = 0;
    int type = 0;

    timeout.tv_sec = 0;
    timeout.tv_usec = 0;
    FD_ZERO(&set);
    FD_SET(descriptor, &set);
    if (socket(AF_INET, SOCK_STREAM, IPPROTO_TCP) < 0)
        result |= 1;
    if (bind(descriptor, address, *address_length) < 0)
        result |= 2;
    if (connect(descriptor, address, *address_length) < 0)
        result |= 4;
    if (listen(descriptor, 4) < 0)
        result |= 8;
    if (accept(descriptor, address, address_length) < 0)
        result |= 0x10;
    if (send(descriptor, buffer, length, 0) < 0)
        result |= 0x20;
    if (recv(descriptor, buffer, length, 0) < 0)
        result |= 0x40;
    if (sendto(descriptor, buffer, length, 0, address,
               *address_length) < 0)
        result |= 0x80;
    if (recvfrom(descriptor, buffer, length, 0, address,
                 address_length) < 0)
        result |= 0x100;
    if (select(descriptor + 1, &set, 0, 0, &timeout) < 0)
        result |= 0x200;
    if (setsockopt(descriptor, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                   sizeof(timeout)) < 0)
        result |= 0x400;
    if (getsockopt(descriptor, SOL_SOCKET, SO_TYPE, &type,
                   address_length) < 0)
        result |= 0x800;
    if (getsockname(descriptor, address, address_length) < 0)
        result |= 0x1000;
    if (getpeername(descriptor, address, address_length) < 0)
        result |= 0x2000;
    if (fcntl(descriptor, F_SETFL, O_NONBLOCK) < 0)
        result |= 0x4000;
    if (close(descriptor) < 0)
        result |= 0x8000;
    return result;
}
