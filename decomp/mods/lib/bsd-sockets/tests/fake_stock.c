#include <errno.h>
#include <stddef.h>

#include "fake_stock.h"

struct fake_socket {
    int used;
    int type;
    int blocking;
    int readable;
    int writable;
    int exceptional;
    int last_error;
};

static struct fake_socket fake_sockets[64];
static struct fake_call fake_calls[FAKE_MAX_CALLS];
static int fake_call_count;
static unsigned char fake_data[256];
static unsigned int fake_data_length;
static unsigned int fake_data_offset;
static unsigned int fake_clock_ms;
static int fake_global_error;

int fake_create_error;
int fake_bind_error;
int fake_connect_error;
int fake_connect_in_progress;
int fake_listen_error;
int fake_accept_error;
int fake_accept_socket;
int fake_send_error;
int fake_send_count;
int fake_send_block_count;
int fake_recv_error;
int fake_recv_block_count;
int fake_recv_chunk;
int fake_sendto_error;
int fake_sendto_count;
int fake_sendto_block_count;
int fake_recvfrom_error;
int fake_recvfrom_block_count;
int fake_recvfrom_chunk;
int fake_select_mode;
unsigned int fake_select_wait_ms;
int fake_select_spurious;
int fake_select_error;
int fake_close_error;
int fake_set_option_error;
int fake_peer_error;
int fake_local_error;
int fake_wait_mode_error;
unsigned short fake_peer_port;
unsigned int fake_peer_address;
unsigned short fake_local_port;
unsigned int fake_local_address;
unsigned short fake_source_port;
unsigned int fake_source_address;

static void fake_zero(void *destination, unsigned int length)
{
    unsigned char *bytes = destination;
    while (length != 0) {
        *bytes++ = 0;
        --length;
    }
}

static void fake_copy(void *destination, const void *source,
                      unsigned int length)
{
    unsigned char *to = destination;
    const unsigned char *from = source;
    while (length != 0) {
        *to++ = *from++;
        --length;
    }
}

void fake_stock_reset(void)
{
    unsigned int index;
    struct fake_socket *socket;

    fake_call_count = 0;
    fake_data_length = 0;
    fake_data_offset = 0;
    fake_clock_ms = 1000;
    fake_global_error = 0;
    fake_create_error = 0;
    fake_bind_error = 0;
    fake_connect_error = 0;
    fake_connect_in_progress = 0;
    fake_listen_error = 0;
    fake_accept_error = 0;
    fake_accept_socket = -1;
    fake_send_error = 0;
    fake_send_count = 0;
    fake_send_block_count = 0;
    fake_recv_error = 0;
    fake_recv_block_count = 0;
    fake_recv_chunk = 0;
    fake_sendto_error = 0;
    fake_sendto_count = 0;
    fake_sendto_block_count = 0;
    fake_recvfrom_error = 0;
    fake_recvfrom_block_count = 0;
    fake_recvfrom_chunk = 0;
    fake_select_mode = FAKE_SELECT_READY;
    fake_select_wait_ms = 0;
    fake_select_spurious = 0;
    fake_select_error = 0;
    fake_close_error = 0;
    fake_set_option_error = 0;
    fake_peer_error = 0;
    fake_local_error = 0;
    fake_wait_mode_error = 0;
    fake_peer_port = 0;
    fake_peer_address = 0;
    fake_local_port = 0;
    fake_local_address = 0;
    fake_source_port = 0;
    fake_source_address = 0;
    for (index = 0; index < 64; ++index) {
        socket = &fake_sockets[index];
        fake_zero(socket, sizeof(*socket));
    }
    for (index = 0; index < FAKE_MAX_CALLS; ++index)
        fake_zero(&fake_calls[index], sizeof(fake_calls[index]));
    errno = 0;
}

void fake_stock_set_clock(unsigned int milliseconds)
{
    fake_clock_ms = milliseconds;
}

void fake_stock_advance_clock(unsigned int milliseconds)
{
    fake_clock_ms += milliseconds;
}

unsigned int fake_stock_clock(void)
{
    return fake_clock_ms;
}

void fake_stock_set_data(const void *data, unsigned int length)
{
    if (length > sizeof(fake_data))
        length = sizeof(fake_data);
    fake_copy(fake_data, data, length);
    fake_data_length = length;
    fake_data_offset = 0;
}

void fake_stock_set_ready(int socket, int readable, int writable,
                          int exceptional)
{
    if (socket < 0 || socket >= 64)
        return;
    fake_sockets[socket].readable = readable;
    fake_sockets[socket].writable = writable;
    fake_sockets[socket].exceptional = exceptional;
}

