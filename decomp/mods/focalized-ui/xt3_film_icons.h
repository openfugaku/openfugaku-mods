/* The stock film icons (GVFF vector artwork, drawn by stock from icon ids) as atlas glyphs: a
 * code point of the last private-use plane stands for one icon id, and the glyph atlas takes its
 * cell from xt3_film_icons.c (x70_glyphs_artwork) instead of the font. Text carrying the glyph
 * draws the icon in the text's color, so a focused tile and a row need no extra element. */
#ifndef FOCALIZED_XT3_FILM_ICONS_H
#define FOCALIZED_XT3_FILM_ICONS_H

enum Focalized_Xt3IconStyle {
    FOCALIZED_XT3_ICON_PICKER, /* the 36x36 picker icon (record word 4), drawn at its stock size */
    FOCALIZED_XT3_ICON_BADGE,  /* the 150x42 list badge (record word 1), cropped to its ink */
    FOCALIZED_XT3_ICON_QUICK,  /* a Q tile's 80x48 art (popup record words 3 and 4), 1:1 */
};

/* Heights of the cells on a 720 wide screen (drawn larger on a finer one): the glyph size (font size) of a
 * text that draws an icon. */
#define FOCALIZED_XT3_ICON_PICKER_HEIGHT 38u
#define FOCALIZED_XT3_ICON_BADGE_HEIGHT 31u
/* The QUICK cell: draw with fontSize FOCALIZED_XT3_ICON_QUICK_HEIGHT. Every QUICK glyph keeps the
 * 80x48 box's origin (advance 80, ink offset in left/top), so a badge and a value glyph drawn at
 * one pen position stack exactly as stock draws them. A screen with finer pixels than layout units
 * draws the box larger by the same share. */
#define FOCALIZED_XT3_ICON_QUICK_WIDTH 80u
#define FOCALIZED_XT3_ICON_QUICK_HEIGHT 48u

/* The UTF-8 text (5 bytes, NUL ended) that draws stock icon `id`; 1 when written, 0 when `id`
 * is not an icon id. */
int Focalized_xt3IconGlyph(unsigned int id, enum Focalized_Xt3IconStyle style, char out[5]);

#endif
