#ifndef FOCAL_INLINE_TEXT_H
#define FOCAL_INLINE_TEXT_H
#include "clay.h"
#include <stdint.h>

enum Focal_InlineKind { FOCAL_INLINE_TEXT, FOCAL_INLINE_BOX };
struct Focal_InlineRun {
    uint8_t kind;
    const char *text;
    uint16_t length;
    float width, height;
    void (*box)(void *context, unsigned int index);
    void *context;
};
void Focal_InlineText(Clay_ElementId id, const struct Focal_InlineRun *runs,
                      unsigned int count, float width,
                      const Clay_TextElementConfig *text, float line_height);
#endif
