#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include "private/x70_bsd_stock.h"

int x70_bsd_errno;

#define X70_BSD_SOCKET_LIMIT 64
#define X70_BSD_MAX_IO ((size_t)2147483647u)
#define X70_BSD_STOCK_EWOULDBLOCK 0xeb
#define X70_BSD_STOCK_EMSGSIZE 0xf0
#define X70_BSD_STOCK_EINPROGRESS 0xec
#define X70_BSD_STOCK_EALREADY 0xed
#define X70_BSD_STOCK_NONBLOCK 0x80u

/* The pinned NuttX sources compile against the library's freestanding
 * headers: SOL_SOCKET is 1 there, SO_RCVTIMEO and SO_SNDTIMEO are 20 and 21,
 * and their struct timeval holds a 64-bit tv_sec before a long tv_usec. */
#define X70_BSD_NUTTX_SOL_SOCKET 1
#define X70_BSD_NUTTX_SO_RCVTIMEO 20
#define X70_BSD_NUTTX_SO_SNDTIMEO 21
#define X70_BSD_NUTTX_TIMEVAL_SIZE 16

struct x70_bsd_socket_state {
    unsigned char used;
    unsigned char type;
    unsigned char receive_timeout_set;
    unsigned char send_timeout_set;
    unsigned int open_flags;
    unsigned int receive_timeout_ms;
    unsigned int send_timeout_ms;
    unsigned int reported_stock_error;
};

static struct x70_bsd_socket_state x70_bsd_sockets[X70_BSD_SOCKET_LIMIT];

static int x70_bsd_fail(int error)
{
    errno = error;
    return -1;
}

static void x70_bsd_copy_bytes(void *destination, const void *source,
                               unsigned int length)
{
    unsigned char *to = destination;
    const unsigned char *from = source;
    while (length != 0) {
        *to++ = *from++;
        --length;
    }
}

static void x70_bsd_zero_bytes(void *destination, unsigned int length)
{
    unsigned char *to = destination;
    while (length != 0) {
        *to++ = 0;
        --length;
    }
}

#ifdef X70_BSD_TEST
void x70_bsd_sockets_reset(void)
{
    unsigned int index;
    for (index = 0; index < X70_BSD_SOCKET_LIMIT; ++index)
        x70_bsd_zero_bytes(&x70_bsd_sockets[index],
                           sizeof(x70_bsd_sockets[index]));
    x70_bsd_errno = 0;
}
#endif

static struct x70_bsd_socket_state *x70_bsd_state(int socket)
{
    if (socket < 0 || socket >= X70_BSD_SOCKET_LIMIT ||
        !x70_bsd_sockets[socket].used) {
        errno = EBADF;
        return 0;
    }
    return &x70_bsd_sockets[socket];
}

static int x70_bsd_stock_failure(int socket)
{
    int error = x70_bsd_errno_from_stock(x70_bsd_stock_error(socket));
    return error != 0 ? error : EIO;
}

int x70_bsd_errno_from_stock(int stock_error)
{
    switch (stock_error) {
    case 0x000: return 0;
    case 0x0c9: return EPERM;
    case 0x0ca: return ENOENT;
    case 0x0cb: return ESRCH;
    case 0x0cc: return EINTR;
    case 0x0cd: return EIO;
    case 0x0ce: return ENXIO;
    case 0x0d1: return EBADF;
    case 0x0d2: return ECHILD;
    case 0x0d4: return ENOMEM;
    case 0x0d5: return EACCES;
    case 0x0d6: return EFAULT;
    case 0x0d9: return EEXIST;
    case 0x0db: return ENODEV;
    case 0x0dc: return ENOTDIR;
    case 0x0dd: return EISDIR;
    case 0x0de: return EINVAL;
    case 0x0e0: return EMFILE;
    case 0x0e4: return ENOSPC;
    case 0x0ea: return ERANGE;
    case 0x0eb: return EWOULDBLOCK;
    case 0x0ec: return EINPROGRESS;
    case 0x0ed: return EALREADY;
    case 0x0ee: return ENOTSOCK;
    case 0x0ef: return EDESTADDRREQ;
    case 0x0f0: return EMSGSIZE;
    case 0x0f1: return EPROTOTYPE;
    case 0x0f2: return ENOPROTOOPT;
    case 0x0f3: return EPROTONOSUPPORT;
    case 0x0f4: return ESOCKTNOSUPPORT;
    case 0x0f5: return EOPNOTSUPP;
    case 0x0f6: return EPFNOSUPPORT;
    case 0x0f7: return EAFNOSUPPORT;
    case 0x0f8: return EADDRINUSE;
    case 0x0f9: return EADDRNOTAVAIL;
    case 0x0fa: return ENETDOWN;
    case 0x0fb: return ENETUNREACH;
    case 0x0fc: return ENETRESET;
    case 0x0fd: return ECONNABORTED;
    case 0x0fe: return ECONNRESET;
    case 0x0ff: return ENOBUFS;
    case 0x100: return EISCONN;
    case 0x101: return ENOTCONN;
    case 0x102: return ESHUTDOWN;
    case 0x103: return ETOOMANYREFS;
    case 0x104: return ETIMEDOUT;
    case 0x105: return ECONNREFUSED;
    case 0x108: return EHOSTDOWN;
    case 0x109: return EHOSTUNREACH;
    default: return EIO;
    }
}

