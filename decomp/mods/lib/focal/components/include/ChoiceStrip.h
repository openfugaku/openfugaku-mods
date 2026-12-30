#ifndef FOCAL_CHOICE_STRIP_H
#define FOCAL_CHOICE_STRIP_H

/* A dial for a list of choices. The chosen cell stays under a fixed plate in
 * the middle of a recessed well. Keys are routed by the containing control;
 * this component owns its touch drag, swipe, tap, and settling behavior. */

#include <stdint.h>

#include "Artwork.h"

enum { FOCAL_CHOICE_STRIP_MAX_CHOICES = 40 };

struct Focal_ChoiceStripSource {
    void (*choice)(const void *context, uint32_t item, uint32_t index,
                   struct Focal_ResolvedArtwork *out);
};

struct Focal_ChoiceStripDelegate {
    void (*chosen)(void *context, uint32_t item, uint32_t index);
};

struct Focal_ChoiceStripProps {
    const struct Focal_ChoiceStripSource *source;
    const struct Focal_ChoiceStripDelegate *delegate;
    void *context;
    uint32_t item, count, current;
    /* Nonzero opts into cached widths. Change it when captions/artwork change,
     * including locale-dependent text; zero always remeasures. */
    uint32_t geometry_revision;
    float width, height;
    uint8_t focused, changed;
    uint8_t inert; /* draws only: attaches no touches */
    const char *name; /* optional title line, as in the film editor's RAW rows */
};

void Focal_ChoiceStrip(struct Focal_ChoiceStripProps props);
#define FOCAL_CHOICE_STRIP(key, ...) \
    FOCAL_KEYED(key) Focal_ChoiceStrip((struct Focal_ChoiceStripProps){__VA_ARGS__})

#endif
