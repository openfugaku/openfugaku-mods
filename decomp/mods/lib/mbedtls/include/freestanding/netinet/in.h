#ifndef FM_FREESTANDING_NETINET_IN_H
#define FM_FREESTANDING_NETINET_IN_H

#include <stdint.h>
#include <sys/socket.h>

/* An IPv4 address is 32 bits on every target, unlike a pointer. */
typedef uint32_t fm_ipv4_word;

struct in_addr {
    fm_ipv4_word s_addr;
};

struct in6_addr {
    unsigned char s6_addr[16];
};

struct sockaddr_in {
    unsigned short sin_family;
    unsigned short sin_port;
    struct in_addr sin_addr;
    char sin_zero[8];
};

struct sockaddr_in6 {
    unsigned short sin6_family;
    unsigned short sin6_port;
    unsigned int sin6_flowinfo;
    struct in6_addr sin6_addr;
    unsigned int sin6_scope_id;
};

#define IPPROTO_TCP 6
#define IPPROTO_UDP 17

#endif
