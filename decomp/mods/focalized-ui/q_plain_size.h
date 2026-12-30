#ifndef FOCALIZED_Q_PLAIN_SIZE_H
#define FOCALIZED_Q_PLAIN_SIZE_H

#include "focal_ui.h"

#include <stdint.h>

/* A plain text value's size: Q_PLAIN_SIZE, or smaller to stand in `room` px
 * (0: no limit), so a tile keeps its place in the grid. */
enum { Q_PLAIN_SIZE = 56, Q_PLAIN_SMALLEST = 16 };
static uint16_t q_plain_size(const char *chars, unsigned int length, unsigned int room)
{
    Clay_TextElementConfig font = {.fontSize = Q_PLAIN_SIZE, .wrapMode = CLAY_TEXT_WRAP_NONE};
    const Clay_StringSlice slice = {.chars = chars, .baseChars = chars, .length = (int32_t)length};
    if (!room || !length) return Q_PLAIN_SIZE;
    while (font.fontSize > Q_PLAIN_SMALLEST) {
        const float width = Focal_measureText(slice, &font).width;
        uint16_t size;
        if (width <= (float)room) break;
        size = (uint16_t)((float)font.fontSize * (float)room / width);
        /* Rounded glyph advances: always at least one step down. */
        font.fontSize = size < font.fontSize ? size : (uint16_t)(font.fontSize - 1u);
    }
    return font.fontSize < Q_PLAIN_SMALLEST ? Q_PLAIN_SMALLEST : font.fontSize;
}

#endif
