#ifndef FOCALIZED_UI_XP5_TEXT_H
#define FOCALIZED_UI_XP5_TEXT_H

/* Plain ASCII into a fixed buffer, for the ABOUT rows and the log's text
 * (about.c, diagnostics.c, savelog.c): what does not fit is left out, and
 * the text always ends with a NUL. */

#include <stdint.h>

struct Focalized_Xp5Text {
    char *at, *end;
};

static inline struct Focalized_Xp5Text Focalized_xp5TextInto(char *buffer, unsigned int capacity)
{
    struct Focalized_Xp5Text text = {buffer, buffer + (capacity ? capacity - 1u : 0u)};
    if (capacity) *buffer = 0;
    return text;
}

static inline void Focalized_xp5TextPut(struct Focalized_Xp5Text *text, const char *words)
{
    while (*words && text->at < text->end) *text->at++ = *words++;
    *text->at = 0;
}

static inline void Focalized_xp5TextNumber(struct Focalized_Xp5Text *text, uint32_t value)
{
    char digits[10];
    unsigned int count = 0;
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (count && text->at < text->end) *text->at++ = digits[--count];
    *text->at = 0;
}

static inline void Focalized_xp5TextSigned(struct Focalized_Xp5Text *text, int32_t value)
{
    if (value < 0) Focalized_xp5TextPut(text, "-");
    Focalized_xp5TextNumber(text, value < 0 ? 0u - (uint32_t)value : (uint32_t)value);
}

static inline void Focalized_xp5TextHex(struct Focalized_Xp5Text *text, uint32_t value)
{
    unsigned int shift = 28;
    while (shift && !(value >> shift)) shift -= 4;
    for (;; shift -= 4) {
        if (text->at < text->end) *text->at++ = "0123456789ABCDEF"[value >> shift & 15u];
        if (!shift) break;
    }
    *text->at = 0;
}

#endif
