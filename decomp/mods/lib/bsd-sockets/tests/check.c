#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stddef.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include "fake_stock.h"

#define CHECK(condition) \
    do { if (!(condition)) return __LINE__; } while (0)

static void setup(void)
{
    x70_bsd_sockets_reset();
    fake_stock_reset();
}

static void clear(void *destination, unsigned int length)
{
    unsigned char *bytes = destination;
    while (length != 0) {
        *bytes++ = 0;
        --length;
    }
}

static void make_address(struct sockaddr_in *address, unsigned short port,
                         unsigned int host_address)
{
    clear(address, sizeof(*address));
    address->sin_family = AF_INET;
    address->sin_port = htons(port);
    address->sin_addr.s_addr = htonl(host_address);
}

static const struct fake_call *call_number(enum fake_operation operation,
                                          int number)
{
    int index;
    for (index = 0; index < fake_stock_call_count(); ++index) {
        const struct fake_call *call = fake_stock_call_at(index);
        if (call->operation == operation) {
            if (number == 0)
                return call;
            --number;
        }
    }
    return 0;
}

/* X70, 2026-12-16. No connection, one stale slot with 15 s deadlines
 * and EMFILE on each retry after a transfer timed out at 9,175,040 bytes. */
static int test_station_restart(int incoming)
{
    struct timeval timeout = {15, 0};
    socklen_t length = sizeof(timeout);
    int listener, previous, current;
    setup();
    if (incoming) CHECK(socket(AF_INET, SOCK_STREAM, 0) == 1);
    previous = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(previous == 1 + incoming);
    CHECK(setsockopt(previous, SOL_SOCKET, SO_SNDTIMEO, &timeout, length) == 0);
    CHECK(setsockopt(previous, SOL_SOCKET, SO_RCVTIMEO, &timeout, length) == 0);
    CHECK(fcntl(previous, F_SETFL, O_NONBLOCK) == 0);
    fake_close_error = 0xd1;
    CHECK(close(previous) == -1 && errno == EBADF);
    fake_stock_reset(); /* Station restarted. Keep the mod's state intact. */
    if (incoming) {
        listener = socket(AF_INET, SOCK_STREAM, 0);
        CHECK(listener == 1);
        current = accept(listener, 0, 0);
    } else {
        current = socket(AF_INET, SOCK_STREAM, 0);
    }
    CHECK(current == previous);
    CHECK(fake_stock_count(FAKE_CLOSE) == 0);
    CHECK(fcntl(current, F_GETFL) == O_RDWR);
    CHECK(getsockopt(current, SOL_SOCKET, SO_SNDTIMEO, &timeout, &length) == 0);
    CHECK(timeout.tv_sec == 0 && timeout.tv_usec == 0);
    CHECK(getsockopt(current, SOL_SOCKET, SO_RCVTIMEO, &timeout, &length) == 0);
    CHECK(timeout.tv_sec == 0 && timeout.tv_usec == 0);
    CHECK(close(current) == 0);
    return 0;
}

static int test_create_and_close(void)
{
    int descriptor;
    const struct fake_call *call;

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    call = fake_stock_last(FAKE_CREATE);
    CHECK(call != 0 && call->argument0 == AF_INET);
    CHECK(call->argument1 == SOCK_STREAM && call->length == 0);
    call = fake_stock_last(FAKE_WAIT_MODE);
    CHECK(call != 0 && call->argument0 == 1);
    CHECK(fcntl(descriptor, F_GETFL) == O_RDWR);
    CHECK(close(descriptor) == 0);
    CHECK(fake_stock_last(FAKE_CLOSE) != 0);
    errno = 0;
    CHECK(fcntl(descriptor, F_GETFL) == -1);
    CHECK(errno == EBADF);
    return 0;
}

static int test_create_error(void)
{
    setup();
    fake_create_error = 0xf3;
    errno = 0;
    CHECK(socket(AF_INET, SOCK_STREAM, 0) == -1);
    CHECK(errno == EPROTONOSUPPORT);
    return 0;
}

