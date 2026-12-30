/* Shared stock request construction for a repeated phase measurement (af-phase). */
#include <string.h>
#include "api.h"
#include "x70_af_inputs.h"
extern unsigned char hybrid[] __asm__("s54_s1_hybrid_state");
extern struct { int state; } processing __asm__("capture_processing_state");
extern void submit(void (*)(int), void (*)(int), const void *) __asm__("capture_send_event_3f25");
int x70_af_raw_at_rest(unsigned int packet[20], unsigned int output[20],
                       void (*started)(int), void (*done)(int))
{
    if (processing.state != 1) return -16;
    memcpy(packet, hybrid + 0x5dc, 0x50);
    if (!packet[19]) return -61;
    memcpy(output, (const void *)packet[19], 0x50);
    packet[13] = 0; /* target_is_valid: no focus drive */
    packet[14] = 0; /* measurement delay; no motor profile changes */
    packet[19] = (unsigned int)output;
    submit(started, done, packet);
    return 0;
}
