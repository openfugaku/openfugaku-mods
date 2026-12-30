#include "fm_settings_hdmi.h"
#include "generated/hdmi.h"

/* The generated enum reserves zero for UNSET. */
bool FM_HdmiBehaviorDecode(const char *text, size_t length, int *behavior)
{
    settings_hdmi_t saved;
    if (json_parse_settings_hdmi_with_len(text, length, &saved)) return false;
    *behavior = (int)saved.behavior - SETTINGS_HDMI_BEHAVIOR_STOCK;
    return true;
}

int FM_HdmiBehaviorEncode(int behavior, struct x70_json_writer *writer)
{
    settings_hdmi_t saved;
    json_defaults_settings_hdmi(&saved);
    saved.behavior = (settings_hdmi_behavior_t)(behavior + SETTINGS_HDMI_BEHAVIOR_STOCK);
    return json_emit_settings_hdmi(&saved, 0, writer);
}