static int x70_bsd_to_stock(const struct sockaddr *address,
                            socklen_t address_length,
                            struct x70_bsd_stock_address *record)
{
    const struct sockaddr_in *ipv4;
    unsigned int index;

    if (address == 0)
        return x70_bsd_fail(EFAULT);
    if (address_length < sizeof(struct sockaddr_in))
        return x70_bsd_fail(EINVAL);
    ipv4 = (const struct sockaddr_in *)address;
    if (ipv4->sin_family != AF_INET)
        return x70_bsd_fail(EAFNOSUPPORT);
    record->length = 16;
    record->family = AF_INET;
    record->port = ipv4->sin_port;
    record->address = ipv4->sin_addr.s_addr;
    for (index = 0; index < sizeof(record->zero); ++index)
        record->zero[index] = 0;
    return 0;
}

static void x70_bsd_from_stock(const struct x70_bsd_stock_address *record,
                               struct sockaddr *address,
                               socklen_t *address_length)
{
    struct sockaddr_in ipv4;
    unsigned int copy = *address_length < sizeof(ipv4)
                        ? *address_length : (unsigned int)sizeof(ipv4);

    x70_bsd_zero_bytes(&ipv4, sizeof(ipv4));
    ipv4.sin_family = AF_INET;
    ipv4.sin_port = record->port;
    ipv4.sin_addr.s_addr = record->address;
    x70_bsd_copy_bytes(address, &ipv4, copy);
    *address_length = sizeof(ipv4);
}

static void x70_bsd_zero_sockaddr(struct sockaddr *address,
                                  socklen_t *address_length)
{
    unsigned int copy = *address_length < sizeof(struct sockaddr_in)
                        ? *address_length : (unsigned int)sizeof(struct sockaddr_in);
    x70_bsd_zero_bytes(address, copy);
    *address_length = sizeof(struct sockaddr_in);
}

static int x70_bsd_timeout_to_milliseconds(const struct timeval *timeout,
                                           unsigned int *milliseconds)
{
    unsigned int value;

    if (timeout->tv_sec < 0 || timeout->tv_usec < 0 ||
        timeout->tv_usec >= 1000000L || timeout->tv_sec > 2147483L)
        return x70_bsd_fail(EINVAL);
    value = (unsigned int)timeout->tv_sec * 1000u +
            (unsigned int)timeout->tv_usec / 1000u;
    if (value == 0 && (timeout->tv_sec != 0 || timeout->tv_usec != 0))
        value = 1;
    if (value > 2147483647u)
        value = 2147483647u;
    *milliseconds = value;
    return 0;
}

static int x70_bsd_nuttx_timeout_to_milliseconds(const void *value,
                                                 unsigned int length,
                                                 unsigned int *milliseconds)
{
    const unsigned char *bytes = value;
    long long seconds;
    long microseconds;
    unsigned int result;

    if (length < X70_BSD_NUTTX_TIMEVAL_SIZE)
        return x70_bsd_fail(EINVAL);
    x70_bsd_copy_bytes(&seconds, bytes, sizeof(seconds));
    x70_bsd_copy_bytes(&microseconds, bytes + 8, sizeof(microseconds));
    if (seconds < 0 || microseconds < 0 || microseconds >= 1000000L ||
        seconds > 2147483LL)
        return x70_bsd_fail(EINVAL);
    result = (unsigned int)seconds * 1000u +
             (unsigned int)microseconds / 1000u;
    if (result == 0 && (seconds != 0 || microseconds != 0))
        result = 1;
    if (result > 2147483647u)
        result = 2147483647u;
    *milliseconds = result;
    return 0;
}

