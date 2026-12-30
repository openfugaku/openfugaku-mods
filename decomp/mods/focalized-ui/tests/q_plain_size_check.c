/* A plain text value stays inside its Quick Menu tile, whatever its length. */
#include "../q_plain_size.h"

#include <string.h>

/* Glyphs as wide as the stock font's widest letters, rounded up each. */
Clay_Dimensions Focal_measureText(Clay_StringSlice text, Clay_TextElementConfig *font)
{
    return (Clay_Dimensions){(float)(text.length * ((font->fontSize * 7 + 9) / 10)), font->fontSize};
}

static float width(const char *text, uint16_t size)
{
    Clay_TextElementConfig font = {.fontSize = size};
    return Focal_measureText((Clay_StringSlice){.chars = text, .length = (int32_t)strlen(text)}, &font).width;
}

int main(void)
{
    static const char *const values[] = {"0", "28mm", "1/32000", "ND 1 STEP"};
    enum { ROOM = 120 }; /* the X70's 132 px tile less its margins */
    for (unsigned int i = 0; i < sizeof values / sizeof values[0]; ++i) {
        const uint16_t size = q_plain_size(values[i], (unsigned int)strlen(values[i]), ROOM);
        if (width(values[i], size) > ROOM) return 1;
        if (width(values[i], Q_PLAIN_SIZE) <= ROOM && size != Q_PLAIN_SIZE) return 2;
    }
    if (q_plain_size("28mm", 4, 0) != Q_PLAIN_SIZE) return 3; /* no limit outside the grid */
    if (q_plain_size("A NAME FAR TOO LONG", 19, 40) != Q_PLAIN_SMALLEST) return 4;
    return 0;
}
