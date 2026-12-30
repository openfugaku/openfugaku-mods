#include "fm_settings_patch.h"
#include "x70_json.h"
#include <string.h>

static int snapshot(const struct x70_settings_file *owner, char *text)
{
    if (!x70_settings_loaded(owner))
        return -16;

    struct x70_json_writer writer = X70_JSON_WRITER(text, FM_SETTINGS_PATCH_CAPACITY);
    int status = owner->encode(&writer);
    return status < 0 ? status : x70_json_finish(&writer);
}

int FM_SettingsPatch_prepare(struct FM_SettingsPatch *prepared,
                             struct x70_settings_file *owner,
                             int (*validate)(const char *, int),
                             const char *patch, int length)
{
    prepared->owner = 0;
    if (!owner || !owner->encode || !validate || !patch || length <= 0 || length >= FM_SETTINGS_PATCH_CAPACITY)
        return -22;
    if (!FM_NativeSettingsReadStamp(owner, &prepared->stamp))
        return -16;

    int before = snapshot(owner, prepared->before);
    if (before < 0)
        return before;
    int after = x70_json_overlay(prepared->before, before, patch, length,
                                 prepared->after, sizeof(prepared->after));
    if (after < 0)
        return after;
    int status = validate(prepared->after, after);
    if (status < 0)
        return status;
    if (!FM_NativeSettingsCheckStamp(owner, prepared->stamp))
        return -16;

    prepared->before_size = before;
    prepared->after_size = after;
    prepared->owner = owner;
    return 0;
}

int FM_SettingsPatch_check(const struct FM_SettingsPatch *prepared,
                           char scratch[FM_SETTINGS_PATCH_CAPACITY])
{
    struct x70_settings_file *owner = prepared->owner;
    if (!owner)
        return -22;
    if (!FM_NativeSettingsCheckStamp(owner, prepared->stamp))
        return -16;

    int size = snapshot(owner, scratch);
    if (size < 0)
        return size;
    if (size != prepared->before_size ||
        memcmp(scratch, prepared->before, (size_t)size) ||
        !FM_NativeSettingsCheckStamp(owner, prepared->stamp))
        return -16;
    return 0;
}