static int test_bind_conversion(void)
{
    int descriptor;
    struct sockaddr_in address;
    const struct fake_call *call;
    unsigned int index;

    setup();
    descriptor = socket(AF_INET, SOCK_DGRAM, 0);
    CHECK(descriptor > 0);
    make_address(&address, 55740, 0xc0a80001u);
    CHECK(bind(descriptor, (const struct sockaddr *)&address,
               sizeof(address)) == 0);
    call = fake_stock_last(FAKE_BIND);
    CHECK(call != 0 && call->socket == descriptor && call->length == 16);
    CHECK(call->address.length == 16 && call->address.family == 2);
    CHECK(call->address.port == address.sin_port);
    CHECK(call->address.address == address.sin_addr.s_addr);
    for (index = 0; index < sizeof(call->address.zero); ++index)
        CHECK(call->address.zero[index] == 0);
    address.sin_family = 3;
    errno = 0;
    CHECK(bind(descriptor, (const struct sockaddr *)&address,
               sizeof(address)) == -1);
    CHECK(errno == EAFNOSUPPORT);
    CHECK(fake_stock_count(FAKE_BIND) == 1);
    return 0;
}

static int test_connect_modes(void)
{
    int descriptor;
    struct sockaddr_in address;
    const struct fake_call *call;

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    make_address(&address, 443, 0x0a000001u);
    CHECK(connect(descriptor, (const struct sockaddr *)&address,
                  sizeof(address)) == 0);
    call = fake_stock_last(FAKE_CONNECT);
    CHECK(call != 0 && call->length == 16);
    CHECK(call->address.port == address.sin_port);
    CHECK(call->address.address == address.sin_addr.s_addr);
    call = fake_stock_last(FAKE_WAIT_MODE);
    CHECK(call != 0 && call->argument0 == 1);

    CHECK(fcntl(descriptor, F_SETFL, O_NONBLOCK) == 0);
    call = fake_stock_last(FAKE_WAIT_MODE);
    CHECK(call != 0 && call->argument0 == 0);
    fake_connect_in_progress = 1;
    errno = 0;
    CHECK(connect(descriptor, (const struct sockaddr *)&address,
                  sizeof(address)) == -1);
    CHECK(errno == EINPROGRESS);
    return 0;
}

static int test_blocking_recv_and_send(void)
{
    int descriptor;
    const struct fake_call *call;
    char buffer[4];

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    fake_stock_set_data("abcd", 4);
    fake_stock_set_ready(descriptor, 1, 0, 0);
    CHECK(recv(descriptor, buffer, 4, 0) == 4);
    CHECK(buffer[0] == 'a' && buffer[3] == 'd');
    call = fake_stock_last(FAKE_RECV);
    CHECK(call != 0 && call->flags == 0);
    CHECK(fake_stock_count(FAKE_SELECT) == 0);
    CHECK(send(descriptor, "wxyz", 4, 0) == 4);
    call = fake_stock_last(FAKE_SEND);
    CHECK(call != 0 && call->flags == 0);
    CHECK(send(descriptor, "wxyz", 0, 0) == 0);
    CHECK(fake_stock_count(FAKE_SEND) == 1);
    return 0;
}

static int test_receive_timeout_success(void)
{
    int descriptor;
    struct timeval timeout;
    const struct fake_call *call;
    char buffer[4];

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    timeout.tv_sec = 0;
    timeout.tv_usec = 100000;
    CHECK(setsockopt(descriptor, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                     sizeof(timeout)) == 0);
    fake_stock_set_data("data", 4);
    fake_stock_set_ready(descriptor, 1, 0, 0);
    fake_recv_block_count = 1;
    CHECK(recv(descriptor, buffer, 4, 0) == 4);
    CHECK(fake_stock_count(FAKE_RECV) == 2);
    call = call_number(FAKE_RECV, 0);
    CHECK(call != 0 && (call->flags & 0x80) != 0);
    call = fake_stock_last(FAKE_SELECT);
    CHECK(call != 0 && call->timeout_ms == 100);
    CHECK(call->has_read_set && !call->has_write_set);
    return 0;
}

static int test_receive_timeout_expiry(void)
{
    int descriptor;
    struct timeval timeout;
    char buffer[4];
    const struct fake_call *call;

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    timeout.tv_sec = 0;
    timeout.tv_usec = 50000;
    CHECK(setsockopt(descriptor, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                     sizeof(timeout)) == 0);
    fake_recv_block_count = 5;
    fake_select_mode = FAKE_SELECT_TIMEOUT;
    errno = 0;
    CHECK(recv(descriptor, buffer, 4, 0) == -1);
    CHECK(errno == EWOULDBLOCK);
    call = fake_stock_last(FAKE_SELECT);
    CHECK(call != 0 && call->timeout_ms == 50);
    CHECK(fake_stock_clock() == 1050);
    return 0;
}

