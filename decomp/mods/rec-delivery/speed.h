#ifndef FM_REC_SPEED_H
#define FM_REC_SPEED_H
#include "fm_rec_priority.h"

/* USB mailbox words. Apply one whole configuration while the worker is idle. */
struct FM_RecSpeed {
    unsigned read_bytes, frame_bytes, buffers, send_bytes, low_water, nodelay, streaming;
    unsigned ptp_options, wait_writable;
    struct FM_RecPriorities priorities;
};
#define FM_REC_DEFAULT_SPEED {524288, 32768, 2, 524288, 16384, 1, 1, 0, 0, {{0}}}

/* The idle command uses the first six tuning words, without changing
 * the saved speed profile. Probe counts exclude the initial handshake. */
#define FM_REC_IDLE_TEST (~1u)
struct FM_RecIdle {
    unsigned run, seconds, heartbeat, wait_ms, power, hold;
    unsigned elapsed_ms, waits, probes, replies, last_rtt_ms, link;
};
extern volatile struct FM_RecIdle FM_RecIdle_result;
int FM_RecDelivery_idleTest(const struct FM_RecIdle *trial, unsigned sample_seconds);

enum FM_RecRun { FM_RUN_NONE, FM_RUN_PENDING, FM_RUN_SENDING, FM_RUN_DONE, FM_RUN_FAILED, FM_RUN_CANCELED };
struct FM_RecResult {
    unsigned sequence, status, run, phase, error, bytes, elapsed_ms;
    unsigned reads, read_ms, overlap_reads, send_calls, short_writes, send_ms, max_send_ms;
    unsigned actual_read_bytes, actual_buffers, leased, send_capacity, low_water;
    unsigned waits, wait_ms;
    unsigned priority[FM_REC_TASKS]; /* little-endian bytes: ID, before, applied, restored */
};
extern volatile struct FM_RecSpeed FM_RecSpeed_config;
extern volatile struct FM_RecResult FM_RecSpeed_result;

int FM_RecDelivery_configure(const struct FM_RecSpeed *speed, unsigned sequence, unsigned bytes);

#endif
