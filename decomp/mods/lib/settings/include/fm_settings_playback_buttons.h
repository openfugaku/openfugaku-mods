#ifndef FM_SETTINGS_PLAYBACK_BUTTONS_H
#define FM_SETTINGS_PLAYBACK_BUTTONS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct x70_json_writer;
bool FM_PlaybackAssignmentDecode(const char *text, size_t length, uint8_t *value);
int FM_PlaybackAssignmentEncode(uint8_t value, struct x70_json_writer *writer);

#endif
