#include "fm_event.h"
#include "x70mod.h"
#include "fm_cardio.h"
#include "fm_cardio_pace.h"
#include "fm_cardio_events.h"
#include "fm_camera_state.h"
#include "native_state_target.h"
extern unsigned int completion_token_slots[16];
void FM_CardioPace_run(void);
/* Three fake loaders. The test owns `control` (harness memory):
 * loading[3], ticks[3], starts[3]: which are loading, ticks run, and whether
 * a tick starts a job as a loader would. */
struct control { volatile int loading[3], ticks[3], starts[3]; };
X70_SHARED static struct control *control;
X70_SHARED struct FM_CardioJob pace_fixture_job;
X70_SHARED void *volatile pace_fixture_addresses[] = {
    (void *)FUJIMOD_NATIVE_MODE_ADDRESS, (void *)completion_token_slots,
    (void *)FM_CardioPace_run, (void *)FM_CardioPace_register, (void *)FM_Cardio_stockBusy,
};
void pace_fixture_bind(struct control *c) { control = c; }
/* Stock and library words the harness may not write directly. */
void pace_fixture_poke(volatile unsigned int *address, unsigned int value) { *address = value; }
void pace_fixture_poke_byte(volatile unsigned char *address, unsigned int value) { *address = (unsigned char)value; }
void pace_fixture_active(int active) { FM_cardioActive = active ? &pace_fixture_job : 0; }
void pace_fixture_publishing(int value) { FM_cardioPublishing = value; }
void pace_fixture_job_completed(void)
{
    struct FM_CardJobCompleted event = {&pace_fixture_job, FM_CARDIO_DONE, 0, pace_fixture_job.generation};
    FM_CardJobCompleted_emit(&event);
}
void pace_fixture_mode_changed(void) { FM_CameraStateChanged_emit(); }
static void tick(int i)
{
    control->ticks[i]++;
    if (control->starts[i]) {
        FM_cardioActive = &pace_fixture_job;
        FM_cardioJobs++;
    }
}
static int loading0(void) { return control->loading[0]; }
static int loading1(void) { return control->loading[1]; }
static int loading2(void) { return control->loading[2]; }
static void tick0(void) { tick(0); }
static void tick1(void) { tick(1); }
static void tick2(void) { tick(2); }
X70_SHARED struct FM_CardioPacer pace_fixture_pacers[3] = {
    {loading0, tick0, 0, 0}, {loading1, tick1, 1, 0}, {loading2, tick2, 2, 0},
};
X70_SHARED void *volatile pace_fixture_exports[] = {
    pace_fixture_pacers,
    (void *)pace_fixture_bind, (void *)pace_fixture_poke, (void *)pace_fixture_poke_byte,
    (void *)pace_fixture_active, (void *)pace_fixture_publishing,
    (void *)pace_fixture_job_completed, (void *)pace_fixture_mode_changed,
    (void *)pace_fixture_pacers,
};
static void initialize(void) { (void)pace_fixture_addresses[0]; (void)pace_fixture_exports[0]; }
FM_ON(FM_BootSettings, initialize);
