#ifndef X70_BSD_ARPA_INET_H
#define X70_BSD_ARPA_INET_H

#include <netinet/in.h>

static inline uint16_t x70_bsd_swap16(uint16_t value)
{
    return (uint16_t)((uint16_t)(value << 8) | (uint16_t)(value >> 8));
}

static inline uint32_t x70_bsd_swap32(uint32_t value)
{
    return ((value & 0x000000ffu) << 24) |
           ((value & 0x0000ff00u) << 8) |
           ((value & 0x00ff0000u) >> 8) |
           ((value & 0xff000000u) >> 24);
}

#if defined(__ARMEB__) || defined(__BIG_ENDIAN__) || \
    (defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && \
     __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#define X70_BSD_NETWORK_ORDER 1
#else
#define X70_BSD_NETWORK_ORDER 0
#endif

static inline uint16_t htons(uint16_t value)
{
    return X70_BSD_NETWORK_ORDER ? value : x70_bsd_swap16(value);
}

static inline uint16_t ntohs(uint16_t value)
{
    return htons(value);
}

static inline uint32_t htonl(uint32_t value)
{
    return X70_BSD_NETWORK_ORDER ? value : x70_bsd_swap32(value);
}

static inline uint32_t ntohl(uint32_t value)
{
    return htonl(value);
}

#endif
