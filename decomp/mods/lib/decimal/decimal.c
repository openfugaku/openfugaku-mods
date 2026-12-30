#include "fm_decimal.h"

char *FM_putDecimal(char *out, unsigned int value)
{
    char digits[10];
    unsigned int n = 0;
    do { digits[n++] = (char)('0' + value % 10); value /= 10; } while (value);
    while (n) *out++ = digits[--n];
    *out = 0;
    return out;
}

void FM_formatImageSize(char *out, unsigned int width, unsigned int height)
{
    unsigned int pixels = width * height;
    unsigned int tenths = (pixels + 50000) / 100000;
    out = FM_putDecimal(out, width);
    *out++ = (char)0xc3; /* UTF-8 × */
    *out++ = (char)0x97;
    out = FM_putDecimal(out, height);
    *out++ = ' ';
    *out++ = '(';
    if (tenths < 100) {
        out = FM_putDecimal(out, tenths / 10);
        *out++ = '.';
        *out++ = (char)('0' + tenths % 10);
    } else {
        /* Round once, even just below a half-megapixel boundary. */
        out = FM_putDecimal(out, (pixels / 100000 + 5) / 10);
    }
    *out++ = 'M';
    *out++ = ')';
    *out = 0;
}
