#ifndef FOCAL_SDK_ACTIONS_H
#define FOCAL_SDK_ACTIONS_H

#include "fm_focal_host.h"
#include "focal_ui.h"
#include <string.h>

/* One SDK preview per Wasm instance. Keep the declared ID, since the
 * browser frees its argument as soon as focal_preview_action returns. */
static const char *const preview_targets[] = { FOCAL_PREVIEW_ACTION_TARGETS };
static const char *preview_commands[16];
static unsigned int preview_read, preview_write;

int focal_preview_action(const char *target)
{
    if (!target || preview_write - preview_read == 16) return 0;
    for (unsigned int i = 0; i < sizeof preview_targets / sizeof *preview_targets; ++i) {
        if (strcmp(preview_targets[i], target) != 0) continue;
        preview_commands[preview_write++ % 16] = preview_targets[i];
        FM_FocalHost_changed();
        return 1;
    }
    return 0;
}

static inline const char *Focal_Preview_nextAction(void)
{
    return preview_read == preview_write ? 0 : preview_commands[preview_read++ % 16];
}
#endif
