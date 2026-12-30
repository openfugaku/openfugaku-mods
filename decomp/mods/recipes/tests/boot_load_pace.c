/* The boot pump the body under test links (its wiring's cardio/pace source), with its SD
 * card job event reachable by the check. BODY_PACED is set by
 * test_boot_load.py from that selection. */
#ifdef BODY_PACED
#include "../../lib/cardio/pace/pace.c"
int host_pace_done(void)
{ return FM_cardioPaceStatus.state == FM_CARDIO_PACE_STOPPED && FM_cardioPaceStatus.reason == FM_CARDIO_PACE_DONE; }
void host_pace_start(void) { pace_init(); }
/* The event is a direct call here. */
int FM_CardioPace_register(struct FM_CardioPacer *pacer) { return add_pacer(pacer); }
void host_pace_job_completed(const struct FM_CardJobCompleted *event) { on_job_completed(event); }
#else
#include "../../lib/cardio/include/fm_cardio_events.h"
#include "../../lib/cardio/include/fm_cardio_pace.h"
int FM_CardioPace_register(struct FM_CardioPacer *pacer) { (void)pacer; return 0; }
int host_pace_done(void) { return 1; }
void host_pace_start(void) {}
void host_pace_job_completed(const struct FM_CardJobCompleted *event) { (void)event; }
#endif
