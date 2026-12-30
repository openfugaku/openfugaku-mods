/* The settings documents' files, over lib/cardio. */
#include "fm_critical_sections.h"
#include "fm_event.h"
#include "../include/target/fm_settings_platform.h"
#include "../include/target/fm_settings_state.h"
#include "../include/target/fm_settings_schedule.h"
#include "x70mod.h"
#include "fm_cardio.h"
#include "fm_cardio_folder.h"
#include "fm_cardio_pace.h"

X70_SHARED static struct FM_CardioJob jobs[DOCUMENTS];
/* What lib/cardio compares after storage was closed. */
X70_SHARED static struct FM_CardioFolder files[DOCUMENTS];
X70_SHARED static struct FM_CardioFileContent contents[DOCUMENTS];
static struct FM_CardioPacer pacer;

_Static_assert((int)FM_SETTINGS_CARD_IDLE == (int)FM_CARDIO_IDLE &&
               (int)FM_SETTINGS_CARD_BUSY == (int)FM_CARDIO_BUSY &&
               (int)FM_SETTINGS_CARD_DONE == (int)FM_CARDIO_DONE &&
               (int)FM_SETTINGS_CARD_FAILED == (int)FM_CARDIO_FAILED, "a job's states are cardio's");

struct FM_SettingsCardJob FM_SettingsCard_job(unsigned int document)
{
    const struct FM_CardioJob *job = &jobs[document];
    /* The state first: a job that has ended stored its results before it. */
    const int state = job->state;
    __sync_synchronize();
    return (struct FM_SettingsCardJob){
        .state = (enum FM_SettingsCardState)state, .status = job->status,
        .handle = job->handle, .length = job->length,
        .writes_refused = job->status == FM_CARDIO_WRITES_REFUSED,
        .interrupted = state == FM_CARDIO_FAILED && job->status == FM_CARDIO_INTERRUPTED,
    };
}

static void read_again(struct FM_CardioFolder *folder) { FM_SettingsCard_readAgain((unsigned int)(folder - files)); }

/* The first read tells lib/cardio about the file, not its registration: that can run while stock
 * still loads, before the code read_again reaches. Nothing can be read again before then. */
int FM_SettingsCard_read(unsigned int document, const char *name, char *text, int capacity)
{
    if (files[document].folder) FM_Cardio_watchFolder(&files[document], read_again);
    return FM_Cardio_read(&jobs[document], "FUJIMOD", name, text, capacity);
}

int FM_SettingsCard_write(unsigned int document, FM_SettingsMedium medium, const char *name, char *text, int length,
                          const char *previous, int previous_length)
{
    return FM_Cardio_replace(&jobs[document], (FM_CardioMedium)medium, "FUJIMOD", name, text, length,
                             previous, previous ? previous_length : 0);
}

int FM_SettingsCard_busy(void) { return FM_Cardio_busy(); }
int FM_SettingsCard_ready(void) { return FM_Cardio_ready(); }
void FM_SettingsCard_poll(void)
{
#ifdef XPP_CARDIO_TASK_ISSUE
    (void)FM_Cardio_busy(); /* the recorded callbacks and the watchdog */
#endif
}
int FM_SettingsCard_slowReread(void)
{
#ifdef XPP_SETTINGS_REREAD_SLOW
    return XPP_SETTINGS_REREAD_SLOW;
#else
    return 0;
#endif
}
int FM_SettingsCard_transferPending(void) { return FM_Cardio_transferPending(); }
FM_SettingsMedium FM_SettingsCard_medium(void) { return FM_CardioCurrentMedium(); }

enum FM_SettingsCardMedium FM_SettingsCard_check(FM_SettingsMedium medium)
{
    switch (FM_CardioCheckMedium((FM_CardioMedium)medium)) {
    case FM_CARDIO_MEDIUM_OK: return FM_SETTINGS_CARD_HELD;
    case FM_CARDIO_NO_MEDIUM: return FM_SETTINGS_CARD_CLOSED;
    default: return FM_SETTINGS_CARD_OTHER;
    }
}

void FM_SettingsCard_watch(unsigned int document, const char *name)
{
    files[document].folder = "FUJIMOD";
    files[document].pattern = name;
}

void FM_SettingsCard_forgetContent(unsigned int document)
{
    files[document].content = 0;
}

void FM_SettingsCard_knowContent(unsigned int document, const char *text, int length, const char *previous,
                                 int previous_length)
{
    FM_SettingsCard_forgetContent(document);
    contents[document] = (struct FM_CardioFileContent){
        &jobs[document], text, previous, (unsigned int)length, (unsigned int)previous_length,
    };
    __sync_synchronize();
    files[document].content = &contents[document];
}

unsigned int FM_SettingsCard_epoch(void) { return FM_Cardio_mediaEpoch(); }
unsigned int FM_SettingsCard_epochSeen(void) { return FM_Cardio_mediaEpochSeen(); }

int FM_NativeSettingsOwnsJob(const struct FM_CardioJob *job)
{
    return x70_settings_runtime.running && job >= jobs && job < jobs + DOCUMENTS;
}

void FM_SettingsPlatform_pace(int (*loading)(void), void (*run)(void))
{
    pacer = (struct FM_CardioPacer){loading, run, 0, 0};
    (void)FM_CardioPace_register(&pacer);
}
