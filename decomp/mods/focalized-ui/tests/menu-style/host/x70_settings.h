/* Host stand-in for lib/settings: the section's two functions, for menu_style_check.c to call. */
#ifndef X70_SETTINGS_H
#define X70_SETTINGS_H
#include "x70_json.h"
struct x70_settings_file { int unused; };
#define FM_NATIVE_SETTINGS_SECTION(file, phase, path, decode, encode, buffer, size, legacy) \
    static struct x70_settings_file file;                                                    \
    int (*const file##_encode)(struct x70_json_writer *) = encode;                           \
    const unsigned int file##_size = (size) + 0u * sizeof(buffer)
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, int now);
#endif