static int test_receive_deadline_after_spurious_readiness(void)
{
    int descriptor;
    struct timeval timeout;
    char buffer[4];
    const struct fake_call *first;
    const struct fake_call *second;

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    timeout.tv_sec = 0;
    timeout.tv_usec = 100000;
    CHECK(setsockopt(descriptor, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                     sizeof(timeout)) == 0);
    fake_recv_block_count = 2;
    fake_select_mode = FAKE_SELECT_SPURIOUS_THEN_TIMEOUT;
    fake_select_spurious = 1;
    fake_select_wait_ms = 30;
    errno = 0;
    CHECK(recv(descriptor, buffer, 4, 0) == -1);
    CHECK(errno == EWOULDBLOCK);
    CHECK(fake_stock_count(FAKE_SELECT) == 2);
    first = call_number(FAKE_SELECT, 0);
    second = call_number(FAKE_SELECT, 1);
    CHECK(first != 0 && first->timeout_ms == 100);
    CHECK(second != 0 && second->timeout_ms == 70);
    return 0;
}

static int test_send_timeout_partial(void)
{
    int descriptor;
    struct timeval timeout;
    const struct fake_call *call;

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    timeout.tv_sec = 0;
    timeout.tv_usec = 100000;
    CHECK(setsockopt(descriptor, SOL_SOCKET, SO_SNDTIMEO, &timeout,
                     sizeof(timeout)) == 0);
    fake_send_block_count = 1;
    fake_send_count = 5;
    fake_stock_set_ready(descriptor, 0, 1, 0);
    CHECK(send(descriptor, "abcdefgh", 8, 0) == 5);
    CHECK(fake_stock_count(FAKE_SEND) == 2);
    call = call_number(FAKE_SEND, 0);
    CHECK(call != 0 && (call->flags & 0x80) != 0);
    call = fake_stock_last(FAKE_SELECT);
    CHECK(call != 0 && call->timeout_ms == 100);
    CHECK(call->has_write_set && !call->has_read_set);
    return 0;
}

static int test_datagram_addresses(void)
{
    int descriptor;
    struct sockaddr_in address;
    struct sockaddr_in source;
    socklen_t source_length = sizeof(source);
    const struct fake_call *call;
    char buffer[4];

    setup();
    descriptor = socket(AF_INET, SOCK_DGRAM, 0);
    CHECK(descriptor > 0);
    make_address(&address, 4000, 0xc0a80005u);
    CHECK(sendto(descriptor, "ping", 4, 0, (const struct sockaddr *)&address,
                 sizeof(address)) == 4);
    call = fake_stock_last(FAKE_SENDTO);
    CHECK(call != 0 && call->length == 4 && call->flags == 0);
    CHECK(call->address.port == address.sin_port);
    CHECK(call->address.address == address.sin_addr.s_addr);

    fake_stock_set_data("pong", 4);
    fake_stock_set_ready(descriptor, 1, 0, 0);
    fake_source_port = htons(5353);
    fake_source_address = htonl(0x0a000009u);
    CHECK(recvfrom(descriptor, buffer, 4, 0, (struct sockaddr *)&source,
                   &source_length) == 4);
    CHECK(source.sin_family == AF_INET);
    CHECK(source.sin_port == htons(5353));
    CHECK(source.sin_addr.s_addr == htonl(0x0a000009u));
    CHECK(source_length == sizeof(source));
    return 0;
}

