#include "flight.h"
#include "speed.h"
#include "x70_timer_clock.h"
#include <string.h>

/* One writer, the network worker. The USB reader checks the sequence
 * on each side of a read so a ring wrap cannot splice two transfers. */
struct FM_RecSample FM_RecCurrent;
volatile unsigned FM_RecMaxRead;
_Static_assert(sizeof(struct FM_RecSlot) == 256, "one USB read per sample");
static unsigned active, started, stage_start, sampled, joined;
static int descriptor;
static struct FM_TraceLink baseline;

static unsigned duration(unsigned now, unsigned then)
{
    unsigned ms = now - then;
    return (int)ms < 0 ? 0 : ms;
}

static void publish(volatile struct FM_RecSlot *slot, unsigned sequence)
{
    slot->sequence = 0;
    __sync_synchronize();
    slot->sample = FM_RecCurrent;
    __sync_synchronize();
    slot->sequence = sequence;
    __sync_synchronize();
}

void FM_RecFlight_sample(unsigned force)
{
    if (!active) return;
    unsigned now = FM_TimerClock_milliseconds();
    if (!force && duration(now, sampled) < 500) return;
    sampled = now;
    struct FM_RecSample *s = &FM_RecCurrent;
    s->elapsed_ms = duration(now, started);
    s->stage_ms = duration(now, stage_start);
    if (s->stage == FM_STAGE_RECEIPT) s->completed = s->expected;
    else s->completed = FM_RecSpeed_result.bytes;
    s->max_read_ms = FM_RecMaxRead;
    s->read_bytes = FM_RecSpeed_result.actual_read_bytes;
    s->options = (s->options & 31) | (FM_RecSpeed_result.actual_buffers << 5) |
                 (FM_RecSpeed_result.leased << 8);
    s->reads = FM_RecSpeed_result.reads;
    s->read_ms = FM_RecSpeed_result.read_ms;
    s->overlap = FM_RecSpeed_result.overlap_reads;
    s->send_calls = FM_RecSpeed_result.send_calls;
    s->short_writes = FM_RecSpeed_result.short_writes;
    s->send_ms = FM_RecSpeed_result.send_ms;
    if (joined && s->stage == FM_STAGE_PAYLOAD) s->payload_ms = s->stage_ms;
    if (joined && s->stage == FM_STAGE_RECEIPT) s->receipt_ms = s->stage_ms;
    if (s->stage == FM_STAGE_CONNECT) s->connect_ms = s->stage_ms;
    if (s->stage == FM_STAGE_WIFI_JOIN) s->join_ms = s->stage_ms;
    if (joined) {
        FM_Trace_link(descriptor, &s->link);
        s->link.batches -= baseline.batches;
        s->link.packets -= baseline.packets;
        s->link.batch_bytes -= baseline.batch_bytes;
        s->link.timeouts -= baseline.timeouts;
        if ((s->link.valid & baseline.valid) & 2) {
            s->link.tx_requests -= baseline.tx_requests;
            s->link.tx_bytes -= baseline.tx_bytes;
        } else s->link.valid &= ~2u;
        s->link.rx_exhausted -= baseline.rx_exhausted;
        s->link.rx_received -= baseline.rx_received;
        s->link.rx_dropped -= baseline.rx_dropped;
        s->link.tx_attempts -= baseline.tx_attempts;
        s->link.tx_delayed -= baseline.tx_delayed;
    }
    unsigned n = FM_RecFlight.samples;
    publish(&FM_RecFlight.intervals[n % FM_REC_INTERVALS], n + 1);
    FM_RecFlight.samples = n + 1;
}

void FM_RecFlight_stage(unsigned stage)
{
    if (!active || stage == FM_RecCurrent.stage) return;
    unsigned now = FM_TimerClock_milliseconds();
    if (FM_RecCurrent.stage == FM_STAGE_PAYLOAD) FM_RecCurrent.payload_ms = duration(now, stage_start);
    if (FM_RecCurrent.stage == FM_STAGE_CONNECT) FM_RecCurrent.connect_ms = duration(now, stage_start);
    FM_RecCurrent.stage = stage;
    if (stage == FM_STAGE_PAYLOAD) FM_RecCurrent.payload_start_ms = duration(now, started);
    stage_start = now;
    FM_RecFlight_sample(1);
}

void FM_RecFlight_begin(unsigned attempt, unsigned run, unsigned depth, unsigned size)
{
    memset(&FM_RecCurrent, 0, sizeof FM_RecCurrent);
    FM_RecMaxRead = 0;
    FM_RecCurrent.attempt = attempt;
    FM_RecCurrent.run = run;
    FM_RecCurrent.depth = depth;
    FM_RecCurrent.expected = size;
    FM_RecCurrent.frame_bytes = FM_RecSpeed_config.frame_bytes;
    FM_RecCurrent.capacity = FM_RecSpeed_config.send_bytes;
    FM_RecCurrent.low_water = FM_RecSpeed_config.low_water;
    FM_RecCurrent.options = FM_RecSpeed_config.ptp_options | FM_RecSpeed_config.wait_writable << 2 |
                            FM_RecSpeed_config.streaming << 3 | FM_RecSpeed_config.nodelay << 4;
    started = FM_TimerClock_milliseconds();
    descriptor = -1;
    joined = 0;
    active = 1;
    FM_RecFlight_stage(FM_STAGE_PAIRING);
}

void FM_RecFlight_joined(void)
{
    if (FM_RecCurrent.stage == FM_STAGE_WIFI_JOIN)
        FM_RecCurrent.join_ms = duration(FM_TimerClock_milliseconds(), stage_start);
    FM_Trace_link(-1, &baseline);
    joined = 1;
    FM_RecFlight_stage(FM_STAGE_LIST);
}

void FM_RecFlight_descriptor(int fd)
{
    descriptor = fd;
    if (fd < 0) joined = 0; /* Preserve the last live read across socket destruction. */
}

void FM_RecFlight_end(unsigned failure, unsigned canceled)
{
    if (!active) return;
    FM_RecCurrent.failure = failure;
    FM_RecCurrent.canceled = canceled;
    FM_RecFlight_sample(1);
    unsigned n = FM_RecFlight.attempts;
    publish(&FM_RecFlight.history[n % FM_REC_HISTORY], n + 1);
    if (failure) publish(&FM_RecFlight.last_failure, n + 1);
    FM_RecFlight.attempts = n + 1;
    active = 0;
}