static void x70_bsd_milliseconds_to_timeval(unsigned int milliseconds,
                                            struct timeval *timeout)
{
    timeout->tv_sec = (long)(milliseconds / 1000u);
    timeout->tv_usec = (long)(milliseconds % 1000u) * 1000L;
}

static unsigned int x70_bsd_remaining(unsigned int deadline)
{
    int32_t remaining = (int32_t)(deadline - x70_bsd_stock_milliseconds());
    return remaining > 0 ? (unsigned int)remaining : 0u;
}

static int x70_bsd_wait(int socket, int for_write, int timed,
                        unsigned int deadline)
{
    fd_set set;
    struct timeval timeout;
    struct timeval *timeout_pointer = 0;
    int ready;

    if (socket >= FD_SETSIZE)
        return x70_bsd_fail(EINVAL);
    FD_ZERO(&set);
    FD_SET(socket, &set);
    if (timed) {
        x70_bsd_milliseconds_to_timeval(x70_bsd_remaining(deadline), &timeout);
        timeout_pointer = &timeout;
    }
    if (for_write)
        ready = select(socket + 1, 0, &set, 0, timeout_pointer);
    else
        ready = select(socket + 1, &set, 0, 0, timeout_pointer);
    if (ready <= 0)
        return ready;
    return FD_ISSET(socket, &set) ? 1 : 0;
}

static int x70_bsd_check_flags(unsigned int flags, unsigned int allowed)
{
    return (flags & ~allowed) == 0 ? 0 : x70_bsd_fail(EINVAL);
}

static int x70_bsd_copy_option(void *destination, socklen_t *destination_length,
                               const void *source, unsigned int source_length)
{
    unsigned int copy;

    if (destination == 0 || destination_length == 0)
        return x70_bsd_fail(EFAULT);
    copy = *destination_length < source_length
           ? *destination_length : source_length;
    x70_bsd_copy_bytes(destination, source, copy);
    *destination_length = source_length;
    return 0;
}

/* The stock allocator owns descriptor lifetimes. A broken connection can
 * fail close, then station teardown releases the descriptor anyway. When
 * stock issues that number again the old wrapper state is stale. Closing
 * the new socket here would make every reconnect fail with EMFILE. */
static int adopt_socket(int descriptor, int type)
{
    struct x70_bsd_socket_state *state;
    if (descriptor >= X70_BSD_SOCKET_LIMIT) {
        x70_bsd_stock_close(descriptor);
        return x70_bsd_fail(EMFILE);
    }
    state = &x70_bsd_sockets[descriptor];
    x70_bsd_zero_bytes(state, sizeof(*state));
    if (x70_bsd_stock_wait_mode(descriptor, 1) < 0) {
        int error = x70_bsd_stock_failure(descriptor);
        x70_bsd_stock_close(descriptor);
        return x70_bsd_fail(error);
    }
    state->used = 1;
    state->type = (unsigned char)type;
    state->open_flags = O_RDWR;
    return descriptor;
}

int socket(int domain, int type, int protocol)
{
    int descriptor = x70_bsd_stock_create(domain, type, protocol);
    if (descriptor < 0)
        return x70_bsd_fail(x70_bsd_stock_failure(-1));
    return adopt_socket(descriptor, type);
}

int bind(int descriptor, const struct sockaddr *address, socklen_t address_length)
{
    struct x70_bsd_stock_address record;
    int result;

    if (x70_bsd_state(descriptor) == 0)
        return -1;
    if (x70_bsd_to_stock(address, address_length, &record) < 0)
        return -1;
    result = x70_bsd_stock_bind(descriptor, &record, 16);
    if (result < 0)
        return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
    return 0;
}