static int test_recvfrom_timeout_and_truncation(void)
{
    int descriptor;
    struct timeval timeout;
    struct sockaddr_in source;
    socklen_t source_length;
    const struct fake_call *call;
    char buffer[4];

    setup();
    descriptor = socket(AF_INET, SOCK_DGRAM, 0);
    CHECK(descriptor > 0);
    timeout.tv_sec = 0;
    timeout.tv_usec = 40000;
    CHECK(setsockopt(descriptor, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                     sizeof(timeout)) == 0);
    fake_recvfrom_block_count = 5;
    fake_select_mode = FAKE_SELECT_TIMEOUT;
    source_length = sizeof(source);
    errno = 0;
    CHECK(recvfrom(descriptor, buffer, 4, 0, (struct sockaddr *)&source,
                   &source_length) == -1);
    CHECK(errno == EWOULDBLOCK);
    call = fake_stock_last(FAKE_SELECT);
    CHECK(call != 0 && call->timeout_ms == 40);

    setup();
    descriptor = socket(AF_INET, SOCK_DGRAM, 0);
    CHECK(descriptor > 0);
    fake_stock_set_data("0123456789", 10);
    fake_stock_set_ready(descriptor, 1, 0, 0);
    fake_source_port = htons(777);
    fake_source_address = htonl(0x01020304u);
    fake_recvfrom_error = 0xf0;
    source_length = sizeof(source);
    CHECK(recvfrom(descriptor, buffer, 4, 0, (struct sockaddr *)&source,
                   &source_length) == 4);
    CHECK(source.sin_port == htons(777));
    CHECK(source.sin_addr.s_addr == htonl(0x01020304u));
    CHECK(source_length == sizeof(source));
    return 0;
}

static int test_sendto_timeout(void)
{
    int descriptor;
    struct timeval timeout;
    struct sockaddr_in address;
    const struct fake_call *call;

    setup();
    descriptor = socket(AF_INET, SOCK_DGRAM, 0);
    CHECK(descriptor > 0);
    timeout.tv_sec = 0;
    timeout.tv_usec = 60000;
    CHECK(setsockopt(descriptor, SOL_SOCKET, SO_SNDTIMEO, &timeout,
                     sizeof(timeout)) == 0);
    make_address(&address, 5000, 0x0a000003u);
    fake_sendto_block_count = 5;
    fake_select_mode = FAKE_SELECT_TIMEOUT;
    errno = 0;
    CHECK(sendto(descriptor, "data", 4, 0, (const struct sockaddr *)&address,
                 sizeof(address)) == -1);
    CHECK(errno == EWOULDBLOCK);
    call = fake_stock_last(FAKE_SELECT);
    CHECK(call != 0 && call->timeout_ms == 60);
    CHECK(call->has_write_set && !call->has_read_set);
    return 0;
}

static int test_select_conversion(void)
{
    int first;
    int second;
    fd_set read_set;
    fd_set write_set;
    struct timeval timeout;
    const struct fake_call *call;
    int ready;

    setup();
    first = socket(AF_INET, SOCK_STREAM, 0);
    second = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(first > 0 && second > 0 && second > first);
    fake_stock_set_ready(first, 1, 1, 0);
    fake_stock_set_ready(second, 1, 0, 0);
    FD_ZERO(&read_set);
    FD_ZERO(&write_set);
    FD_SET(first, &read_set);
    FD_SET(second, &read_set);
    FD_SET(first, &write_set);
    timeout.tv_sec = 1;
    timeout.tv_usec = 0;
    ready = select(second + 1, &read_set, &write_set, 0, &timeout);
    CHECK(ready == 2);
    CHECK(FD_ISSET(first, &read_set));
    CHECK(FD_ISSET(second, &read_set));
    CHECK(FD_ISSET(first, &write_set));
    CHECK(!FD_ISSET(second, &write_set));
    call = fake_stock_last(FAKE_SELECT);
    CHECK(call != 0 && call->argument0 == second + 1);
    CHECK(call->timeout_ms == 1000);
    CHECK(call->has_read_set && call->has_write_set);
    CHECK(!call->has_error_set);
    return 0;
}

static int test_select_timeout_and_bad_input(void)
{
    int descriptor;
    fd_set read_set;
    struct timeval timeout;
    int before;

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    FD_ZERO(&read_set);
    FD_SET(descriptor, &read_set);
    timeout.tv_sec = 0;
    timeout.tv_usec = 500000;
    fake_select_mode = FAKE_SELECT_TIMEOUT;
    CHECK(select(descriptor + 1, &read_set, 0, 0, &timeout) == 0);
    CHECK(!FD_ISSET(descriptor, &read_set));

    FD_ZERO(&read_set);
    FD_SET(descriptor + 1, &read_set);
    before = fake_stock_count(FAKE_SELECT);
    errno = 0;
    CHECK(select(descriptor + 2, &read_set, 0, 0, &timeout) == -1);
    CHECK(errno == EBADF);
    CHECK(fake_stock_count(FAKE_SELECT) == before);

    FD_ZERO(&read_set);
    FD_SET(descriptor, &read_set);
    timeout.tv_usec = 1000000;
    errno = 0;
    CHECK(select(descriptor + 1, &read_set, 0, 0, &timeout) == -1);
    CHECK(errno == EINVAL);
    return 0;
}

