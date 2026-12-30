#include "../../../../include/fm_link_trace.h"
#include "connectivity/netstack/network_state.h"
#include "connectivity/wifi/service_state.h"
#include "connectivity/wifi/channel_ht_state.h"
#include <string.h>
#include "fm_hook.h"
#include "connectivity/wifi/transmit_batch_state.h"

/* Single stock writer per counter. Snapshot differences while the station
 * is owned, without holding either the driver or the transport gate. */
static volatile unsigned batches, packets, batch_bytes, timeouts;
extern int overlay_object_transmit_packet_chain(OverlayObject *, TransmitPacket *);
extern int overlay_object_transmit_batch(OverlayObject *, unsigned, TransmitPacketList *);
extern int overlay_transfer_write_buffer(int, unsigned, unsigned, const void *, unsigned short);
extern void netx_transport_retry_expired(struct NetworkTimerState *, struct NetworkTransportState *);
extern int dispatch_network_transport_event(struct NetworkTransportState *, void *, int);

static int batch(OverlayObject *owner, unsigned port, TransmitPacketList *list)
{
    packets += list->count;
    return overlay_object_transmit_batch(owner, port, list);
}
FM_HOOK_CALL(overlay_object_transmit_packet_chain, overlay_object_transmit_batch, 1, batch);
FM_HOOK_CALL(overlay_object_transmit_packet_chain, overlay_object_transmit_batch, 2, batch);

static int submit(int handle, unsigned address, unsigned bytes, const void *data, unsigned short capacity)
{
    ++batches;
    batch_bytes += bytes;
    return overlay_transfer_write_buffer(handle, address, bytes, data, capacity);
}
FM_HOOK_CALL(overlay_object_transmit_batch, overlay_transfer_write_buffer, 1, submit);

static int timeout(struct NetworkTransportState *state, void *packet, int event)
{
    ++timeouts;
    return dispatch_network_transport_event(state, packet, event);
}
FM_HOOK_CALL(netx_transport_retry_expired, dispatch_network_transport_event, 1, timeout);


extern volatile unsigned netx_runtime_statistics[14];
extern struct NetworkSocketState *acquire_network_socket_handle(unsigned);
extern int complete_network_socket_operation(struct NetworkSocketState *, unsigned, int, int);

_Static_assert(__builtin_offsetof(struct NetworkTransportState, reserved_130) == 0x130, "ACK counter");
_Static_assert(__builtin_offsetof(struct NetworkTransportState, connection_phase) == 0x346, "TCP layout");
_Static_assert(__builtin_offsetof(OverlayObject, handle) == 0x41f0, "service backlink");
_Static_assert(__builtin_offsetof(OverlayService, owner) == 0x2918, "service owner");

/* Never hold the socket gate across another stock operation. The byte
 * counter is advanced by netx_consume_transport_output (01eee1c8). */
static void transport(int fd, struct FM_TraceLink *s)
{
    struct NetworkSocketState *socket = acquire_network_socket_handle(fd);
    if (!socket) return;
    if (socket->protocol == 6) {
        const struct NetworkTransportState *tcp = (const void *)socket;
        s->valid |= 1;
        memcpy(&s->ack, tcp->reserved_130, sizeof s->ack);
        s->outstanding = tcp->upper_sequence - tcp->send_sequence;
        s->queued = tcp->queued_length;
        s->window = tcp->peer_window;
        s->congestion = tcp->congestion_window;
        s->recovery = (tcp->retry_mode & 255u) | tcp->duplicate_ack_count << 8 |
                      (unsigned)tcp->flags << 16;
        s->rtt = tcp->rtt_sum >> 3;
        s->rto = tcp->rto;
        s->transport = tcp->connection_phase | tcp->peer_window_shift << 8 |
                       (unsigned)tcp->retry_flags << 16;
        s->segment = tcp->maximum_segment;
    }
    complete_network_socket_operation(socket, fd, 0, 0);
}

/* Read only while delivery owns a joined station. No command submission,
 * register reads, or retained pointers to the driver's dynamic objects.
 * service_submit_ready_request, overlay_object_apply_signal_sample,
 * overlay_object_add_packet_credits and channel_update_ht_elements. */
struct Submissions {
    unsigned char pad[0x2934];
    unsigned pending, links[2], ready;
    unsigned char reserved[0x4720 - 0x2944];
    unsigned count, received, bytes;
};
struct Radio {
    unsigned char pad[0x3208], available[6], limits[6], to_signal[0xdf66 - 0x3214];
    signed char signal, quality;
    unsigned short speed;
    unsigned char reserved[2];
    unsigned signal_tick;
    unsigned char signal_valid, reserved2[3];
    unsigned speed_tick;
    unsigned char speed_valid, to_channel[0x1c168 - 0xdf79];
    struct ChannelHtState channel;
};
_Static_assert(__builtin_offsetof(struct Radio, channel) == 0x1c168, "station channel");

void FM_Trace_link(int fd, struct FM_TraceLink *s)
{
    s->valid = 64;
    s->batches = batches;
    s->packets = packets;
    s->batch_bytes = batch_bytes;
    s->timeouts = timeouts;
    s->segment = 0;
    if (fd >= 0) transport(fd, s);
    s->rx_exhausted = netx_runtime_statistics[1];
    s->rx_received = netx_runtime_statistics[4];
    s->rx_dropped = netx_runtime_statistics[5];
    s->tx_attempts = netx_runtime_statistics[10];
    s->tx_delayed = netx_runtime_statistics[11];
    const volatile OverlayService *service = overlay_service.object;
    if (!service || service->state != 1 || service->current_value) return;
    const volatile OverlayObject *owner = service->owner;
    if (!owner || owner->handle != (int)service) return;
    const volatile struct Submissions *tx = (const volatile void *)service;
    const volatile struct Radio *radio = (const volatile void *)owner;
    s->valid |= 2;
    s->segment |= (tx->pending & 255) << 16 | tx->ready << 24;
    s->tx_requests = tx->count;
    s->tx_bytes = tx->bytes;
    s->credits = 0;
    s->credit_limits = 0;
    for (unsigned i = 0; i < 6; ++i) {
        s->credits |= (radio->available[i] & 31u) << (5 * i);
        s->credit_limits |= (radio->limits[i] & 31u) << (5 * i);
    }
    if (radio->signal_valid) {
        s->valid |= 4;
        s->signal = (unsigned char)radio->signal | (unsigned char)radio->quality << 8;
        s->signal_tick = radio->signal_tick;
    }
    if (radio->speed_valid && radio->speed) {
        s->valid |= 8;
        s->signal = (s->signal & 65535u) | (unsigned)radio->speed << 16;
        s->rate_tick = radio->speed_tick;
    }
    const volatile struct ChannelHtState *ch = &radio->channel;
    if (!ch->active) return;
    s->valid |= 16;
    s->channel = ch->reserved_ec | ch->operation << 8 | (ch->band & 255u) << 16 |
                 (!!(ch->flags & 16) << 24) | (!!ch->wide_channel << 25);
    const volatile struct ChannelHtCapabilities *peer = ch->capabilities;
    unsigned offset = (unsigned)peer - (unsigned)owner->value_groups;
    if ((ch->flags & 16) && offset < sizeof owner->value_groups &&
        !(offset % sizeof owner->value_groups[0]) && ((const volatile unsigned char *)peer)[9]) {
        s->valid |= 32;
        s->peer = peer->mcs | peer->flags << 8 | (unsigned)peer->ampdu << 24;
    }
}
