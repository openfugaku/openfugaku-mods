#ifndef FM_SETTINGS_VIDEO_BITRATE_H
#define FM_SETTINGS_VIDEO_BITRATE_H

#include <stdbool.h>
#include <stddef.h>

struct x70_json_writer;

/* Movie bitrate choices, the same on every body and in the schemas' order.
 * FHD: 0 STANDARD, 1 12, 2 16, 3 24, 4 50, 5 72, 6 100 Mbps.
 * 4K: 0 STANDARD, 1 130, 2 160, 3 200 Mbps.
 * Each has its own section, so a body without 4K does not link the 4K codec. */
bool FM_VideoBitrateDecode(const char *text, size_t length, int *choice);
int FM_VideoBitrateEncode(int choice, struct x70_json_writer *writer);
bool FM_VideoBitrate4kDecode(const char *text, size_t length, int *choice);
int FM_VideoBitrate4kEncode(int choice, struct x70_json_writer *writer);

#endif
