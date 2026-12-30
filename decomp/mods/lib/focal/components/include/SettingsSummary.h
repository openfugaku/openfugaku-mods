#ifndef FOCAL_SETTINGS_SUMMARY_H
#define FOCAL_SETTINGS_SUMMARY_H

#include "focal_list_page.h"

struct Focal_SettingsSummaryEntry {
    struct Focal_Text label, value, previous;
    /* Full-width playback artwork with its label on the left. */
    unsigned int playback_label;
};

struct Focal_SettingsSummary {
    unsigned int count;
    void (*read)(const void *context, unsigned int index, struct Focal_SettingsSummaryEntry *entry);
    const void *context;
    float width;
    unsigned int playback_paint;
    unsigned char changes;
};

float Focal_SettingsSummary_height(const struct Focal_SettingsSummary *summary);
void Focal_SettingsSummary(const void *props);

#endif
