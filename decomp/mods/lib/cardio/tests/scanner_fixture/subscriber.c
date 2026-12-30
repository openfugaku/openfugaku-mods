/* What a FM_CardChanged subscriber reads, and what medium.c is told. */
#include "fm_event.h"
#include "../../include/fm_cardio_events.h"
#include "../../exr2/medium/medium.h"

unsigned int test_changes, test_removals, test_closes, test_mounts, test_undecided;
FM_CardState test_seen;
FM_NOTICE_EVENT_DEFINE(FM_CardChanged);

static void changed(void)
{
    test_changes++;
    test_seen = FM_cardState();
}
FM_ON(FM_CardChanged, changed);

void FM_CardioMedium_removed(void)
{
    test_removals++;
}
void FM_CardioMedium_closed(void) { test_closes++; }
void FM_CardioMedium_opening(void) { test_closes++; }
bool FM_CardioMedium_mounted(void) { return ++test_mounts && !test_undecided; }
bool FM_CardioMedium_decided(void) { return !test_undecided; }
int FM_CardioExr2_isSdCard(int device) { return device != -1; }
int FM_Cardio_streamOpen(const struct FM_CardioJob *job) { (void)job; return 0; }     /* stock_busy.c; no file of ours */

/* Stock's key event receiver; the test records its calls. */
int test_key_event(void *packet)
{
    (void)packet;
    return 0;
}
