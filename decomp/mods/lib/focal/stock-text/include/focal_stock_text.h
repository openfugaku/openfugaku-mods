#ifndef FOCAL_STOCK_TEXT_H
#define FOCAL_STOCK_TEXT_H

/* A stock text (zero-terminated UTF-16 units) as UTF-8. With icon_first nonzero, the
 * 256 private-use code points from it map to 0x00..0xff for the selected stock font.
 * At most 127 nonzero input units are accepted. Capacity includes the terminating
 * zero. Returns 1 for nonempty text, or 0 with empty output on failure. */
int Focal_StockText_decode(const unsigned short *source, char *out, unsigned int capacity,
                          unsigned int icon_first);

/* Append a resource line, including an empty line, at *used. Failure can leave an
 * appended prefix: callers composing several lines restore their own line boundary. */
int Focal_StockText_append(const unsigned short *source, char *out,
                          unsigned int capacity, unsigned int *used,
                          unsigned int icon_first);

#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
/* UTF-8 `text` past the private-use pictograms it begins with (U+E000..U+F8FF: a stock tab
 * title's mark, a film's logo), then past the slash that joins a pictogram to its words and the
 * spaces after them; `text` itself when it begins with no pictogram. */
const char *Focal_StockText_afterPictograms(const char *text);
#endif

#endif
