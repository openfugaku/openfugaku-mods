#ifndef FM_SETTINGS_HDMI_H
#define FM_SETTINGS_HDMI_H

#include <stdbool.h>
#include <stddef.h>

struct x70_json_writer;

/* The "hdmi" section's behavior, in its schema's order: 0 stock (HDMI in
 * playback only), 1 modded (the shooting view too). */
bool FM_HdmiBehaviorDecode(const char *text, size_t length, int *behavior);
int FM_HdmiBehaviorEncode(int behavior, struct x70_json_writer *writer);

#endif
