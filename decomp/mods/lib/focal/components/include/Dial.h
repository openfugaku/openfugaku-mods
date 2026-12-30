#ifndef FOCAL_DIAL_H
#define FOCAL_DIAL_H

/* A scale sliding under a fixed center mark. Keys are routed by the
 * containing control; this component owns its touch drag, its rubber band
 * past either end, a swipe's coast and the settle onto a step. The value
 * follows the step under the mark as the scale moves. */

#include <stdint.h>

#include "Artwork.h"

struct Focal_DialSource {
    void (*label)(const void *context, uint32_t item, uint32_t index,
                  struct Focal_ResolvedArtwork *out);
    /* The strip of color under the scale: up to `capacity` colors, evenly
     * spaced from its first step to its last, blended between. Returns how
     * many it wrote; 0 draws no strip. */
    unsigned int (*track)(const void *context, uint32_t item, Clay_Color *stops,
                          unsigned int capacity);
};

struct Focal_DialDelegate {
    /* A finger came down on the dial; a tap or a drag may follow. An app
     * starts one undo step here for what the touch changes. */
    void (*touched)(void *context, uint32_t item);
    void (*chosen)(void *context, uint32_t item, uint32_t index);
};

struct Focal_DialProps {
    const struct Focal_DialSource *source;
    const struct Focal_DialDelegate *delegate;
    void *context;
    const char *name;
    uint32_t item;
    unsigned int count, current, zero;
    float width, height;
    uint8_t focused, changed;
    uint8_t inert; /* draws only: attaches no touches */
};

struct Focal_DialStyle {
    unsigned short edge_fade;
    unsigned short value_size;
    unsigned short unnamed_spacing;
    unsigned short named_spacing_wide, named_spacing_medium, named_spacing_dense;
    unsigned short named_count_wide, named_count_medium;
    unsigned short major_wide, major_medium, major_dense;
    unsigned short tick_width, major_tick_height, minor_tick_height;
    unsigned short sub_tick_width, sub_tick_height, sub_tick_count;
    unsigned short tick_bottom, label_top, label_width, label_size;
    unsigned short mark_width, mark_height, active_mark_height, mark_bottom;
    unsigned short track_height;
};

void Focal_Dial(struct Focal_DialProps props);
/* Pixels between steps, and the steps between labels. */
unsigned int Focal_Dial_spacing(const struct Focal_DialStyle *style,
                                const struct Focal_DialProps *props);
unsigned int Focal_Dial_major(const struct Focal_DialStyle *style,
                              const struct Focal_DialProps *props);
#define FOCAL_DIAL(key, ...) \
    FOCAL_KEYED(key) Focal_Dial((struct Focal_DialProps){__VA_ARGS__})

#endif
