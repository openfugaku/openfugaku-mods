#ifndef FM_SETTINGS_SCHEDULE_H
#define FM_SETTINGS_SCHEDULE_H

/* The scheduler backend owns the one work item or timer that runs this pass. */
int x70_settings_schedule(void);
void x70_settings_run(void);
int x70_settings_pending(void);
/* After each run while stock waits to close the SD card (fm_sd_card_hold.h): 1 while a save may
 * still end. One that cannot start fails instead. */
int x70_settings_closing(void);
/* The usual delay between runs in ms, or 0 while settings are not running. */
unsigned int x70_settings_period(void);
/* A run could not be scheduled. */
void x70_settings_schedule_failed(int status);
/* Set by the scheduler backend's lifetime drain: no further card job is issued. */
extern volatile int x70_settings_draining;
/* A document's card job (or replace sequence) is between its first request and its result. */
int x70_settings_inflight(void);

/* A completion advances only documents already doing I/O. It does not
 * consume a retry delay or start a newly requested save. */
struct FM_CardioJob;
int FM_NativeSettingsOwnsJob(const struct FM_CardioJob *job);
void FM_NativeSettingsContinue(void);

#ifdef SETTINGS_BORROWED_MEMORY
#include <stdbool.h>
/* json.c: keep the token workspace between document helpers, or give it back. False when the heap
 * has none or a helper is using it: ask again on the next run. */
bool x70_json_keepWorkspace(bool keep);
#endif

#ifdef X70_SETTINGS_HOST
unsigned int x70_settings_host_schedules(void);
void x70_settings_host_reset_schedules(void);
int x70_settings_host_pending(void);
void x70_settings_host_run(void);
#endif

#endif

