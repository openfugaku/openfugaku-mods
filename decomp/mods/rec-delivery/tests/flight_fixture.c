#include "flight.h"

volatile struct FM_RecFlight FM_RecFlight;

void FM_Trace_link(int fd, struct FM_TraceLink *s)
{
    s->valid = fd >= 0 ? 3 : 2;
    s->tx_attempts = fd >= 0 ? 30 : 25;
    s->tx_requests = fd >= 0 ? 20 : 15;
    s->ack = fd >= 0 ? 6 : 0;
}
