#include "fm_glyph_coverage.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    unsigned int x, y, w, h;
    const unsigned char source[] = {0, 0, 16, 15, 0, 1, 15, 255, 0, 8, 0, 255};
    unsigned char dest[18] = {0};
    assert(!FM_GlyphCoverage_inkBounds(source, 3, 3, 4, &x, &y, &w, &h));
    assert(x == 1 && y == 1 && w == 2 && h == 2);
    assert(FM_GlyphCoverage_inkBounds(source, 3, 1, 4, &x, &y, &w, &h) == -1);
    assert(!FM_GlyphCoverage_copyAlpha(source + 4, dest, 4, 2, 4));
    assert(!memcmp(dest, (unsigned char[]){0, 15, 255, 0, 0, 127, 0, 0}, 8));
    assert(!FM_GlyphCoverage_hasHebrewAdvance(0x591));
    assert(FM_GlyphCoverage_hasHebrewAdvance(0x5be));
    assert(!FM_GlyphCoverage_isPictogram(0xe135));
    assert(FM_GlyphCoverage_isPictogram(0xe200));
    struct x70_glyph_bitmap glyph = {
        .alpha = dest, .width = 8, .height = 2, .advance = 8 * X70_GLYPH_SUBPIXEL, .left = -8
    };
    memset(dest, 31, 8);
    memset(dest + 8, 127, 8);
    assert(!FM_GlyphCoverage_stretchToLCD(&glyph));
    assert(glyph.width == 9 && glyph.left == -9 && glyph.advance == 9 * X70_GLYPH_SUBPIXEL);
    for (unsigned int i = 0; i < 18; ++i) assert(dest[i] == (i < 9 ? 31 : 127));
    return 0;
}
