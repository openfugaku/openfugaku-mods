#ifndef FM_STILL_ENCODER_EVENTS_H
#define FM_STILL_ENCODER_EVENTS_H

#include <stdint.h>
#include "fm_event.h"

/* X-Processor 5: every call of the still JPEG encoder, the ones no pass is offered included, before
 * stock encodes. One at a time and in order, with interrupts masked: a handler only copies.
 * 64 bytes, little endian. */
struct FM_StillEncoderCalled {
    uint32_t sequence;      /* calls so far, this one included */
    uint16_t site, verdict; /* the provider's qualification: 0 for the picture the passes get */
    uint64_t context;
    uint64_t plane, second_plane;
    uint32_t bytes, width_bytes, height, stride, flags;
    uint32_t primary_selector, secondary_selector;
    uint32_t heif_output;   /* 1 when the picture is encoded as HEIF */
};
_Static_assert(sizeof(struct FM_StillEncoderCalled) == 64, "still call trace wire format");
FM_EVENT(FM_StillEncoderCalled, FM_EVENT_TASK, "the provider's trace lock, interrupts masked", 0, 0);

#endif
