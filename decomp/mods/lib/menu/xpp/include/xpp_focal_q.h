/* The rules one X-Processor Pro body adds to its Q menu. lib/focal/xpp-menu-model/xpp/q.c
 * reads every body's Q the same way (the stock Q table's sixteen rows, their
 * value tables, titles and artwork) and defines each of these weakly; a body's
 * own file defines the ones its stock differs in (X-T20 2.11:
 * focalized-ui/xt20_q_screen.c). */
#ifndef XPP_FOCAL_Q_H
#define XPP_FOCAL_Q_H

#include "focal_q_menu.h"

/* 1, and `out` filled, when the body draws artwork of its own for this value
 * instead of the stock record's (stock's override icons). */
int Focalized_qBodyOverride(unsigned int setting, unsigned int value,
                            struct Focalized_QArtwork out[2]);
/* Put stock's Q cursor on `tile`. */
void Focalized_qBodyFocus(unsigned int tile);
/* One native dial step of the focused tile; 1 when stock took it now. */
int Focalized_qBodyAdjust(int direction);

/* Measure the painted columns excluding the stock bounds plate. */
int FM_XppQ_artworkInk(unsigned int id, unsigned int width, unsigned int *left,
                      unsigned int *ink);
/* Measure the painted rows (top, bottom) the same way. */
int FM_XppQ_artworkRows(unsigned int id, unsigned int height, unsigned int *top,
                        unsigned int *bottom);
/* Set width and return whether the vector can draw at the requested height. */
int FM_XppQ_drawableWidth(unsigned int id, unsigned int height, unsigned int *width);
/* Copy short text without a leading stock private-use glyph. */
void FM_XppQ_copyCaption(const char *source, char *out, unsigned int capacity);

#endif
