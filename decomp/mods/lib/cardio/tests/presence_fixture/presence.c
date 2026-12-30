#include "x70mod.h"
#include "fm_event.h"
#include "fm_cardio_events.h"

X70_SHARED volatile FM_CardState test_states[32];
X70_SHARED volatile unsigned int test_count;
X70_SHARED struct FM_CardioJob test_job;
X70_SHARED char test_buffer[256];
X70_SHARED volatile unsigned int test_epoch;
X70_SHARED volatile FM_CardState test_snapshot;

static void changed(void)
{
    unsigned int i = test_count;
    if (i < 32) test_states[i] = FM_cardState();
    test_count = i + 1;
}
FM_ON(FM_CardChanged, changed);

static int read_file(void)
{
    return FM_Cardio_read(&test_job, "FUJIMOD", "TEST.TXT", test_buffer, sizeof(test_buffer));
}
static int sample_epoch(void)
{
    test_epoch = FM_Cardio_mediaEpoch();
    return test_epoch;
}
static int sample_state(void)
{
    test_snapshot = FM_cardState();
    return 0;
}
X70_SHARED void *volatile test_entries[] = { (void *)read_file, (void *)sample_epoch, (void *)sample_state };
static void initialize(void) { (void)test_entries[0]; }
FM_ON(FM_BootSettings, initialize);
