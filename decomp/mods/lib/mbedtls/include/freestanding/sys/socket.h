#ifndef FM_FREESTANDING_SYS_SOCKET_H
#define FM_FREESTANDING_SYS_SOCKET_H

#include <sys/types.h>

struct sockaddr {
    unsigned short sa_family;
    char sa_data[14];
};

struct sockaddr_storage {
    unsigned short ss_family;
    char data[126];
};

#define AF_UNSPEC 0
#define AF_INET 2
#define AF_INET6 10

#define SOCK_STREAM 1
#define SOCK_DGRAM 2

#define SOL_SOCKET 1
#define SO_REUSEADDR 2
#define SO_TYPE 3

#define SHUT_RD 0
#define SHUT_WR 1
#define SHUT_RDWR 2

#define MSG_PEEK 2

int socket(int domain, int type, int protocol);
int connect(int socket, const struct sockaddr *address, socklen_t length);
int bind(int socket, const struct sockaddr *address, socklen_t length);
int listen(int socket, int backlog);
int accept(int socket, struct sockaddr *address, socklen_t *length);
int getsockopt(int socket, int level, int option, void *value, socklen_t *length);
int setsockopt(int socket, int level, int option, const void *value, socklen_t length);
ssize_t send(int socket, const void *buffer, size_t length, int flags);
ssize_t recv(int socket, void *buffer, size_t length, int flags);
ssize_t recvfrom(int socket, void *buffer, size_t length, int flags,
                 struct sockaddr *address, socklen_t *address_length);
int getsockname(int socket, struct sockaddr *address, socklen_t *length);
int shutdown(int socket, int how);

#endif
