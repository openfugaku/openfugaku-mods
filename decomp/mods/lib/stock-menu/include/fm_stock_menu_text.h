#ifndef FM_STOCK_MENU_TEXT_H
#define FM_STOCK_MENU_TEXT_H

/* What stock writes beside a row whose value it composes as a text in its
 * own code, where a body's catalog can ask stock for it (the X-Processor 5
 * catalog: TONE CURVE's "H 0  S 0", MONOCHROMATIC COLOR's "WC  0MG  0").
 *
 * 1: *text is stock's own text, in stock's memory, composed by stock's own
 * routine from the settings in use; it holds until the next call and is not
 * to be kept. 0: the row has no such text (its value is a choice's, see
 * FM_StockMenu_rowValue). -1: a null argument. UI task only: the routine
 * writes the buffer stock's menu draws from. */

#include "fm_stock_menu.h"

int FM_StockMenu_rowText(FM_StockMenuRow row, const char **text);

/* What stock writes beside a row that opens a page of settings where its
 * own code picks it from those settings (the X-Processor 5 catalog: GRAIN
 * EFFECT's OFF, or the picture of its ROUGHNESS and SIZE together): one
 * stock text in *text or one stock artwork in *artwork, the other 0.
 * 1: found. 0: the row has none. -1: a null argument. */
int FM_StockMenu_rowSummary(FM_StockMenuRow row, FM_StockResource *text,
                            FM_StockResource *artwork);

/* Words of the body's own for row `row`'s name where stock writes the name
 * with pictures of its font that stand for words: a film's logo
 * (PROVIA/STANDARD), a volume level, an image size, or a choice stock
 * names by its artwork alone. Fujifilm's pictures are not drawn here, and a
 * caller that writes with its own font has no other way to say them.
 *
 * Also a choice that stock names by the address of a short string of its
 * own instead of a text number (a slider's "+5"): that string.
 *
 * 1: *words is the row's name in words, kept for good. 0: the body has none
 * for the row, and stock's own caption is its name (its pictures left out).
 * -1: a null argument. */
int FM_StockMenu_rowWords(FM_StockMenuRow row, const char **words);

/* Words of the body's own for a picture of stock's font that stands for
 * letters wherever stock writes it, in a name or a help text: the shutter
 * types (MS, EF, ES), which stock draws as pictures. `picture` is the
 * picture's code point (U+E000..U+F8FF). 1: *words are its letters, kept
 * for good. 0: none (a picture that is no letters, or another body). -1: a
 * null argument. */
int FM_StockMenu_pictureWords(unsigned int picture, const char **words);

#endif
