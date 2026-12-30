#include "fake_stock.h"
#include "socket.h"
#include "speed.h"
#include "flight.h"
#include <errno.h>

#define CHECK(test) do { if (!(test)) return __LINE__; } while (0)
volatile struct FM_RecSpeed FM_RecSpeed_config = FM_REC_DEFAULT_SPEED;
volatile struct FM_RecResult FM_RecSpeed_result;
unsigned FM_TimerClock_milliseconds(void) { return fake_stock_clock(); }

int main(void)
{
    /* Stock x70_socket_configure_listener, in call order. */
    static const unsigned options[][4] = {
        {6, 0x100, 0, 4}, {6, 1, 1, 4}, {6, 0x200, 0, 4}, {6, 0x4009, 1000, 4},
        {0xffff, 8, 1, 4}, {6, 0x80, 1, 4}, {0xffff, 0x1001, 131072, 4}, {0xffff, 0x80, 1, 8}
    };
    unsigned char address[4] = {192, 168, 4, 1}, payload[7] = {0};
    unsigned count = 0;
    FM_RecSpeed_config.ptp_options = FM_RecSpeed_config.wait_writable = 1;
    FM_RecSpeed_config.send_bytes = 131072;
    FM_RecSpeed_config.low_water = 32768;
    x70_bsd_sockets_reset();
    fake_stock_reset();
    FM_RecFlight_begin(1, 11, 0, 7);
    FM_RecFlight_joined();
    CHECK(FM_RecSocket_dial(address, 0));
    FM_RecFlight_stage(FM_STAGE_PAYLOAD);
    for (int i = 0; i < fake_stock_call_count(); ++i) {
        const struct fake_call *call = fake_stock_call_at(i);
        if (call->operation == FAKE_CONNECT) CHECK(count == 8);
        if (call->operation != FAKE_SET_OPTION) continue;
        CHECK(count < 8);
        const unsigned *opt = options[count++];
        CHECK((unsigned)call->argument0 == opt[0] && (unsigned)call->argument1 == opt[1]);
        CHECK(call->read_words[0] == opt[2] && call->length == opt[3]);
    }
    CHECK(count == 8 && FM_RecSpeed_result.low_water == 32768);
    fake_stock_set_ready(fake_stock_last(FAKE_CREATE)->socket, 0, 1, 0);
    fake_send_block_count = 1;
    fake_send_count = 3;
    CHECK(FM_RecSocket_transfer(payload, sizeof payload, 1));
    CHECK(fake_stock_count(FAKE_SEND) == 4 && fake_stock_last(FAKE_SEND)->flags == 0x80);
    CHECK(fake_stock_last(FAKE_SEND)->length == 1 && FM_RecSpeed_result.short_writes == 2);
    CHECK(fake_stock_count(FAKE_SELECT) == 5 && FM_RecSpeed_result.waits == 3);
    CHECK(fake_stock_last(FAKE_SELECT)->timeout_ms == 500);
    fake_select_mode = FAKE_SELECT_TIMEOUT;
    CHECK(!FM_RecSocket_transfer(payload, 1, 1));
    CHECK(FM_RecSpeed_result.wait_ms == 15000);
    FM_RecSocket_close();
    FM_RecFlight_end(12, 0);
    FM_RecFlight_end(12, 0);
    CHECK(FM_RecFlight.samples > FM_REC_INTERVALS && FM_RecFlight.attempts == 1);
    const volatile struct FM_RecSample *failure = &FM_RecFlight.last_failure.sample;
    CHECK(failure->stage == FM_STAGE_PAYLOAD && failure->op == FM_OP_PACED);
    CHECK(failure->blocked == 1 && failure->paced == 5 && failure->paced_ms == 15000);
    CHECK(failure->accepted == 8 && failure->socket_error == ETIMEDOUT);
    CHECK(failure->link.ack == 6 && failure->link.tx_attempts == 5 && failure->link.tx_requests == 5);

    fake_stock_reset();
    FM_RecSpeed_config = (struct FM_RecSpeed)FM_REC_DEFAULT_SPEED;
    CHECK(FM_RecSpeed_config.frame_bytes == 32768 && FM_RecSpeed_config.send_bytes == 524288);
    CHECK(FM_RecSpeed_config.low_water == 16384 && !FM_RecSpeed_config.ptp_options);
    CHECK(FM_RecSocket_dial(address, 0));
    CHECK(fake_stock_count(FAKE_SET_OPTION) == 3);
    CHECK(fake_stock_last(FAKE_SET_OPTION)->argument1 == 0x1003);
    CHECK(FM_RecSocket_transfer(payload, sizeof payload, 1));
    CHECK(fake_stock_count(FAKE_SELECT) == 0);
    FM_RecFlight_begin(2, 12, 0, 7);
    FM_RecFlight_stage(FM_STAGE_PAYLOAD);
    fake_send_block_count = 1;
    fake_select_mode = FAKE_SELECT_TIMEOUT;
    CHECK(!FM_RecSocket_transfer(payload, 1, 1));
    CHECK(FM_RecCurrent.blocked_ms == 15000 && !FM_RecCurrent.paced_ms);
    CHECK(FM_RecCurrent.op == FM_OP_BLOCKED && FM_RecCurrent.socket_error == ETIMEDOUT);
    FM_RecFlight_end(12, 0);
    for (unsigned i = 3; i <= 12; ++i) {
        FM_RecFlight_begin(i, i, 0, 7);
        FM_RecFlight_end(0, 0);
    }
    CHECK(FM_RecFlight.history[3].sequence == 12 && FM_RecFlight.last_failure.sequence == 2);
    CHECK(failure->attempt == 2 && failure->blocked_ms == 15000);
    FM_RecSocket_close();

    fake_stock_reset();
    FM_RecSpeed_config.ptp_options = 2;
    CHECK(FM_RecSocket_dial(address, 0));
    for (int i = 0; i < fake_stock_call_count(); ++i) {
        const struct fake_call *call = fake_stock_call_at(i);
        CHECK(call->operation != FAKE_SET_OPTION || call->argument1 != 0x200);
    }
    FM_RecSocket_close();
    fake_stock_reset();
    FM_RecSpeed_config.ptp_options = 1;
    fake_set_option_error = 0xf2;
    CHECK(!FM_RecSocket_dial(address, 0));
    CHECK(fake_stock_count(FAKE_CONNECT) == 0);
    FM_RecSocket_close();
    return 0;
}
