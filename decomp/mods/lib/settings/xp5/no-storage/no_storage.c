/* A body whose idle operation states or SD card requests are not located
 * reads and saves no settings. The engine still links, so a feature with a
 * saved section builds here and keeps its built-in value: no SD card is ever
 * ready and the camera is never idle for document work. A body leaves this
 * part when its target names settings_idle_statuses. */
#include "fm_critical_sections.h"
#include "../../include/target/fm_settings_platform.h"
#include "../../include/target/fm_settings_schedule.h"
#include "../../include/target/fm_settings_state.h"
#include "x70_lifetime.h"

struct x70_settings_runtime x70_settings_runtime;
struct document FM_settingsDocuments[DOCUMENTS];
FM_CriticalLock FM_settingsTicketLock;
volatile int x70_settings_draining;

struct FM_SettingsCardJob FM_SettingsCard_job(unsigned int document)
{
    (void)document;
    return (struct FM_SettingsCardJob){.state = FM_SETTINGS_CARD_IDLE};
}

int FM_SettingsCard_read(unsigned int document, const char *name, char *text, int capacity)
{
    (void)document;
    (void)name;
    (void)text;
    (void)capacity;
    return -1;
}

int FM_SettingsCard_write(unsigned int document, FM_SettingsMedium medium, const char *name, char *text, int length,
                          const char *previous, int previous_length)
{
    (void)medium;
    (void)previous;
    (void)previous_length;
    return FM_SettingsCard_read(document, name, text, length);
}

int FM_SettingsCard_busy(void) { return 0; }
int FM_SettingsCard_ready(void) { return 0; }
void FM_SettingsCard_poll(void) {}
int FM_SettingsCard_slowReread(void) { return 0; }
FM_SettingsMedium FM_SettingsCard_medium(void) { return 0; }

enum FM_SettingsCardMedium FM_SettingsCard_check(FM_SettingsMedium medium)
{
    (void)medium;
    return FM_SETTINGS_CARD_CLOSED;
}

void FM_SettingsCard_watch(unsigned int document, const char *name)
{
    (void)document;
    (void)name;
}

void FM_SettingsCard_knowContent(unsigned int document, const char *text, int length, const char *previous,
                                 int previous_length)
{
    (void)document;
    (void)text;
    (void)length;
    (void)previous;
    (void)previous_length;
}

void FM_SettingsCard_forgetContent(unsigned int document) { (void)document; }

unsigned int FM_SettingsCard_epoch(void) { return 0; }
unsigned int FM_SettingsCard_epochSeen(void) { return 0; }

int FM_SettingsGate_idle(void) { return 0; }
int FM_SettingsGate_play(void) { return 0; }
int FM_SettingsGate_inPlay(void) { return 0; }
int FM_SettingsGate_begin(void) { return 0; }

int FM_SettingsCard_transferPending(void) { return 0; }

void FM_SettingsPlatform_prepare(void) {}

/* A decoder still borrows its workspace, for a document read from elsewhere. */
void *FM_SettingsPlatform_allocate(unsigned int bytes) { return x70_malloc(bytes); }
void FM_SettingsPlatform_release(void *block) { x70_free(block); }

void FM_SettingsPlatform_pace(int (*loading)(void), void (*run)(void))
{
    (void)loading;
    (void)run;
}

int x70_settings_schedule(void) { return 0; }