int fake_stock_call_count(void)
{
    return fake_call_count;
}

const struct fake_call *fake_stock_call_at(int index)
{
    if (index < 0 || index >= fake_call_count)
        return 0;
    return &fake_calls[index];
}

int fake_stock_count(enum fake_operation operation)
{
    int index;
    int count = 0;
    for (index = 0; index < fake_call_count; ++index)
        if (fake_calls[index].operation == operation)
            ++count;
    return count;
}

const struct fake_call *fake_stock_last(enum fake_operation operation)
{
    int index;
    for (index = fake_call_count - 1; index >= 0; --index)
        if (fake_calls[index].operation == operation)
            return &fake_calls[index];
    return 0;
}

static struct fake_call *fake_record(enum fake_operation operation, int socket)
{
    struct fake_call *call;
    if (fake_call_count >= FAKE_MAX_CALLS)
        return &fake_calls[FAKE_MAX_CALLS - 1];
    call = &fake_calls[fake_call_count++];
    fake_zero(call, sizeof(*call));
    call->operation = operation;
    call->socket = socket;
    return call;
}

static int fake_allocate(void)
{
    int index;
    for (index = 1; index < 64; ++index) {
        if (!fake_sockets[index].used) {
            fake_sockets[index].used = 1;
            fake_sockets[index].blocking = 1;
            return index;
        }
    }
    return -1;
}

static int fake_fail(int socket, int error)
{
    fake_global_error = error;
    if (socket >= 0 && socket < 64)
        fake_sockets[socket].last_error = error;
    return -1;
}

static unsigned int fake_copy_out(void *destination, unsigned int length,
                                  int chunk)
{
    unsigned int remaining;
    unsigned int amount;

    remaining = fake_data_length - fake_data_offset;
    amount = remaining < length ? remaining : length;
    if (chunk > 0 && (unsigned int)chunk < amount)
        amount = (unsigned int)chunk;
    fake_copy(destination, fake_data + fake_data_offset, amount);
    fake_data_offset += amount;
    return amount;
}

int x70_bsd_stock_create(int domain, int type, int protocol)
{
    struct fake_call *call = fake_record(FAKE_CREATE, -1);
    int socket;

    call->argument0 = domain;
    call->argument1 = type;
    call->length = (unsigned int)protocol;
    if (fake_create_error)
        return fake_fail(-1, fake_create_error);
    socket = fake_allocate();
    if (socket < 0)
        return fake_fail(-1, 0xe0);
    fake_sockets[socket].type = type;
    call->socket = socket;
    return socket;
}

int x70_bsd_stock_bind(int socket, const struct x70_bsd_stock_address *address,
                       unsigned int length)
{
    struct fake_call *call = fake_record(FAKE_BIND, socket);
    call->length = length;
    if (address != 0)
        call->address = *address;
    if (fake_bind_error)
        return fake_fail(socket, fake_bind_error);
    return 0;
}

int x70_bsd_stock_connect(int socket,
                          const struct x70_bsd_stock_address *address,
                          unsigned int length)
{
    struct fake_call *call = fake_record(FAKE_CONNECT, socket);
    call->length = length;
    if (address != 0)
        call->address = *address;
    if (fake_connect_error)
        return fake_fail(socket, fake_connect_error);
    if (fake_connect_in_progress &&
        socket >= 0 && socket < 64 && !fake_sockets[socket].blocking)
        return fake_fail(socket, 0xec);
    return 0;
}

int x70_bsd_stock_listen(int socket, int backlog)
{
    struct fake_call *call = fake_record(FAKE_LISTEN, socket);
    call->argument0 = backlog;
    if (fake_listen_error)
        return fake_fail(socket, fake_listen_error);
    return 0;
}

int x70_bsd_stock_accept(int socket, struct x70_bsd_stock_address *address,
                         unsigned int *length)
{
    struct fake_call *call = fake_record(FAKE_ACCEPT, socket);
    int child;

    if (fake_accept_error)
        return fake_fail(socket, fake_accept_error);
    child = fake_accept_socket;
    if (child < 0)
        child = fake_allocate();
    else if (child < 64) {
        if (fake_sockets[child].used)
            return fake_fail(socket, 0xe0);
        fake_sockets[child].used = 1;
        fake_sockets[child].blocking = 1;
        fake_sockets[child].type = 1;
    }
    if (child < 0)
        return fake_fail(socket, 0xe0);
    if (address != 0) {
        fake_zero(address, sizeof(*address));
        address->length = 16;
        address->family = 2;
        address->port = fake_peer_port;
        address->address = fake_peer_address;
        if (length != 0)
            *length = 16;
    }
    call->socket = child;
    call->argument0 = socket;
    return child;
}

