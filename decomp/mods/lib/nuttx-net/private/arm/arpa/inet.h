#ifndef NUTTX_NET_ARM_ARPA_INET_H
#define NUTTX_NET_ARM_ARPA_INET_H

#include <netinet/in.h>

#define INET_ADDRSTRLEN 16
#define INET6_ADDRSTRLEN 46

uint16_t htons(uint16_t value);
uint32_t htonl(uint32_t value);
uint16_t ntohs(uint16_t value);
uint32_t ntohl(uint32_t value);

int inet_pton(int family, const char *text, void *address);
const char *inet_ntop(int family, const void *address, char *text,
                      socklen_t size);
char *inet_ntoa(struct in_addr address);

#endif /* NUTTX_NET_ARM_ARPA_INET_H */
