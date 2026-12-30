#include "fm_settings_playback_buttons.h"
#include "playback_buttons.generated.h"

bool FM_PlaybackAssignmentDecode(const char *text, size_t length, uint8_t *value)
{
    settings_playback_buttons_t saved;
    if (json_parse_settings_playback_buttons_with_len(text, length, &saved))
        return false;
    *value = saved.bluetooth;
    return true;
}

int FM_PlaybackAssignmentEncode(uint8_t value, struct x70_json_writer *writer)
{
    settings_playback_buttons_t saved = {.bluetooth = value};
    return json_emit_settings_playback_buttons(&saved, 0, writer);
}
