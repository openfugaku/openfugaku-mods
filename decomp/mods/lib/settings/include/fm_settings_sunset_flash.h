#ifndef FM_SETTINGS_SUNSET_FLASH_H
#define FM_SETTINGS_SUNSET_FLASH_H

#include <stdbool.h>
#include <stddef.h>

struct x70_json_writer;

enum { FM_SUNSET_FLASH_LEVELS = 6, FM_SUNSET_FLASH_LEVEL_DEFAULT = 2 };

/* level is the place in the schema's list, a third of a stop darker at each:
 * FM_SUNSET_FLASH_LEVEL_DEFAULT is the camera's own choice. */
struct FM_SunsetFlashSettings {
    int on, level;
};
bool FM_SunsetFlashDecode(const char *text, size_t length, struct FM_SunsetFlashSettings *settings);
int FM_SunsetFlashEncode(const struct FM_SunsetFlashSettings *settings, struct x70_json_writer *writer);

#endif
