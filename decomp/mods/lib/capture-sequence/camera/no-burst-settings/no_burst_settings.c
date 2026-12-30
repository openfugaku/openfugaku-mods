#include "../../include/fm_burst_settings.h"

FM_EVENT_DEFINE(FM_SettingsPublishRequested);
FM_EVENT_DEFINE(FM_SettingsPublished);
FM_NOTICE_EVENT_DEFINE(FM_ShootingSettingsReset);

bool FM_BurstSettings_supported(void) { return false; }
bool FM_BurstSettings_lent(void) { return false; }
int FM_BurstSettings_borrow(void) { return -95; }
void FM_BurstSettings_giveBack(FM_BurstSettingsApply apply, const void *context, unsigned int key)
{ (void)apply; (void)context; (void)key; }
void FM_BurstSettings_driveChosen(const void *context, unsigned int key) { (void)context; (void)key; }
int FM_BurstSettings_publish(void) { return -95; }
int FM_BurstSettings_ready(void) { return -95; }
unsigned int FM_BurstSettings_changes(void) { return 0; }
int FM_BurstSettings_observeChanges(void (*changed)(unsigned int count)) { (void)changed; return -95; }
