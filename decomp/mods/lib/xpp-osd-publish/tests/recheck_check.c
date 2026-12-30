/* A frame that stock's pass painted must reach the display report, however the pass ended: which rechecks of
 * gl.c's acknowledge ask stock for another pass. */
#include <assert.h>
#include "xp4_internal.h"

extern volatile unsigned int xpp_osd_publish_recheck_counts_record[2];

/* gl.c rechecks once per wake: 1 when stock is asked for a new pass. */
static int asks(unsigned int sequence) { return !xpp_osd_publish_recheck_answered(sequence); }

int main(void)
{
    unsigned int sequence, wake;

    /* The usual frame: the painter's recheck waits for the end of the pass, which finds the frame reported. */
    for (sequence = 1; sequence < 4; ++sequence) {
        assert(!asks(sequence));
        xpp_osd_publish_recheck_pass_over(sequence);
    }
    assert(xpp_osd_publish_recheck_counts_record[0] == 3 && !xpp_osd_publish_recheck_counts_record[1]);

    /* The pass ends before the report (stock waits 100 ms): the wake's recheck is the last one, so it asks. */
    assert(!asks(4));
    xpp_osd_publish_recheck_pass_over(4);
    assert(asks(4));
    assert(asks(4));                    /* and so does every later one of this frame */

    /* The pass is over before the painter's own recheck ran on the UI task: that one asks. */
    xpp_osd_publish_recheck_pass_over(5);
    assert(asks(5));

    /* A pass still running for the next frame answers again, two rechecks at most. */
    for (wake = 0; wake < 2; ++wake) assert(!asks(6));
    assert(asks(6));
    return 0;
}
