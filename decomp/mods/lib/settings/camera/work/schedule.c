#define FM_SETTINGS_PART
#include "fm_work.h"
#include "../../include/target/fm_settings_schedule.h"
#include "../../include/x70_settings.h"
#include "fm_event.h"
#include "fm_cardio_events.h"
#include "fm_camera_state.h"
#include "fm_sd_card_hold.h"

#ifdef X70_SETTINGS_HOST
static X70_SHARED volatile unsigned int host_pending;
static void settings_work_run(void)
{
    x70_settings_run();
    if (FM_SdCardHold_active()) (void)x70_settings_closing();
    if (x70_settings_pending()) host_pending = 1;
}
#else
static const FM_Work settings_work;
/* The changes not yet saved when stock is about to close the SD card. */
static struct FM_SdCardTicket closing_ticket;
#define CLOSING_TICK_MS 10
static void settings_work_run(void)
{
    x70_settings_run();
    const int saving = FM_SdCardHold_active() ? x70_settings_closing() : FM_NativeSettingsSavePending();
    if (closing_ticket.open && !saving) FM_SdCardTicket_close(&closing_ticket);
    if (x70_settings_pending())
        (void)FM_Work_scheduleAfter(&settings_work, saving && FM_SdCardHold_active() ? CLOSING_TICK_MS :
                                    x70_settings_period());
}
#endif

#ifdef X70_SETTINGS_HOST
/* The host harness owns time and schedules one run per pump tick. */
static unsigned int schedule_count;
int x70_settings_schedule(void)
{
    if (!x70_settings_period()) return 0;
    ++schedule_count;
    if (host_pending) return 0;
    host_pending = 1;
    return 1;
}
unsigned int x70_settings_host_schedules(void) { return schedule_count; }
void x70_settings_host_reset_schedules(void) { schedule_count = 0; }
int x70_settings_host_pending(void) { return host_pending != 0; }
void x70_settings_host_run(void)
{
    if (!host_pending) return;
    host_pending = 0;
    settings_work_run();
}
#else
FM_WORK_DEFINE(settings_work, settings_work_run, FM_PHASE_MAIN);

int x70_settings_schedule(void)
{
    if (!x70_settings_period()) return 0;
    /* FM_Work_schedule keeps a later deadline, and stock is waiting. */
    if (FM_SdCardHold_active()) return FM_Work_scheduleAfter(&settings_work, 0);
    return FM_Work_schedule(&settings_work);
}

static void card_job_completed(const struct FM_CardJobCompleted *event)
{
    (void)event;
    if (x70_settings_period()) (void)x70_settings_schedule();
}
FM_ON(FM_CardJobCompleted, card_job_completed);

static void sd_card_closing(void)
{
    if (x70_settings_period() && FM_NativeSettingsSavePending() && FM_SdCardTicket_open(&closing_ticket))
        (void)FM_Work_scheduleAfter(&settings_work, 0);     /* schedule would keep a later deadline */
}
FM_ON(FM_SdCardClosing, sd_card_closing);

static void card_changed(void)
{
    if (x70_settings_period()) (void)x70_settings_schedule();
}
FM_ON(FM_CardChanged, card_changed);

static void camera_mode_changed(void)
{
    if (x70_settings_period()) (void)x70_settings_schedule();
}
FM_ON(FM_CameraStateChanged, camera_mode_changed);
#endif