int connect(int descriptor, const struct sockaddr *address,
            socklen_t address_length)
{
    struct x70_bsd_socket_state *state = x70_bsd_state(descriptor);
    struct x70_bsd_stock_address record;
    int mode;
    int result;

    if (state == 0)
        return -1;
    if (x70_bsd_to_stock(address, address_length, &record) < 0)
        return -1;
    mode = (state->open_flags & O_NONBLOCK) != 0 ? 0 : 1;
    if (x70_bsd_stock_wait_mode(descriptor, mode) < 0)
        return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
    result = x70_bsd_stock_connect(descriptor, &record, 16);
    if (result < 0)
        return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
    return 0;
}

int listen(int descriptor, int backlog)
{
    int result;

    if (x70_bsd_state(descriptor) == 0)
        return -1;
    result = x70_bsd_stock_listen(descriptor, backlog);
    if (result < 0)
        return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
    return 0;
}

int accept(int descriptor, struct sockaddr *address, socklen_t *address_length)
{
    struct x70_bsd_socket_state *listener = x70_bsd_state(descriptor);
    struct x70_bsd_stock_address record;
    unsigned int record_length = 16;
    int child_descriptor;
    int mode;

    if (listener == 0)
        return -1;
    if (address != 0 && address_length == 0)
        return x70_bsd_fail(EFAULT);
    mode = (listener->open_flags & O_NONBLOCK) != 0 ? 0 : 1;
    if (x70_bsd_stock_wait_mode(descriptor, mode) < 0)
        return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
    child_descriptor = x70_bsd_stock_accept(descriptor,
                                            address ? &record : 0,
                                            address ? &record_length : 0);
    if (child_descriptor < 0)
        return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
    if (adopt_socket(child_descriptor, SOCK_STREAM) < 0)
        return -1;
    if (address != 0)
        x70_bsd_from_stock(&record, address, address_length);
    return child_descriptor;
}

ssize_t send(int descriptor, const void *buffer, size_t length, int flags)
{
    struct x70_bsd_socket_state *state = x70_bsd_state(descriptor);
    unsigned int call_flags;
    unsigned int deadline = 0;
    int timed;
    int result;

    if (state == 0)
        return -1;
    if (x70_bsd_check_flags((unsigned int)flags,
                            MSG_OOB | MSG_DONTROUTE | MSG_WAITALL |
                            MSG_DONTWAIT) < 0)
        return -1;
    if (length == 0)
        return 0;
    if (length > X70_BSD_MAX_IO || buffer == 0)
        return x70_bsd_fail(EINVAL);
    timed = state->send_timeout_set;
    if (timed)
        deadline = x70_bsd_stock_milliseconds() + state->send_timeout_ms;
    call_flags = (unsigned int)flags;
    if (timed || (flags & MSG_DONTWAIT))
        call_flags |= X70_BSD_STOCK_NONBLOCK;
    if (!timed && !(flags & MSG_DONTWAIT)) {
        result = x70_bsd_stock_send(descriptor, buffer, (unsigned int)length,
                                    call_flags);
        if (result < 0)
            return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
        return result;
    }
    for (;;) {
        int waiting;

        result = x70_bsd_stock_send(descriptor, buffer, (unsigned int)length,
                                    call_flags);
        if (result >= 0)
            return result;
        if (x70_bsd_stock_error(descriptor) != X70_BSD_STOCK_EWOULDBLOCK)
            return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
        if (flags & MSG_DONTWAIT)
            return x70_bsd_fail(EWOULDBLOCK);
        waiting = x70_bsd_wait(descriptor, 1, timed, deadline);
        if (waiting == 0)
            return x70_bsd_fail(EWOULDBLOCK);
        if (waiting < 0)
            return -1;
    }
}

