#include "fm_settings_awb_priority.h"
#include "awb_priority.generated.h"

/* The generated enum reserves zero for UNSET. The action starts at AUTO. */
bool FM_AwbPriorityDecode(const char *text, size_t length, int *mode)
{
    settings_awb_priority_t saved;
    if (json_parse_settings_awb_priority_with_len(text, length, &saved))
        return false;
    *mode = saved.mode - SETTINGS_AWB_PRIORITY_MODE_AUTO;
    return true;
}

int FM_AwbPriorityEncode(int mode, struct x70_json_writer *writer)
{
    if (mode < 0 || mode > SETTINGS_AWB_PRIORITY_MODE_AMBIENCE - SETTINGS_AWB_PRIORITY_MODE_AUTO)
        return -22;
    settings_awb_priority_t saved = {.mode = SETTINGS_AWB_PRIORITY_MODE_AUTO + mode};
    return json_emit_settings_awb_priority(&saved, 0, writer);
}
