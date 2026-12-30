#ifndef FOCALIZED_LIVE_SLIDER_H
#define FOCALIZED_LIVE_SLIDER_H

/* A stock setting's live slider (LCD brightness and color). */
#include "LiveSlider.h"
#include <stdint.h>

struct Focalized_MenuItem;

/* Stock owns the value and its preview. The app reads the current level;
 * the slider's work applies a level with `step` and leaves with `finish`
 * (the stepped level to accept, the opening level to cancel), which commits
 * it as stock's own OK does. */
struct Focalized_LiveSlider {
    unsigned int title_resource, hints_resource;
    int minimum, maximum, center;
    int (*read)(const struct Focalized_MenuItem *);
    int (*step)(const struct Focalized_MenuItem *, int level);
    int (*finish)(const struct Focalized_MenuItem *, int level);
};

/* The live slider row "row" (an FM_MenuId) shows, or 0 when it shows none. */
const struct Focalized_LiveSlider *Focalized_menuSlider(uint32_t row);

#endif