ssize_t recv(int descriptor, void *buffer, size_t length, int flags)
{
    struct x70_bsd_socket_state *state = x70_bsd_state(descriptor);
    unsigned int call_flags;
    unsigned int deadline = 0;
    unsigned int received = 0;
    int timed;
    int accumulate;

    if (state == 0)
        return -1;
    if (x70_bsd_check_flags((unsigned int)flags,
                            MSG_OOB | MSG_PEEK | MSG_WAITALL |
                            MSG_DONTWAIT) < 0)
        return -1;
    if (length == 0)
        return 0;
    if (length > X70_BSD_MAX_IO || buffer == 0)
        return x70_bsd_fail(EINVAL);
    timed = state->receive_timeout_set;
    if (timed)
        deadline = x70_bsd_stock_milliseconds() + state->receive_timeout_ms;
    call_flags = (unsigned int)flags;
    if (timed || (flags & MSG_DONTWAIT))
        call_flags |= X70_BSD_STOCK_NONBLOCK;
    accumulate = state->type == SOCK_STREAM && (flags & MSG_WAITALL) != 0 &&
                 (flags & MSG_PEEK) == 0 && (flags & MSG_DONTWAIT) == 0;
    if (!timed && !(flags & MSG_DONTWAIT)) {
        int result = x70_bsd_stock_recv(descriptor, buffer, (unsigned int)length,
                                        call_flags);
        if (result >= 0)
            return result;
        if (x70_bsd_stock_error(descriptor) == X70_BSD_STOCK_EMSGSIZE &&
            state->type != SOCK_STREAM)
            return (ssize_t)length;
        return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
    }
    for (;;) {
        unsigned int request = (unsigned int)length - received;
        int result;
        int waiting;

        result = x70_bsd_stock_recv(descriptor,
                                    (unsigned char *)buffer + received,
                                    request, call_flags);
        if (result >= 0) {
            received += (unsigned int)result;
            if (!accumulate || received >= (unsigned int)length || result == 0)
                return (ssize_t)received;
        } else {
            int stock_error = x70_bsd_stock_error(descriptor);
            if (stock_error == X70_BSD_STOCK_EMSGSIZE &&
                state->type != SOCK_STREAM)
                return (ssize_t)length;
            if (stock_error != X70_BSD_STOCK_EWOULDBLOCK) {
                if (received != 0)
                    return (ssize_t)received;
                return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
            }
            if (flags & MSG_DONTWAIT) {
                if (received != 0)
                    return (ssize_t)received;
                return x70_bsd_fail(EWOULDBLOCK);
            }
        }
        waiting = x70_bsd_wait(descriptor, 0, timed, deadline);
        if (waiting == 0) {
            if (received != 0)
                return (ssize_t)received;
            return x70_bsd_fail(EWOULDBLOCK);
        }
        if (waiting < 0) {
            if (received != 0)
                return (ssize_t)received;
            return -1;
        }
    }
}

ssize_t sendto(int descriptor, const void *buffer, size_t length, int flags,
               const struct sockaddr *address, socklen_t address_length)
{
    struct x70_bsd_socket_state *state = x70_bsd_state(descriptor);
    struct x70_bsd_stock_address record;
    unsigned int call_flags;
    unsigned int deadline = 0;
    int timed;
    int result;

    if (state == 0)
        return -1;
    if (state->type == SOCK_STREAM)
        return send(descriptor, buffer, length, flags);
    if (address == 0)
        return send(descriptor, buffer, length, flags);
    if (x70_bsd_check_flags((unsigned int)flags,
                            MSG_DONTROUTE | MSG_DONTWAIT) < 0)
        return -1;
    if (length == 0 || length > X70_BSD_MAX_IO || buffer == 0)
        return x70_bsd_fail(EINVAL);
    if (x70_bsd_to_stock(address, address_length, &record) < 0)
        return -1;
    timed = state->send_timeout_set;
    if (timed)
        deadline = x70_bsd_stock_milliseconds() + state->send_timeout_ms;
    call_flags = (unsigned int)flags;
    if (timed || (flags & MSG_DONTWAIT))
        call_flags |= X70_BSD_STOCK_NONBLOCK;
    if (!timed && !(flags & MSG_DONTWAIT)) {
        result = x70_bsd_stock_sendto(descriptor, buffer, (unsigned int)length,
                                      call_flags, &record, 16);
        if (result < 0)
            return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
        return result;
    }
    for (;;) {
        int waiting;

        result = x70_bsd_stock_sendto(descriptor, buffer, (unsigned int)length,
                                      call_flags, &record, 16);
        if (result >= 0)
            return result;
        if (x70_bsd_stock_error(descriptor) != X70_BSD_STOCK_EWOULDBLOCK)
            return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
        if (flags & MSG_DONTWAIT)
            return x70_bsd_fail(EWOULDBLOCK);
        waiting = x70_bsd_wait(descriptor, 1, timed, deadline);
        if (waiting == 0)
            return x70_bsd_fail(EWOULDBLOCK);
        if (waiting < 0)
            return -1;
    }
}