int x70_bsd_stock_send(int socket, const void *buffer, unsigned int length,
                       unsigned int flags)
{
    struct fake_call *call = fake_record(FAKE_SEND, socket);
    call->length = length;
    call->flags = flags;
    (void)buffer;
    if (fake_send_block_count > 0) {
        --fake_send_block_count;
        return fake_fail(socket, 0xeb);
    }
    if (fake_send_error)
        return fake_fail(socket, fake_send_error);
    if (fake_send_count > 0 && (unsigned int)fake_send_count < length)
        return fake_send_count;
    return (int)length;
}

int x70_bsd_stock_recv(int socket, void *buffer, unsigned int length,
                       unsigned int flags)
{
    struct fake_call *call = fake_record(FAKE_RECV, socket);
    unsigned int amount;
    (void)flags;
    call->length = length;
    call->flags = flags;
    if (fake_recv_block_count > 0) {
        --fake_recv_block_count;
        return fake_fail(socket, 0xeb);
    }
    if (fake_recv_error)
        return fake_fail(socket, fake_recv_error);
    if (socket < 0 || socket >= 64 || !fake_sockets[socket].readable ||
        fake_data_offset >= fake_data_length)
        return fake_fail(socket, 0xeb);
    amount = fake_copy_out(buffer, length, fake_recv_chunk);
    if (amount == 0 && fake_data_length != 0)
        return fake_fail(socket, 0xeb);
    return (int)amount;
}

int x70_bsd_stock_sendto(int socket, const void *buffer, unsigned int length,
                         unsigned int flags,
                         const struct x70_bsd_stock_address *address,
                         unsigned int address_length)
{
    struct fake_call *call = fake_record(FAKE_SENDTO, socket);
    call->length = length;
    call->flags = flags;
    call->argument1 = (int)address_length;
    if (address != 0)
        call->address = *address;
    (void)buffer;
    if (fake_sendto_block_count > 0) {
        --fake_sendto_block_count;
        return fake_fail(socket, 0xeb);
    }
    if (fake_sendto_error)
        return fake_fail(socket, fake_sendto_error);
    if (fake_sendto_count > 0 && (unsigned int)fake_sendto_count < length)
        return fake_sendto_count;
    return (int)length;
}

int x70_bsd_stock_recvfrom(int socket, void *buffer, unsigned int length,
                           unsigned int flags,
                           struct x70_bsd_stock_address *address,
                           unsigned int *address_length)
{
    struct fake_call *call = fake_record(FAKE_RECVFROM, socket);
    unsigned int amount;
    call->length = length;
    call->flags = flags;
    if (fake_recvfrom_block_count > 0) {
        --fake_recvfrom_block_count;
        return fake_fail(socket, 0xeb);
    }
    if (address != 0) {
        fake_zero(address, sizeof(*address));
        address->length = 16;
        address->family = 2;
        address->port = fake_source_port;
        address->address = fake_source_address;
        if (address_length != 0)
            *address_length = 16;
    }
    if (fake_recvfrom_error)
        return fake_fail(socket, fake_recvfrom_error);
    if (socket < 0 || socket >= 64 || !fake_sockets[socket].readable ||
        fake_data_offset >= fake_data_length)
        return fake_fail(socket, 0xeb);
    amount = fake_copy_out(buffer, length, fake_recvfrom_chunk);
    if (amount == 0 && fake_data_length != 0)
        return fake_fail(socket, 0xeb);
    return (int)amount;
}

static int fake_bit(const unsigned int *words, int index)
{
    return (words[index >> 5] & (1u << (index & 31))) != 0;
}

