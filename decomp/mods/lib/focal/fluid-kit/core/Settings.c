/* Fluid Kit's settings diff, from `settings.ts` (MIT, Copyright (c) 2026
 * Mikhail Mogilnikov). Upstream compares each key of a settings object and
 * returns the ones that changed, for an engine's `set()`. A Focal caller's
 * settings are one struct, so the comparison walks its bytes and reports the
 * offsets that differ; a component maps those to its fields. */
#include "Glass.h"

int Focal_FluidSettings_same(const void *a, const void *b, unsigned int size)
{
    const unsigned char *left = a, *right = b;
    unsigned int i;
    if (a == b) return 1;
    if (!a || !b) return 0;
    for (i = 0; i < size; ++i) if (left[i] != right[i]) return 0;
    return 1;
}

unsigned int Focal_FluidSettings_changed(const void *before, const void *after,
                                         unsigned int size,
                                         Focal_FluidSettingsEach each,
                                         void *context)
{
    const unsigned char *previous = before, *next = after;
    unsigned int i, changed = 0;
    for (i = 0; i < size; ++i) {
        if (previous && previous[i] == next[i]) continue;
        if (each) each(context, i);
        ++changed;
    }
    return changed;
}
