#include "socket.h"
#include "flight.h"
#include "speed.h"
#include "x70_timer_clock.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <string.h>

static int connection = -1;

/* The X70 millisecond clock can step backward at a tick boundary. */
static unsigned elapsed(unsigned start)
{
    unsigned delta = FM_TimerClock_milliseconds() - start;
    return (int)delta < 0 ? 0 : delta;
}

static int failed(int error)
{
    FM_RecCurrent.socket_error = error;
    return 0;
}

/* Use the stock descriptor wait. Slice a stall so we still see changes in
 * ACKs, credits and RTT. Spurious readiness never renews the deadline. */
static int ready(unsigned op, unsigned progress, unsigned limit)
{
    struct FM_RecSample *s = &FM_RecCurrent;
    unsigned started = FM_TimerClock_milliseconds();
    int reading = op == FM_OP_RECEIVE;
    s->op = op;
    if (op == FM_OP_BLOCKED) ++s->blocked;
    if (op == FM_OP_PACED) ++s->paced;
    for (;;) {
        unsigned age = elapsed(progress);
        if (age >= limit) return failed(ETIMEDOUT);
        unsigned slice = limit - age;
        if (slice > 500) slice = 500;
        struct timeval timeout = {0, slice * 1000};
        fd_set set;
        FD_ZERO(&set);
        FD_SET(connection, &set);
        unsigned before = FM_TimerClock_milliseconds();
        int n = select(connection + 1, reading ? &set : 0, reading ? 0 : &set, 0, &timeout);
        int error = n < 0 ? errno : 0;
        unsigned ms = elapsed(before);
        if (op == FM_OP_BLOCKED) s->blocked_ms += ms;
        if (op == FM_OP_PACED) {
            s->paced_ms += ms;
            FM_RecSpeed_result.wait_ms += ms;
        }
        unsigned wait = elapsed(started);
        if (wait > s->max_wait_ms) s->max_wait_ms = wait;
        if (error) return failed(error);
        if (!n || wait >= 500) FM_RecFlight_sample(0);
        if (n > 0 && FD_ISSET(connection, &set)) return 1;
    }
}

int FM_RecSocket_transfer(unsigned char *p, unsigned int bytes, int writing)
{
    struct FM_RecSample *s = &FM_RecCurrent;
    unsigned progress = FM_TimerClock_milliseconds();
    while (bytes) {
        s->op = writing ? FM_OP_SEND : FM_OP_RECEIVE;
        s->requested = bytes;
        unsigned start = FM_TimerClock_milliseconds();
        int n = writing ? send(connection, p, bytes, MSG_DONTWAIT) :
                          recv(connection, p, bytes, MSG_DONTWAIT);
        int error = n < 0 ? errno : 0;
        s->last_count = n;
        if (writing) {
            unsigned ms = elapsed(start);
            FM_RecSpeed_result.send_ms += ms;
            if (ms > FM_RecSpeed_result.max_send_ms) FM_RecSpeed_result.max_send_ms = ms;
        }
        if (n < 0) {
            if (error != EWOULDBLOCK && error != EAGAIN) return failed(error);
            if (!ready(writing ? FM_OP_BLOCKED : FM_OP_RECEIVE, progress, 15000)) return 0;
            /* Stock PTP waits both on would-block and at loop bottom. */
            if (!writing || !FM_RecSpeed_config.wait_writable) continue;
        } else {
            if (!n) return failed(writing ? EIO : 0);
            progress = FM_TimerClock_milliseconds();
            if (writing) {
                ++FM_RecSpeed_result.send_calls;
                if ((unsigned)n < bytes) ++FM_RecSpeed_result.short_writes;
                s->accepted += n;
            }
            p += n;
            bytes -= n;
            if (!writing || !FM_RecSpeed_config.wait_writable) continue;
            ++FM_RecSpeed_result.waits;
        }
        if (!ready(FM_OP_PACED, progress, 15000)) return 0;
    }
    s->op = FM_OP_NONE;
    FM_RecFlight_sample(0);
    return 1;
}

int FM_RecSocket_dial(const unsigned char *address, unsigned int gateway)
{
    struct sockaddr_in peer = {0};
    int error = 0;
    socklen_t length = sizeof error;
    FM_RecFlight_stage(FM_STAGE_SOCKET);
    peer.sin_family = AF_INET;
    peer.sin_port = htons(55743);
    memcpy(&peer.sin_addr.s_addr, address, 4);
    if (!peer.sin_addr.s_addr) peer.sin_addr.s_addr = htonl(gateway);
    if (!peer.sin_addr.s_addr) return failed(EINVAL);
    connection = socket(AF_INET, SOCK_STREAM, 0);
    if (connection < 0) return failed(errno);
    if (connection >= FD_SETSIZE) return failed(EINVAL);
    FM_RecFlight_descriptor(connection);
    FM_RecFlight_stage(FM_STAGE_OPTIONS);
    if (fcntl(connection, F_SETFL, O_NONBLOCK) || !FM_RecSocket_configure(connection))
        return failed(errno);
    FM_RecSpeed_result.send_capacity = FM_RecSpeed_config.send_bytes;
    FM_RecSpeed_result.low_water = FM_RecSpeed_config.low_water;
    FM_RecFlight_stage(FM_STAGE_CONNECT);
    FM_RecCurrent.op = FM_OP_CONNECT;
    if (connect(connection, (struct sockaddr *)&peer, sizeof peer) != 0) {
        if (errno != EINPROGRESS && errno != EWOULDBLOCK) return failed(errno);
        if (!ready(FM_OP_CONNECT, FM_TimerClock_milliseconds(), 4000)) return 0;
        if (getsockopt(connection, SOL_SOCKET, SO_ERROR, &error, &length)) return failed(errno);
        if (error) return failed(error);
    }
    FM_RecCurrent.op = FM_OP_NONE;
    return 1;
}

/* Wait locally for a push. Bound the wait so shooting and teardown can
 * reclaim the worker. A timeout sends nothing to the phone. */
int FM_RecSocket_waitForInput(unsigned ms)
{
    if (connection < 0) return -1;
    struct timeval timeout = {ms / 1000, (ms % 1000) * 1000};
    fd_set set;
    FD_ZERO(&set);
    FD_SET(connection, &set);
    return select(connection + 1, &set, 0, 0, &timeout);
}

void FM_RecSocket_close(void)
{
    if (connection < 0) return;
    FM_RecFlight_sample(1);
    FM_RecFlight_descriptor(-1);
    if (close(connection)) FM_RecCurrent.close_error = errno;
    connection = -1;
}
