#ifndef FM_BITMAP_FONT_H
#define FM_BITMAP_FONT_H

#define FM_BITMAP_FONT_ROWS 7

/* Seven rows of a five-pixel-wide glyph, the most significant of the five
 * bits leftmost. Digits, uppercase letters, and "-%./:,()" are drawn; every
 * other byte is blank. */
const unsigned char *FM_bitmapFontRows(char c);

#endif
