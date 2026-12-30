#ifndef FM_SETTINGS_CHANGED_H
#define FM_SETTINGS_CHANGED_H
#include "fm_event.h"

struct x70_settings_file;

/* A section was published by a successful decode, or its owner requested
 * persistence or explicitly notified the library after changing its values.
 * The file and section name remain
 * owned by the caller; the payload is valid only during dispatch. A request
 * can be repeated even when values are unchanged. Runs on the caller's task
 * (or the settings work task), synchronously after publication/request. */
struct FM_SettingsChanged { const struct x70_settings_file *file; };
FM_EVENT(FM_SettingsChanged, FM_EVENT_TASK, "settings restore and update contexts", 0, 0);

#endif
