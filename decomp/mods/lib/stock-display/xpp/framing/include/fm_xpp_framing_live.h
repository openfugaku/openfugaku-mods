#ifndef FM_XPP_FRAMING_LIVE_H
#define FM_XPP_FRAMING_LIVE_H

struct FM_XppFramingRect {
    int left, top, width, height;
};
struct FM_XppFramingAspect {
    unsigned short width, height;
};

/* What a page that covers stock's shooting display draws outside the picture, for the picked
 * proportion or, with null, the committed one. Returns 0 for nothing, 1 for black, 2 for
 * semi-transparent and 3 for a white line. */
int FM_XppFraming_liveSurround(const struct FM_XppFramingAspect *picked, int width, int height,
                              struct FM_XppFramingRect areas[4]);

#endif
