#ifndef FOCAL_SWITCH_H
#define FOCAL_SWITCH_H

#include <stdint.h>

#include "Artwork.h"

struct Focal_SwitchSource {
    void (*choice)(const void *context, uint32_t item, uint32_t index,
                   struct Focal_ResolvedArtwork *out);
};

struct Focal_SwitchDelegate {
    void (*chosen)(void *context, uint32_t item, uint32_t index);
};

struct Focal_SwitchProps {
    const struct Focal_SwitchSource *source;
    const struct Focal_SwitchDelegate *delegate;
    void *context;
    uint32_t item, count, current;
    float width, height;
    uint8_t focused, changed;
    uint8_t inert; /* draws only: attaches no touches */
};

struct Focal_SwitchStyle {
    unsigned short height, inset, gap, option_height;
    unsigned short track_radius, option_radius, text_size;
    unsigned char maximum_options;
};

void Focal_Switch(struct Focal_SwitchProps props);
#define FOCAL_SWITCH(key, ...) \
    FOCAL_KEYED(key) Focal_Switch((struct Focal_SwitchProps){__VA_ARGS__})

#endif