static int test_fcntl(void)
{
    int descriptor;
    const struct fake_call *call;

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    CHECK(fcntl(descriptor, F_GETFL) == O_RDWR);
    CHECK(fcntl(descriptor, F_SETFL, O_NONBLOCK) == 0);
    call = fake_stock_last(FAKE_WAIT_MODE);
    CHECK(call != 0 && call->argument0 == 0);
    CHECK(fcntl(descriptor, F_GETFL) == (O_RDWR | O_NONBLOCK));
    CHECK(fcntl(descriptor, F_SETFL, 0) == 0);
    call = fake_stock_last(FAKE_WAIT_MODE);
    CHECK(call != 0 && call->argument0 == 1);
    CHECK(fcntl(descriptor, F_GETFL) == O_RDWR);
    errno = 0;
    CHECK(fcntl(descriptor, 99) == -1);
    CHECK(errno == EINVAL);
    return 0;
}

static int test_options(void)
{
    int descriptor;
    struct timeval timeout;
    struct timeval returned;
    socklen_t returned_length;
    int type;

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    timeout.tv_sec = 1;
    timeout.tv_usec = 250000;
    CHECK(setsockopt(descriptor, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                     sizeof(timeout)) == 0);
    clear(&returned, sizeof(returned));
    returned_length = sizeof(returned);
    CHECK(getsockopt(descriptor, SOL_SOCKET, SO_RCVTIMEO, &returned,
                     &returned_length) == 0);
    CHECK(returned.tv_sec == 1 && returned.tv_usec == 250000);
    CHECK(returned_length == sizeof(returned));
    returned_length = sizeof(type);
    CHECK(getsockopt(descriptor, SOL_SOCKET, SO_TYPE, &type,
                     &returned_length) == 0);
    CHECK(type == SOCK_STREAM && returned_length == sizeof(type));
    returned_length = sizeof(type);
    errno = 0;
    CHECK(getsockopt(descriptor, SOL_SOCKET, SO_REUSEADDR, &type,
                     &returned_length) == -1);
    CHECK(errno == ENOPROTOOPT);
    timeout.tv_sec = 0;
    timeout.tv_usec = 1000000;
    errno = 0;
    CHECK(setsockopt(descriptor, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                     sizeof(timeout)) == -1);
    CHECK(errno == EINVAL);

    /* The pinned NuttX sources pass their freestanding level and option
     * numbers and a 64-bit tv_sec. */
    unsigned char nuttx_timeout[16];
    clear(nuttx_timeout, sizeof(nuttx_timeout));
    nuttx_timeout[0] = 2;
    CHECK(setsockopt(descriptor, 1, 20, nuttx_timeout,
                     sizeof(nuttx_timeout)) == 0);
    clear(&returned, sizeof(returned));
    returned_length = sizeof(returned);
    CHECK(getsockopt(descriptor, SOL_SOCKET, SO_RCVTIMEO, &returned,
                     &returned_length) == 0);
    CHECK(returned.tv_sec == 2 && returned.tv_usec == 0);
    errno = 0;
    CHECK(setsockopt(descriptor, 1, 20, nuttx_timeout, 8) == -1);
    CHECK(errno == EINVAL);
    return 0;
}

static int test_names(void)
{
    int descriptor;
    struct sockaddr_in name;
    socklen_t name_length;

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    fake_local_port = htons(1234);
    fake_local_address = htonl(0x0a000001u);
    fake_peer_port = htons(4321);
    fake_peer_address = htonl(0x0a000002u);
    name_length = sizeof(name);
    CHECK(getsockname(descriptor, (struct sockaddr *)&name,
                      &name_length) == 0);
    CHECK(name.sin_family == AF_INET);
    CHECK(name.sin_port == htons(1234));
    CHECK(name.sin_addr.s_addr == htonl(0x0a000001u));
    name_length = sizeof(name);
    CHECK(getpeername(descriptor, (struct sockaddr *)&name,
                      &name_length) == 0);
    CHECK(name.sin_port == htons(4321));
    CHECK(name.sin_addr.s_addr == htonl(0x0a000002u));
    name_length = 8;
    CHECK(getsockname(descriptor, (struct sockaddr *)&name,
                      &name_length) == 0);
    CHECK(name_length == sizeof(name));
    CHECK(name.sin_port == htons(1234));
    return 0;
}