ssize_t recvfrom(int descriptor, void *buffer, size_t length, int flags,
                 struct sockaddr *address, socklen_t *address_length)
{
    struct x70_bsd_socket_state *state = x70_bsd_state(descriptor);
    struct x70_bsd_stock_address record;
    unsigned int record_length = 16;
    unsigned int call_flags;
    unsigned int deadline = 0;
    int timed;
    int result;

    if (state == 0)
        return -1;
    if (address != 0 && address_length == 0)
        return x70_bsd_fail(EFAULT);
    if (length > X70_BSD_MAX_IO || (length != 0 && buffer == 0))
        return x70_bsd_fail(EINVAL);
    if (state->type == SOCK_STREAM) {
        ssize_t received = recv(descriptor, buffer, length, flags);
        if (received >= 0 && address != 0) {
            int saved = errno;
            if (x70_bsd_stock_peer_address(descriptor, &record) == 0)
                x70_bsd_from_stock(&record, address, address_length);
            else
                x70_bsd_zero_sockaddr(address, address_length);
            errno = saved;
        }
        return received;
    }
    if (x70_bsd_check_flags((unsigned int)flags, MSG_PEEK | MSG_DONTWAIT) < 0)
        return -1;
    if (length == 0)
        return x70_bsd_fail(EINVAL);
    timed = state->receive_timeout_set;
    if (timed)
        deadline = x70_bsd_stock_milliseconds() + state->receive_timeout_ms;
    call_flags = (unsigned int)flags;
    if (timed || (flags & MSG_DONTWAIT))
        call_flags |= X70_BSD_STOCK_NONBLOCK;
    if (!timed && !(flags & MSG_DONTWAIT)) {
        result = x70_bsd_stock_recvfrom(descriptor, buffer,
                                        (unsigned int)length, call_flags,
                                        address ? &record : 0,
                                        address ? &record_length : 0);
        if (result >= 0) {
            if (address != 0)
                x70_bsd_from_stock(&record, address, address_length);
            return result;
        }
        if (x70_bsd_stock_error(descriptor) == X70_BSD_STOCK_EMSGSIZE) {
            if (address != 0)
                x70_bsd_from_stock(&record, address, address_length);
            return (ssize_t)length;
        }
        return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
    }
    for (;;) {
        int waiting;

        result = x70_bsd_stock_recvfrom(descriptor, buffer,
                                        (unsigned int)length, call_flags,
                                        address ? &record : 0,
                                        address ? &record_length : 0);
        if (result >= 0) {
            if (address != 0)
                x70_bsd_from_stock(&record, address, address_length);
            return result;
        }
        if (x70_bsd_stock_error(descriptor) == X70_BSD_STOCK_EMSGSIZE) {
            if (address != 0)
                x70_bsd_from_stock(&record, address, address_length);
            return (ssize_t)length;
        }
        if (x70_bsd_stock_error(descriptor) != X70_BSD_STOCK_EWOULDBLOCK)
            return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
        if (flags & MSG_DONTWAIT)
            return x70_bsd_fail(EWOULDBLOCK);
        waiting = x70_bsd_wait(descriptor, 0, timed, deadline);
        if (waiting == 0)
            return x70_bsd_fail(EWOULDBLOCK);
        if (waiting < 0)
            return -1;
    }
}

int select(int nfds, fd_set *readfds, fd_set *writefds, fd_set *exceptfds,
           struct timeval *timeout)
{
    struct x70_bsd_stock_timeval stock_timeout;
    struct x70_bsd_stock_timeval *stock_timeout_pointer = 0;
    unsigned int read_words[2] = {0, 0};
    unsigned int write_words[2] = {0, 0};
    unsigned int error_words[2] = {0, 0};
    unsigned int *read_pointer = 0;
    unsigned int *write_pointer = 0;
    unsigned int *error_pointer = 0;
    int limit = nfds;
    int index;
    int count = 0;
    int ready;

