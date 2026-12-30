#include "focal_stock_text.h"

enum { MAX_UNITS = 128 };

static int append_utf8(char *out, unsigned int capacity, unsigned int *used, unsigned int codepoint)
{
    unsigned int need;
    if (codepoint < 0x80u) need = 1;
    else if (codepoint < 0x800u) need = 2;
    else if (codepoint < 0x10000u && (codepoint < 0xd800u || codepoint > 0xdfffu)) need = 3;
    else if (codepoint <= 0x10ffffu) need = 4;
    else return 0;
    if (*used + need >= capacity) return 0;
    if (need == 1) {
        out[(*used)++] = (char)codepoint;
    } else if (need == 2) {
        out[(*used)++] = (char)(0xc0u | (codepoint >> 6));
        out[(*used)++] = (char)(0x80u | (codepoint & 0x3fu));
    } else if (need == 3) {
        out[(*used)++] = (char)(0xe0u | (codepoint >> 12));
        out[(*used)++] = (char)(0x80u | ((codepoint >> 6) & 0x3fu));
        out[(*used)++] = (char)(0x80u | (codepoint & 0x3fu));
    } else {
        out[(*used)++] = (char)(0xf0u | (codepoint >> 18));
        out[(*used)++] = (char)(0x80u | ((codepoint >> 12) & 0x3fu));
        out[(*used)++] = (char)(0x80u | ((codepoint >> 6) & 0x3fu));
        out[(*used)++] = (char)(0x80u | (codepoint & 0x3fu));
    }
    return 1;
}

int Focal_StockText_append(const unsigned short *source, char *out,
                                unsigned int capacity, unsigned int *used,
                                unsigned int icon_first)
{
    unsigned int index = 0;
    if (!source || !out || !used || *used >= capacity) return 0;
    while (index < MAX_UNITS && source[index]) {
        unsigned int codepoint = source[index++];
        if (icon_first && codepoint >= icon_first && codepoint < icon_first + 0x100u)
            codepoint -= icon_first;
        if (!append_utf8(out, capacity, used, codepoint)) return 0;
    }
    out[*used] = 0;
    return index < MAX_UNITS;
}

int Focal_StockText_decode(const unsigned short *source, char *out, unsigned int capacity,
                           unsigned int icon_first)
{
    unsigned int used = 0;
    if (!out || !capacity) return 0;
    out[0] = 0;
    if (!Focal_StockText_append(source, out, capacity, &used, icon_first) || !used) {
        out[0] = 0;
        return 0;
    }
    out[used] = 0;
    return 1;
}
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)

const char *Focal_StockText_afterPictograms(const char *text)
{
    const unsigned char *from = (const unsigned char *)text;
    if (!text) return text;
    /* U+E000..U+EFFF lead with 0xee, U+F000..U+F8FF with 0xef and 0x80..0xa3. */
    while ((from[0] == 0xeeu || (from[0] == 0xefu && from[1] >= 0x80u && from[1] < 0xa4u)) &&
           (from[1] & 0xc0u) == 0x80u && (from[2] & 0xc0u) == 0x80u)
        from += 3;
    if (from == (const unsigned char *)text) return text;
    if (*from == '/') ++from;
    while (*from == ' ') ++from;
    return (const char *)from;
}
#endif