static int test_accept(void)
{
    int listener;
    int child;
    struct sockaddr_in peer;
    socklen_t peer_length = sizeof(peer);
    const struct fake_call *call;

    setup();
    listener = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(listener > 0);
    CHECK(listen(listener, 5) == 0);
    call = fake_stock_last(FAKE_LISTEN);
    CHECK(call != 0 && call->argument0 == 5);
    fake_peer_port = htons(9000);
    fake_peer_address = htonl(0xc0a80003u);
    child = accept(listener, (struct sockaddr *)&peer, &peer_length);
    CHECK(child > 0 && child != listener);
    CHECK(peer.sin_port == htons(9000));
    CHECK(peer.sin_addr.s_addr == htonl(0xc0a80003u));
    CHECK(peer_length == sizeof(peer));
    CHECK(fcntl(child, F_GETFL) == O_RDWR);
    return 0;
}

static int test_waitall_and_peer_source(void)
{
    int descriptor;
    struct timeval timeout;
    struct sockaddr_in source;
    socklen_t source_length = sizeof(source);
    char buffer[6];
    int index;

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    timeout.tv_sec = 0;
    timeout.tv_usec = 100000;
    CHECK(setsockopt(descriptor, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                     sizeof(timeout)) == 0);
    fake_stock_set_data("abcdef", 6);
    fake_stock_set_ready(descriptor, 1, 0, 0);
    fake_recv_chunk = 2;
    CHECK(recv(descriptor, buffer, 6, MSG_WAITALL) == 6);
    CHECK(fake_stock_count(FAKE_RECV) == 3);
    for (index = 0; index < 6; ++index)
        CHECK(buffer[index] == "abcdef"[index]);

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    fake_stock_set_data("xy", 2);
    fake_stock_set_ready(descriptor, 1, 0, 0);
    fake_peer_port = htons(8443);
    fake_peer_address = htonl(0x0a00000au);
    CHECK(recvfrom(descriptor, buffer, 2, 0, (struct sockaddr *)&source,
                   &source_length) == 2);
    CHECK(source.sin_port == htons(8443));
    CHECK(source.sin_addr.s_addr == htonl(0x0a00000au));
    CHECK(fake_stock_count(FAKE_RECVFROM) == 0);
    return 0;
}

static int test_sendto_stream_uses_send(void)
{
    int descriptor;
    struct sockaddr_in address;

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    make_address(&address, 80, 0x0a000001u);
    CHECK(sendto(descriptor, "data", 4, 0, (const struct sockaddr *)&address,
                 sizeof(address)) == 4);
    CHECK(fake_stock_count(FAKE_SEND) == 1);
    CHECK(fake_stock_count(FAKE_SENDTO) == 0);
    return 0;
}

static int test_dontwait_returns_partial_without_waiting(void)
{
    int descriptor;
    char buffer[6];

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    fake_stock_set_data("abcdef", 6);
    fake_stock_set_ready(descriptor, 1, 0, 0);
    fake_recv_chunk = 2;
    CHECK(recv(descriptor, buffer, 6, MSG_WAITALL | MSG_DONTWAIT) == 2);
    CHECK(fake_stock_count(FAKE_SELECT) == 0);
    return 0;
}

static int test_close_error_and_so_error(void)
{
    int descriptor;
    int error;
    socklen_t error_length;
    struct sockaddr_in address;

    setup();
    descriptor = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(descriptor > 0);
    make_address(&address, 80, 0x0a000001u);
    fake_bind_error = 0x105;
    errno = 0;
    CHECK(bind(descriptor, (const struct sockaddr *)&address,
               sizeof(address)) == -1);
    CHECK(errno == ECONNREFUSED);
    error = 0;
    error_length = sizeof(error);
    CHECK(getsockopt(descriptor, SOL_SOCKET, SO_ERROR, &error,
                     &error_length) == 0);
    CHECK(error == ECONNREFUSED);
    error = -1;
    error_length = sizeof(error);
    CHECK(getsockopt(descriptor, SOL_SOCKET, SO_ERROR, &error,
                     &error_length) == 0);
    CHECK(error == 0);

    fake_close_error = 0xd1;
    errno = 0;
    CHECK(close(descriptor) == -1);
    CHECK(errno == EBADF);
    CHECK(fcntl(descriptor, F_GETFL) == O_RDWR);
    fake_close_error = 0;
    CHECK(close(descriptor) == 0);
    return 0;
}

