#ifndef FM_FREESTANDING_ARPA_INET_H
#define FM_FREESTANDING_ARPA_INET_H

#include <sys/socket.h>

const char *inet_ntop(int family, const void *address, char *buffer,
                      socklen_t length);
int inet_pton(int family, const char *text, void *address);

#endif
