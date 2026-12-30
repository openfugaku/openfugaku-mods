#include "fm_settings_dev_tools.h"
#include "generated/dev_tools.h"

/* The generated enum reserves zero for UNSET; the section's values start at
 * COMPOSITOR. */
bool FM_DevToolsDecode(const char *text, size_t length, struct FM_DevToolsSaved *saved)
{
    settings_dev_tools_t read;
    if (json_parse_settings_dev_tools_with_len(text, length, &read)) return false;
    saved->build_overlay = read.build_overlay;
    saved->overlay_rendering = read.overlay_rendering - SETTINGS_DEV_TOOLS_OVERLAY_RENDERING_COMPOSITOR;
    return true;
}

int FM_DevToolsEncode(const struct FM_DevToolsSaved *saved, bool overlay_default, struct x70_json_writer *writer)
{
    settings_dev_tools_t written, base;
    json_defaults_settings_dev_tools(&base);
    base.build_overlay = overlay_default;
    written = base;
    written.build_overlay = saved->build_overlay;
    written.overlay_rendering = saved->overlay_rendering + SETTINGS_DEV_TOOLS_OVERLAY_RENDERING_COMPOSITOR;
    return json_emit_settings_dev_tools(&written, &base, writer);
}
