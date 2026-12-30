#ifndef X70_BSD_FAKE_STOCK_H
#define X70_BSD_FAKE_STOCK_H

#include "x70_bsd_stock.h"

#define FAKE_MAX_CALLS 512

enum fake_operation {
    FAKE_CREATE,
    FAKE_BIND,
    FAKE_CONNECT,
    FAKE_LISTEN,
    FAKE_ACCEPT,
    FAKE_SEND,
    FAKE_RECV,
    FAKE_SENDTO,
    FAKE_RECVFROM,
    FAKE_SELECT,
    FAKE_CLOSE,
    FAKE_SET_OPTION,
    FAKE_PEER,
    FAKE_LOCAL,
    FAKE_WAIT_MODE
};

enum fake_select_mode {
    FAKE_SELECT_READY,
    FAKE_SELECT_TIMEOUT,
    FAKE_SELECT_SPURIOUS_THEN_TIMEOUT,
    FAKE_SELECT_ERROR
};

struct fake_call {
    enum fake_operation operation;
    int socket;
    int argument0;
    int argument1;
    unsigned int flags;
    unsigned int length;
    unsigned int timeout_ms;
    struct x70_bsd_stock_address address;
    unsigned int read_words[2];
    unsigned int write_words[2];
    unsigned int error_words[2];
    int has_read_set;
    int has_write_set;
    int has_error_set;
};

extern int fake_create_error;
extern int fake_bind_error;
extern int fake_connect_error;
extern int fake_connect_in_progress;
extern int fake_listen_error;
extern int fake_accept_error;
extern int fake_accept_socket;
extern int fake_send_error;
extern int fake_send_count;
extern int fake_send_block_count;
extern int fake_recv_error;
extern int fake_recv_block_count;
extern int fake_recv_chunk;
extern int fake_sendto_error;
extern int fake_sendto_count;
extern int fake_sendto_block_count;
extern int fake_recvfrom_error;
extern int fake_recvfrom_block_count;
extern int fake_recvfrom_chunk;
extern int fake_select_mode;
extern unsigned int fake_select_wait_ms;
extern int fake_select_spurious;
extern int fake_select_error;
extern int fake_close_error;
extern int fake_set_option_error;
extern int fake_peer_error;
extern int fake_local_error;
extern int fake_wait_mode_error;
extern unsigned short fake_peer_port;
extern unsigned int fake_peer_address;
extern unsigned short fake_local_port;
extern unsigned int fake_local_address;
extern unsigned short fake_source_port;
extern unsigned int fake_source_address;

void fake_stock_reset(void);
void fake_stock_set_clock(unsigned int milliseconds);
void fake_stock_advance_clock(unsigned int milliseconds);
unsigned int fake_stock_clock(void);
void fake_stock_set_data(const void *data, unsigned int length);
void fake_stock_set_ready(int socket, int readable, int writable, int exceptional);
int fake_stock_call_count(void);
const struct fake_call *fake_stock_call_at(int index);
const struct fake_call *fake_stock_last(enum fake_operation operation);
int fake_stock_count(enum fake_operation operation);

#endif
