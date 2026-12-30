#include "fm_settings_eye_sensor_delay.h"
#include "eye_sensor_delay.generated.h"

/* The generated enum reserves zero for UNSET, which reads as the default. */
bool FM_EyeSensorDelayDecode(const char *text, size_t length, int *choice)
{
    settings_eye_sensor_delay_t saved;
    if (json_parse_settings_eye_sensor_delay_with_len(text, length, &saved))
        return false;
    *choice = saved.delay == SETTINGS_EYE_SENSOR_DELAY_DELAY_UNSET ? FM_EYE_SENSOR_DELAY_SHORT :
              (int)saved.delay - (int)SETTINGS_EYE_SENSOR_DELAY_DELAY_OFF;
    return true;
}

int FM_EyeSensorDelayEncode(int choice, struct x70_json_writer *writer)
{
    if (choice < 0 || choice >= FM_EYE_SENSOR_DELAY_CHOICES)
        return -22;
    settings_eye_sensor_delay_t saved = {.delay = SETTINGS_EYE_SENSOR_DELAY_DELAY_OFF + choice};
    return json_emit_settings_eye_sensor_delay(&saved, 0, writer);
}
