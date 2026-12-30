#ifndef FM_SETTINGS_PATCH_H
#define FM_SETTINGS_PATCH_H

#include "x70_settings.h"

#define FM_SETTINGS_PATCH_CAPACITY 2049

struct FM_SettingsPatch {
    struct x70_settings_file *owner;
    struct FM_NativeSettingsStamp stamp;
    int before_size;
    int after_size;
    char before[FM_SETTINGS_PATCH_CAPACITY];
    char after[FM_SETTINGS_PATCH_CAPACITY];
};

/* The owner validates the merged section without changing live state. */
int FM_SettingsPatch_prepare(struct FM_SettingsPatch *prepared,
                             struct x70_settings_file *owner,
                             int (*validate)(const char *, int),
                             const char *patch, int length);

/* Check the owner revision, medium, and reviewed live values before publishing. */
int FM_SettingsPatch_check(const struct FM_SettingsPatch *prepared,
                           char scratch[FM_SETTINGS_PATCH_CAPACITY]);

#endif
