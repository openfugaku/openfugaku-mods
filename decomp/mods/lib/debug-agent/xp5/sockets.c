#include "../include/fm_debug_platform.h"
#include "stock.h"

/* Up to these sizes the data travels in the message itself, between it and the caller's
 * buffer. Anything larger, and stock's own wrapper for receiving at any size, goes through
 * the memory at 0x17000000 that stock's features share, under a lock they hold for a whole
 * transfer. The agent uses neither. */
#define RECEIVE_BYTES 0x1e4u
#define SEND_BYTES 0x1dcu
#define TCP_LEVEL 6
#define SOCKET_LEVEL 1
#define REUSE_ADDRESS 2
#define NO_DELAY 1
#define SET_BITS 1024u /* 0x80 bytes */
#define DO_NOT_WAIT 0x40 /* MSG_DONTWAIT: select is the only wait, and has a limit */
#define LINUX_REFUSED (-1) /* Linux answered with an error. Lower values: no answer to be had */

/* 1 when ready, 0 after the time, negative on failure. */
static int wait(int socket, int for_writing, uint32_t milliseconds)
{
    uint64_t set[SET_BITS / 64u] = {0};
    const StockTime limit = {milliseconds / 1000u, milliseconds % 1000u * 1000u};

    if (linux_transport || socket < 0 || (uint32_t)socket >= SET_BITS)
        return -1;
    set[(uint32_t)socket / 64u] = 1ul << ((uint32_t)socket % 64u);
    return socket_select(socket + 1, for_writing ? 0 : set, for_writing ? set : 0, 0, &limit);
}

int FM_DebugPlatform_listen(uint16_t port)
{
    const uint8_t address[16] = {16, 2, (uint8_t)(port >> 8), (uint8_t)port};
    const uint32_t on = 1;
    const int listener = linux_transport ? -1 : socket_open(2, 1, 0);

    if (listener < 0)
        return FM_DEBUG_SOCKET_CLOSED;
    (void)socket_option(listener, SOCKET_LEVEL, REUSE_ADDRESS, &on, sizeof(on));
    /* A connection can be gone between select and accept, which then must not wait for the next one. */
    if (socket_set_blocking(listener, 0) == 0 && socket_bind(listener, address, sizeof(address)) == 0 &&
        socket_listen(listener, 1) == 0)
        return listener;
    FM_DebugPlatform_closeSocket(listener);
    return FM_DEBUG_SOCKET_CLOSED;
}

int FM_DebugPlatform_accept(int listener, uint32_t milliseconds)
{
    uint8_t address[16] = {0};
    int32_t bytes = sizeof(address);
    const uint32_t on = 1;
    const int ready = wait(listener, 0, milliseconds);
    int client;

    if (ready <= 0)
        return ready ? FM_DEBUG_SOCKET_CLOSED : FM_DEBUG_SOCKET_WAIT;
    client = socket_accept(listener, address, &bytes);
    if (client == LINUX_REFUSED) {
        FM_DebugPlatform_sleep(milliseconds); /* the connection is gone again */
        return FM_DEBUG_SOCKET_WAIT;
    }
    if (client < 0)
        return FM_DEBUG_SOCKET_CLOSED;
    (void)socket_option(client, TCP_LEVEL, NO_DELAY, &on, sizeof(on));
    return client;
}

int FM_DebugPlatform_receive(int socket, void *data, uint32_t bytes, uint32_t milliseconds)
{
    const int ready = wait(socket, 0, milliseconds);
    int count;

    if (ready <= 0)
        return ready ? FM_DEBUG_SOCKET_CLOSED : FM_DEBUG_SOCKET_WAIT;
    count = socket_receive(socket, data, (int32_t)(bytes < RECEIVE_BYTES ? bytes : RECEIVE_BYTES), DO_NOT_WAIT);
    return count > 0 ? count : FM_DEBUG_SOCKET_CLOSED; /* readable without data: the client closed it */
}

int FM_DebugPlatform_send(int socket, const void *data, uint32_t bytes, uint32_t milliseconds)
{
    const int ready = wait(socket, 1, milliseconds);
    int count;

    if (ready <= 0)
        return ready ? FM_DEBUG_SOCKET_CLOSED : FM_DEBUG_SOCKET_WAIT;
    count = socket_send(socket, data, (int32_t)(bytes < SEND_BYTES ? bytes : SEND_BYTES), DO_NOT_WAIT);
    return count > 0 ? count : FM_DEBUG_SOCKET_CLOSED;
}

void FM_DebugPlatform_closeSocket(int socket)
{
    if (socket >= 0 && !linux_transport)
        (void)socket_close(socket);
}
