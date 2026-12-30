#ifndef FM_SETTINGS_DEV_TOOLS_H
#define FM_SETTINGS_DEV_TOOLS_H

#include <stdbool.h>
#include <stddef.h>

struct x70_json_writer;

/* The "dev_tools" section: the BUILD OVERLAY row, and the OVERLAY RENDERING
 * row's value in its schema's order (0 COMPOSITOR, 1 COPY, 2 OFF). */
struct FM_DevToolsSaved {
    bool build_overlay;
    unsigned int overlay_rendering;
};
bool FM_DevToolsDecode(const char *text, size_t length, struct FM_DevToolsSaved *saved);
/* Leaves out a BUILD OVERLAY equal to the build's own default. */
int FM_DevToolsEncode(const struct FM_DevToolsSaved *saved, bool overlay_default, struct x70_json_writer *writer);

#endif