int x70_bsd_stock_select(int limit, unsigned int *read_set,
                         unsigned int *write_set, unsigned int *error_set,
                         const struct x70_bsd_stock_timeval *timeout)
{
    struct fake_call *call = fake_record(FAKE_SELECT, -1);
    unsigned int timeout_ms = 0;
    int index;
    int ready = 0;

    call->argument0 = limit;
    call->has_read_set = read_set != 0;
    call->has_write_set = write_set != 0;
    call->has_error_set = error_set != 0;
    if (read_set != 0) {
        call->read_words[0] = read_set[0];
        call->read_words[1] = read_set[1];
    }
    if (write_set != 0) {
        call->write_words[0] = write_set[0];
        call->write_words[1] = write_set[1];
    }
    if (error_set != 0) {
        call->error_words[0] = error_set[0];
        call->error_words[1] = error_set[1];
    }
    if (timeout != 0)
        timeout_ms = (unsigned int)timeout->seconds * 1000u +
                     timeout->microseconds / 1000u;
    call->timeout_ms = timeout_ms;
    if (fake_select_mode == FAKE_SELECT_ERROR)
        return fake_fail(-1, fake_select_error ? fake_select_error : 0xff);
    if (fake_select_mode == FAKE_SELECT_SPURIOUS_THEN_TIMEOUT &&
        fake_select_spurious > 0) {
        --fake_select_spurious;
        fake_clock_ms += fake_select_wait_ms;
        if (read_set != 0) {
            for (index = 0; index < limit && index < 64; ++index) {
                if (fake_bit(read_set, index)) {
                    read_set[index >> 5] &= ~(1u << (index & 31));
                    read_set[index >> 5] |= 1u << (index & 31);
                    return 1;
                }
            }
        }
        return 0;
    }
    if (fake_select_mode == FAKE_SELECT_TIMEOUT ||
        fake_select_mode == FAKE_SELECT_SPURIOUS_THEN_TIMEOUT) {
        fake_clock_ms += timeout_ms;
        if (read_set != 0)
            read_set[0] = read_set[1] = 0;
        if (write_set != 0)
            write_set[0] = write_set[1] = 0;
        if (error_set != 0)
            error_set[0] = error_set[1] = 0;
        return 0;
    }
    fake_clock_ms += fake_select_wait_ms;
    for (index = 0; index < limit && index < 64; ++index) {
        if (read_set != 0 && fake_bit(read_set, index)) {
            if (fake_sockets[index].readable) {
                ++ready;
            } else {
                read_set[index >> 5] &= ~(1u << (index & 31));
            }
        }
        if (write_set != 0 && fake_bit(write_set, index)) {
            if (fake_sockets[index].writable) {
                ++ready;
            } else {
                write_set[index >> 5] &= ~(1u << (index & 31));
            }
        }
        if (error_set != 0 && fake_bit(error_set, index)) {
            if (fake_sockets[index].exceptional) {
                ++ready;
            } else {
                error_set[index >> 5] &= ~(1u << (index & 31));
            }
        }
    }
    return ready;
}

int x70_bsd_stock_close(int socket)
{
    fake_record(FAKE_CLOSE, socket);
    if (fake_close_error)
        return fake_fail(socket, fake_close_error);
    if (socket < 0 || socket >= 64 || !fake_sockets[socket].used)
        return fake_fail(socket, 0xd1);
    fake_sockets[socket].used = 0;
    return 0;
}

int x70_bsd_stock_set_option(int socket, int level, int option,
                             const void *value, unsigned int length)
{
    struct fake_call *call = fake_record(FAKE_SET_OPTION, socket);
    call->argument0 = level;
    call->argument1 = option;
    call->length = length;
    if (value != 0)
        fake_copy(&call->read_words[0], value,
                  length < 4 ? length : 4);
    if (fake_set_option_error)
        return fake_fail(socket, fake_set_option_error);
    return 0;
}

int x70_bsd_stock_peer_address(int socket,
                               struct x70_bsd_stock_address *address)
{
    fake_record(FAKE_PEER, socket);
    if (fake_peer_error)
        return fake_fail(socket, fake_peer_error);
    fake_zero(address, sizeof(*address));
    address->length = 16;
    address->family = 2;
    address->port = fake_peer_port;
    address->address = fake_peer_address;
    return 0;
}

int x70_bsd_stock_local_address(int socket,
                                struct x70_bsd_stock_address *address)
{
    fake_record(FAKE_LOCAL, socket);
    if (fake_local_error)
        return fake_fail(socket, fake_local_error);
    fake_zero(address, sizeof(*address));
    address->length = 16;
    address->family = 2;
    address->port = fake_local_port;
    address->address = fake_local_address;
    return 0;
}

int x70_bsd_stock_error(int socket)
{
    if (socket < 0 || socket >= 64)
        return fake_global_error;
    return fake_sockets[socket].last_error;
}

int x70_bsd_stock_wait_mode(int socket, int mode)
{
    struct fake_call *call = fake_record(FAKE_WAIT_MODE, socket);
    call->argument0 = mode;
    if (fake_wait_mode_error)
        return fake_fail(socket, fake_wait_mode_error);
    if (socket < 0 || socket >= 64 || !fake_sockets[socket].used)
        return fake_fail(socket, 0xd1);
    fake_sockets[socket].blocking = mode == 1;
    return 0;
}

unsigned int x70_bsd_stock_milliseconds(void)
{
    return fake_clock_ms;
}
