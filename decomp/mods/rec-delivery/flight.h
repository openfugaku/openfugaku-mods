#ifndef FM_REC_FLIGHT_H
#define FM_REC_FLIGHT_H
#include "fm_link_trace.h"

enum FM_RecStage {
    FM_STAGE_PAIRING = 1, FM_STAGE_WIFI_START, FM_STAGE_WIFI_JOIN, FM_STAGE_LIST,
    FM_STAGE_READ, FM_STAGE_SOCKET, FM_STAGE_OPTIONS, FM_STAGE_CONNECT,
    FM_STAGE_AUTH, FM_STAGE_OFFER, FM_STAGE_PAYLOAD, FM_STAGE_RECEIPT
};
enum FM_RecOp {
    FM_OP_NONE, FM_OP_SEND, FM_OP_BLOCKED, FM_OP_PACED, FM_OP_RECEIVE, FM_OP_CONNECT
};

/* Immutable after publication. Every transport counter is per attempt.
 * Interface counters are deltas from join, or from the next queued offer. */
struct FM_RecSample {
    unsigned attempt, run;
    unsigned char stage, op, failure, canceled;
    unsigned short depth, options;
    unsigned elapsed_ms, stage_ms, expected, completed;
    unsigned reads, read_ms, overlap, max_read_ms, send_calls, short_writes, send_ms;
    unsigned accepted, blocked, blocked_ms, paced, paced_ms, max_wait_ms;
    unsigned requested, last_count, socket_error, close_error;
    unsigned join_ms, connect_ms, payload_start_ms, payload_ms, receipt_ms;
    unsigned frame_bytes, capacity, low_water, read_bytes;
    struct FM_TraceLink link;
};
struct FM_RecSlot { unsigned sequence; struct FM_RecSample sample; };
enum { FM_REC_INTERVALS = 32, FM_REC_HISTORY = 8 };
struct FM_RecFlight {
    unsigned samples, attempts;
    struct FM_RecSlot intervals[FM_REC_INTERVALS], history[FM_REC_HISTORY], last_failure;
};
extern volatile struct FM_RecFlight FM_RecFlight;
extern struct FM_RecSample FM_RecCurrent;
extern volatile unsigned FM_RecMaxRead;
void FM_RecFlight_begin(unsigned attempt, unsigned run, unsigned depth, unsigned size);
void FM_RecFlight_stage(unsigned stage);
void FM_RecFlight_sample(unsigned force);
void FM_RecFlight_joined(void);
void FM_RecFlight_descriptor(int fd);
void FM_RecFlight_end(unsigned failure, unsigned canceled);
#endif
