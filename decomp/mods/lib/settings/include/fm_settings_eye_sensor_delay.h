#ifndef FM_SETTINGS_EYE_SENSOR_DELAY_H
#define FM_SETTINGS_EYE_SENSOR_DELAY_H

#include <stdbool.h>
#include <stddef.h>

/* "off", "0.3sec", "0.6sec". */
enum {
    FM_EYE_SENSOR_DELAY_OFF,
    FM_EYE_SENSOR_DELAY_SHORT,
    FM_EYE_SENSOR_DELAY_LONG,
    FM_EYE_SENSOR_DELAY_CHOICES
};

struct x70_json_writer;
bool FM_EyeSensorDelayDecode(const char *text, size_t length, int *choice);
int FM_EyeSensorDelayEncode(int choice, struct x70_json_writer *writer);

#endif
