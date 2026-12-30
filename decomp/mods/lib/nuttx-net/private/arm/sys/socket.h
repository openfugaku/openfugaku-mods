#ifndef NUTTX_NET_ARM_SYS_SOCKET_H
#define NUTTX_NET_ARM_SYS_SOCKET_H

#include <sys/types.h>

#define AF_UNSPEC 0
#define AF_INET 2
#define AF_INET6 10

#define SOCK_STREAM 1
#define SOCK_DGRAM 2

#define SOL_SOCKET 1
#define SO_RCVTIMEO 20
#define SO_SNDTIMEO 21

#define IPPROTO_UDP 17

struct sockaddr
{
  sa_family_t sa_family;
  char sa_data[14];
};

struct sockaddr_storage
{
  sa_family_t ss_family;
  char __data[126];
};

int socket(int domain, int type, int protocol);
int bind(int fd, const struct sockaddr *address, socklen_t length);
int connect(int fd, const struct sockaddr *address, socklen_t length);
ssize_t send(int fd, const void *buffer, size_t count, int flags);
ssize_t recv(int fd, void *buffer, size_t count, int flags);
ssize_t sendto(int fd, const void *buffer, size_t count, int flags,
               const struct sockaddr *address, socklen_t length);
ssize_t recvfrom(int fd, void *buffer, size_t count, int flags,
                 struct sockaddr *address, socklen_t *length);
int getsockname(int fd, struct sockaddr *address, socklen_t *length);
int getpeername(int fd, struct sockaddr *address, socklen_t *length);
int setsockopt(int fd, int level, int option, const void *value,
               socklen_t length);
int getsockopt(int fd, int level, int option, void *value,
               socklen_t *length);

#endif /* NUTTX_NET_ARM_SYS_SOCKET_H */
