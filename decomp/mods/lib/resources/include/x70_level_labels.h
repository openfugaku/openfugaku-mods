/* The X100VI names its image-quality steps with numbers, never words. This one
 * table labels every such step the X70 would otherwise name with words
 * (COLOR, SHARPNESS, HIGHLIGHT TONE, SHADOW TONE, HIGH ISO NR): "+2" for
 * "(+2) HIGH", "0" for "( 0) MID". Source and the settings covered:
 * decomp/mods/tone-steps/README.md, "X100VI numbers". Tested by
 * tone-steps/tests/test_level_labels.py. */
#ifndef X70_LEVEL_LABELS_H
#define X70_LEVEL_LABELS_H

#include "x70_resources.h"

#define X70_LABEL(s) {.magic=X70_TEXT_RESOURCE_MAGIC,.text=s}
/* Whole steps -4 .. +4, indexed by 4 - level. */
static const struct x70_text_resource x70_level_labels[9] __attribute__((unused)) = {
    X70_LABEL("+4"), X70_LABEL("+3"), X70_LABEL("+2"), X70_LABEL("+1"), X70_LABEL("0"),
    X70_LABEL("-1"), X70_LABEL("-2"), X70_LABEL("-3"), X70_LABEL("-4"),
};
/* Half steps +1.5, +0.5, -0.5, -1.5, +2.5, +3.5 (HIGHLIGHT and SHADOW only). */
static const struct x70_text_resource x70_half_labels[6] __attribute__((unused)) = {
    X70_LABEL("+1.5"), X70_LABEL("+0.5"), X70_LABEL("-0.5"), X70_LABEL("-1.5"), X70_LABEL("+2.5"), X70_LABEL("+3.5"),
};
/* Resource id of a whole step, -4 .. +4. */
#define X70_LEVEL_LABEL(level) X70_RESOURCE_ID(x70_level_labels[4 - (level)])
/* Resource id of half step number n: 0 +1.5, 1 +0.5, 2 -0.5, 3 -1.5, 4 +2.5, 5 +3.5. */
#define X70_HALF_LABEL(n) X70_RESOURCE_ID(x70_half_labels[n])
#endif
