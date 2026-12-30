/* Redraw requests of gl.c's acknowledge for a frame that is painted and not yet reported as shown.
 *
 * While stock's VGLIB pass that painted the frame runs, the wake at its end (output_hook_common.c)
 * answers them, so the first SUPPRESS_LIMIT per sequence ask stock for nothing. After that wake no
 * other comes. Stock ends a pass also when the display has not reported the frame within 100 ms, and
 * the last recheck, made by the wake itself, must then ask for a new pass: swallowed, it left the
 * page on that frame until stock drew something of its own (X-S10 3.11 emulator: the menu opened for
 * the first time with the eye at the viewfinder took every key and showed its first frame). */
#include "xp4_internal.h"

#define SUPPRESS_LIMIT 2u

/* Suppressed, forwarded. */
volatile unsigned int xpp_osd_publish_recheck_counts_record[2];
static unsigned int recheck_suppressed, recheck_sequence;
/* The latest sequence whose pass is over. */
static unsigned int passed_sequence;

void xpp_osd_publish_recheck_pass_over(unsigned int copied_sequence)
{
    __atomic_store_n(&passed_sequence, copied_sequence, __ATOMIC_RELEASE);
}

int xpp_osd_publish_recheck_answered(unsigned int sequence)
{
    if (recheck_sequence != sequence) {
        recheck_sequence = sequence;
        recheck_suppressed = 0;
    }
    if (__atomic_load_n(&passed_sequence, __ATOMIC_ACQUIRE) == sequence ||
        recheck_suppressed >= SUPPRESS_LIMIT) {
        ++xpp_osd_publish_recheck_counts_record[1];
        return 0;
    }
    ++recheck_suppressed;
    ++xpp_osd_publish_recheck_counts_record[0];
    return 1;
}