    if (nfds < 0 || nfds > FD_SETSIZE)
        return x70_bsd_fail(EINVAL);
    if (timeout != 0) {
        if (timeout->tv_sec < 0 || timeout->tv_usec < 0 ||
            timeout->tv_usec >= 1000000L || timeout->tv_sec > 2147483L)
            return x70_bsd_fail(EINVAL);
        stock_timeout.seconds = (int)timeout->tv_sec;
        stock_timeout.microseconds = (unsigned int)timeout->tv_usec;
        stock_timeout_pointer = &stock_timeout;
    }
    for (index = 0; index < nfds; ++index) {
        int in_read = readfds != 0 && FD_ISSET(index, readfds);
        int in_write = writefds != 0 && FD_ISSET(index, writefds);
        int in_error = exceptfds != 0 && FD_ISSET(index, exceptfds);
        if (!in_read && !in_write && !in_error)
            continue;
        if (!x70_bsd_sockets[index].used)
            return x70_bsd_fail(EBADF);
        if (in_read)
            read_words[index >> 5] |= 1u << (index & 31);
        if (in_write)
            write_words[index >> 5] |= 1u << (index & 31);
        if (in_error)
            error_words[index >> 5] |= 1u << (index & 31);
    }
    if (readfds != 0)
        read_pointer = read_words;
    if (writefds != 0)
        write_pointer = write_words;
    if (exceptfds != 0)
        error_pointer = error_words;
    if (limit == 0)
        limit = 1;
    ready = x70_bsd_stock_select(limit, read_pointer, write_pointer,
                                 error_pointer, stock_timeout_pointer);
    if (ready < 0)
        return x70_bsd_fail(x70_bsd_stock_failure(-1));
    if (readfds != 0)
        FD_ZERO(readfds);
    if (writefds != 0)
        FD_ZERO(writefds);
    if (exceptfds != 0)
        FD_ZERO(exceptfds);
    for (index = 0; index < nfds; ++index) {
        int in_read = readfds != 0 &&
                      (read_words[index >> 5] & (1u << (index & 31))) != 0;
        int in_write = writefds != 0 &&
                       (write_words[index >> 5] & (1u << (index & 31))) != 0;
        int in_error = exceptfds != 0 &&
                       (error_words[index >> 5] & (1u << (index & 31))) != 0;
        if (in_read)
            FD_SET(index, readfds);
        if (in_write)
            FD_SET(index, writefds);
        if (in_error)
            FD_SET(index, exceptfds);
        if (in_read || in_write || in_error)
            ++count;
    }
    return count;
}

int close(int descriptor)
{
    struct x70_bsd_socket_state *state = x70_bsd_state(descriptor);
    int result;

    if (state == 0)
        return -1;
    result = x70_bsd_stock_close(descriptor);
    if (result < 0) {
        int error = x70_bsd_stock_failure(descriptor);
        if (error == EALREADY)
            x70_bsd_zero_bytes(state, sizeof(*state));
        return x70_bsd_fail(error);
    }
    x70_bsd_zero_bytes(state, sizeof(*state));
    return 0;
}

int setsockopt(int descriptor, int level, int option, const void *value,
               socklen_t length)
{
    struct x70_bsd_socket_state *state = x70_bsd_state(descriptor);
    unsigned int milliseconds;
    int is_timeout = 0;
    int result;

    if (state == 0)
        return -1;
    if (value == 0 || length == 0)
        return x70_bsd_fail(EINVAL);
    if (level == X70_BSD_NUTTX_SOL_SOCKET &&
        (option == X70_BSD_NUTTX_SO_RCVTIMEO ||
         option == X70_BSD_NUTTX_SO_SNDTIMEO)) {
        if (x70_bsd_nuttx_timeout_to_milliseconds(value, length,
                                                  &milliseconds) < 0)
            return -1;
        option = option == X70_BSD_NUTTX_SO_RCVTIMEO
                 ? SO_RCVTIMEO : SO_SNDTIMEO;
        is_timeout = 1;
    } else if (level == SOL_SOCKET &&
               (option == SO_RCVTIMEO || option == SO_SNDTIMEO)) {
        if (length < sizeof(struct timeval))
            return x70_bsd_fail(EINVAL);
        if (x70_bsd_timeout_to_milliseconds((const struct timeval *)value,
                                            &milliseconds) < 0)
            return -1;
        is_timeout = 1;
    }
    if (is_timeout) {
        if (option == SO_RCVTIMEO) {
            state->receive_timeout_ms = milliseconds;
            state->receive_timeout_set = milliseconds != 0;
        } else {
            state->send_timeout_ms = milliseconds;
            state->send_timeout_set = milliseconds != 0;
        }
        return 0;
    }
    result = x70_bsd_stock_set_option(descriptor, level, option, value,
                                      (unsigned int)length);
    if (result < 0)
        return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
    return 0;
}

