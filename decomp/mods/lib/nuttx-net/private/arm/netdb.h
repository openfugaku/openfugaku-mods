#ifndef NUTTX_NET_ARM_NETDB_H
#define NUTTX_NET_ARM_NETDB_H

#include <sys/socket.h>

#define AI_NUMERICSERV 0x0400

struct addrinfo
{
  int ai_flags;
  int ai_family;
  int ai_socktype;
  int ai_protocol;
  socklen_t ai_addrlen;
  struct sockaddr *ai_addr;
  char *ai_canonname;
  struct addrinfo *ai_next;
};

int getaddrinfo(const char *node, const char *service,
                const struct addrinfo *hints, struct addrinfo **result);
void freeaddrinfo(struct addrinfo *result);
const char *gai_strerror(int error);

#endif /* NUTTX_NET_ARM_NETDB_H */
