#ifndef FOCAL_KEY_ACTION_ROW_H
#define FOCAL_KEY_ACTION_ROW_H

#include <stdint.h>

#include "focal_footer.h"

enum Focal_KeyActionPlacement {
    FOCAL_KEY_ACTION_FOOTER,
    FOCAL_KEY_ACTION_BAR,
    FOCAL_KEY_ACTION_PANEL,
    FOCAL_KEY_ACTION_PICKER,
};

struct Focal_KeyActionRowDelegate {
    void (*selected)(void *context, unsigned int index);
};

struct Focal_KeyActionRowProps {
    uint32_t id;
    const struct Focal_FooterHint *hints;
    unsigned int count;
    enum Focal_KeyActionPlacement placement;
    uint32_t anchor;
    const struct Focal_KeyActionRowDelegate *delegate;
    void *context;
};

void Focal_KeyActionRow(struct Focal_KeyActionRowProps props);
#define FOCAL_KEY_ACTION_ROW(...) Focal_KeyActionRow((struct Focal_KeyActionRowProps){__VA_ARGS__})

#endif