int getsockopt(int descriptor, int level, int option, void *value,
               socklen_t *length)
{
    struct x70_bsd_socket_state *state = x70_bsd_state(descriptor);
    struct timeval timeout;
    int type;
    int error;
    int raw;

    if (state == 0)
        return -1;
    if (level != SOL_SOCKET)
        return x70_bsd_fail(ENOPROTOOPT);
    switch (option) {
    case SO_RCVTIMEO:
        x70_bsd_milliseconds_to_timeval(
            state->receive_timeout_set ? state->receive_timeout_ms : 0,
            &timeout);
        return x70_bsd_copy_option(value, length, &timeout,
                                   sizeof(timeout));
    case SO_SNDTIMEO:
        x70_bsd_milliseconds_to_timeval(
            state->send_timeout_set ? state->send_timeout_ms : 0,
            &timeout);
        return x70_bsd_copy_option(value, length, &timeout,
                                   sizeof(timeout));
    case SO_TYPE:
        type = state->type;
        return x70_bsd_copy_option(value, length, &type, sizeof(type));
    case SO_ERROR:
        raw = x70_bsd_stock_error(descriptor);
        if (raw == X70_BSD_STOCK_EWOULDBLOCK ||
            raw == X70_BSD_STOCK_EINPROGRESS ||
            raw == X70_BSD_STOCK_EALREADY)
            raw = 0;
        if ((unsigned int)raw == state->reported_stock_error)
            raw = 0;
        else
            state->reported_stock_error = (unsigned int)raw;
        error = raw == 0 ? 0 : x70_bsd_errno_from_stock(raw);
        return x70_bsd_copy_option(value, length, &error, sizeof(error));
    default:
        return x70_bsd_fail(ENOPROTOOPT);
    }
}

static int x70_bsd_name(int descriptor, int peer, struct sockaddr *address,
                        socklen_t *address_length)
{
    struct x70_bsd_stock_address record;
    int result;

    if (x70_bsd_state(descriptor) == 0)
        return -1;
    if (address == 0 || address_length == 0)
        return x70_bsd_fail(EFAULT);
    result = peer ? x70_bsd_stock_peer_address(descriptor, &record)
                  : x70_bsd_stock_local_address(descriptor, &record);
    if (result < 0)
        return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
    x70_bsd_from_stock(&record, address, address_length);
    return 0;
}

int getsockname(int descriptor, struct sockaddr *address,
                socklen_t *address_length)
{
    return x70_bsd_name(descriptor, 0, address, address_length);
}

int getpeername(int descriptor, struct sockaddr *address,
                socklen_t *address_length)
{
    return x70_bsd_name(descriptor, 1, address, address_length);
}

int fcntl(int descriptor, int command, ...)
{
    struct x70_bsd_socket_state *state = x70_bsd_state(descriptor);

    if (state == 0)
        return -1;
    switch (command) {
    case F_GETFL:
        return (int)state->open_flags;
    case F_SETFL: {
        va_list arguments;
        int value;
        int nonblock;

        va_start(arguments, command);
        value = va_arg(arguments, int);
        va_end(arguments);
        nonblock = (value & O_NONBLOCK) != 0;
        if (x70_bsd_stock_wait_mode(descriptor, nonblock ? 0 : 1) < 0)
            return x70_bsd_fail(x70_bsd_stock_failure(descriptor));
        state->open_flags = O_RDWR | (nonblock ? O_NONBLOCK : 0);
        return 0;
    }
    case F_GETFD:
        return 0;
    case F_SETFD:
        /* FD_CLOEXEC has no meaning in mod code; accept and ignore it. */
        return 0;
    default:
        return x70_bsd_fail(EINVAL);
    }
}