static int test_errno_mapping(void)
{
    static const struct {
        int stock;
        int standard;
    } table[] = {
        {0x0c9, EPERM}, {0x0ca, ENOENT}, {0x0cb, ESRCH}, {0x0cc, EINTR},
        {0x0cd, EIO}, {0x0ce, ENXIO}, {0x0d1, EBADF}, {0x0d2, ECHILD},
        {0x0d4, ENOMEM}, {0x0d5, EACCES}, {0x0d6, EFAULT}, {0x0d9, EEXIST},
        {0x0db, ENODEV}, {0x0dc, ENOTDIR}, {0x0dd, EISDIR}, {0x0de, EINVAL},
        {0x0e0, EMFILE}, {0x0e4, ENOSPC}, {0x0ea, ERANGE},
        {0x0eb, EWOULDBLOCK}, {0x0ec, EINPROGRESS}, {0x0ed, EALREADY},
        {0x0ee, ENOTSOCK}, {0x0ef, EDESTADDRREQ}, {0x0f0, EMSGSIZE},
        {0x0f1, EPROTOTYPE}, {0x0f2, ENOPROTOOPT}, {0x0f3, EPROTONOSUPPORT},
        {0x0f4, ESOCKTNOSUPPORT}, {0x0f5, EOPNOTSUPP}, {0x0f6, EPFNOSUPPORT},
        {0x0f7, EAFNOSUPPORT}, {0x0f8, EADDRINUSE}, {0x0f9, EADDRNOTAVAIL},
        {0x0fa, ENETDOWN}, {0x0fb, ENETUNREACH}, {0x0fc, ENETRESET},
        {0x0fd, ECONNABORTED}, {0x0fe, ECONNRESET}, {0x0ff, ENOBUFS},
        {0x100, EISCONN}, {0x101, ENOTCONN}, {0x102, ESHUTDOWN},
        {0x103, ETOOMANYREFS}, {0x104, ETIMEDOUT}, {0x105, ECONNREFUSED},
        {0x108, EHOSTDOWN}, {0x109, EHOSTUNREACH}
    };
    unsigned int index;

    CHECK(x70_bsd_errno_from_stock(0) == 0);
    CHECK(x70_bsd_errno_from_stock(0x777) == EIO);
    for (index = 0; index < sizeof(table) / sizeof(table[0]); ++index)
        CHECK(x70_bsd_errno_from_stock(table[index].stock) ==
              table[index].standard);
    return 0;
}

int main(void)
{
    int line;

    line = test_station_restart(0);
    if (line) return line;
    line = test_station_restart(1);
    if (line) return line;
    line = test_create_and_close();
    if (line) return line;
    line = test_create_error();
    if (line) return line;
    line = test_bind_conversion();
    if (line) return line;
    line = test_connect_modes();
    if (line) return line;
    line = test_blocking_recv_and_send();
    if (line) return line;
    line = test_receive_timeout_success();
    if (line) return line;
    line = test_receive_timeout_expiry();
    if (line) return line;
    line = test_receive_deadline_after_spurious_readiness();
    if (line) return line;
    line = test_send_timeout_partial();
    if (line) return line;
    line = test_datagram_addresses();
    if (line) return line;
    line = test_recvfrom_timeout_and_truncation();
    if (line) return line;
    line = test_sendto_timeout();
    if (line) return line;
    line = test_select_conversion();
    if (line) return line;
    line = test_select_timeout_and_bad_input();
    if (line) return line;
    line = test_fcntl();
    if (line) return line;
    line = test_options();
    if (line) return line;
    line = test_names();
    if (line) return line;
    line = test_accept();
    if (line) return line;
    line = test_waitall_and_peer_source();
    if (line) return line;
    line = test_sendto_stream_uses_send();
    if (line) return line;
    line = test_dontwait_returns_partial_without_waiting();
    if (line) return line;
    line = test_close_error_and_so_error();
    if (line) return line;
    line = test_errno_mapping();
    if (line) return line;
    return 0;
}
