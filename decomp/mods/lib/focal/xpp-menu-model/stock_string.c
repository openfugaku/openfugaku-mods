#include "focal_xt3_menu_model.h"
#include <string.h>

/* A stock string pointer's text when it is a number (the values of ranges, such as the " 0" of
 * B & W ADJ.): its leading spaces dropped, then digits, signs and the point, ended inside the
 * buffer. 0 for anything else, such as the words of a group row's own values. */
static int xt3_number_text(const char *text, char *out, unsigned int capacity)
{
    unsigned int length, digits = 0;
    while (*text == ' ') ++text;
    for (length = 0; length + 1 < capacity; ++length) {
        unsigned char c = (unsigned char)text[length];
        if (!c) break;
        if (c >= '0' && c <= '9') ++digits;
        else if (c != '+' && c != '-' && c != '.') return 0;
        out[length] = (char)c;
    }
    if (!digits || (length + 1 >= capacity && text[length])) return 0;
    out[length] = 0;
    return 1;
}

/* A stock string pointer's text when it is stock's placeholder name (the value word of the Fn
 * list's dummy row), which Focalized_xppPlaceholderRow recognizes by it. */
static int xt3_placeholder_text(const char *text, char *out, unsigned int capacity)
{
    static const char name[] = "__DUMMY__";
    if (!capacity || strcmp(text, name)) return 0;
    if (capacity < sizeof name) return 0;
    memcpy(out, name, sizeof name);
    return 1;
}

/* The text of a stock string pointer the model reads: a number, or the placeholder name. Any other
 * string has no text here. */
int Focalized_xt3StockStringText(const char *text, char *out, unsigned int capacity)
{
    return xt3_placeholder_text(text, out, capacity) || xt3_number_text(text, out, capacity);
}
