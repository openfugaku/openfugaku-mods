#ifndef FM_LINK_TRACE_H
#define FM_LINK_TRACE_H

/* Passive counters only. No requests to the radio from a timing probe. */
struct FM_TraceLink {
    unsigned batches, packets, batch_bytes, timeouts;
    unsigned valid, channel, peer, signal, credit_limits;
    unsigned rx_exhausted, rx_received, rx_dropped, tx_attempts, tx_delayed;
    unsigned ack, outstanding, queued, window, congestion, recovery, rtt, rto;
    unsigned transport, segment, tx_requests, tx_bytes, credits, signal_tick, rate_tick;
};
void FM_Trace_link(int fd, struct FM_TraceLink *sample);
#endif
