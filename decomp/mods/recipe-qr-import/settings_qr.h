#ifndef FM_SETTINGS_QR_H
#define FM_SETTINGS_QR_H

#include "SettingsSummary.h"

int FM_SettingsQr_prepare(const char *id, const char *json, int length);
int FM_SettingsQr_approved(void);
int FM_SettingsQr_apply(int remember);
const char *FM_SettingsQr_name(void);
unsigned int FM_SettingsQr_changes(void);
void FM_SettingsQr_change(const void *context, unsigned int index,
                          struct Focal_SettingsSummaryEntry *entry);

#endif
