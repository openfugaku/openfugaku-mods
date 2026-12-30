#include "fm_hook.h"

/* X-Processor 4: stock posts UPDATE_REC (UI event 0x8043, a new state of the shooting part) to the `ui` queue one at a
 * time. The poster counts it sent (ui_update_rec_sent) before it sends it and drops every later one while sent !=
 * received (ui_update_rec_received, counted when the `ui` task takes it); the forwarder of the USB task's queue counts
 * the same way. A send refused because the `ui` queue has no free message block is never uncounted, so from then on
 * every UPDATE_REC is dropped until the next start. On the X-T3 the camera then stood still, with keys and power switch
 * dead until the battery was pulled (camera, 2026-12-16: a long piece of Fujimod's work on the `ui` task while a lens
 * zoom flooded the queue at a start). On the X-S10 the updates, 12 to 60 a second, stop in the same way and the keys go
 * on (emulator).
 *
 * A refused UPDATE_REC is uncounted here. That update is lost, as in stock; the next one carries the newer state.
 *
 * The two sends and the count are target facts: ui_update_rec_post_call, _forward_call, _sent. A body
 * whose target names them lists this file (mod.json, xp4.target_sources). */
enum { UPDATE_REC = 0x8043, UI_QUEUE = 1 };

struct dispatch_header { unsigned short id; unsigned char sender, queue; unsigned int size; const unsigned int *payload; };
extern int dispatch_send_message(int queue, const struct dispatch_header *header);
extern volatile unsigned int ui_update_rec_sent;
extern const char ui_update_rec_post_call[], ui_update_rec_forward_call[];      /* one bl dispatch_send_message each */

static int update_rec_send(int queue, const struct dispatch_header *header)
{
    const int result = dispatch_send_message(queue, header);
    if (result && queue == UI_QUEUE && header->payload && header->payload[0] == UPDATE_REC)
        (void)__sync_fetch_and_sub(&ui_update_rec_sent, 1u);
    return result;
}
FM_HOOK_BL(ui_update_rec_post_call, update_rec_send);
FM_HOOK_BL(ui_update_rec_forward_call, update_rec_send);
