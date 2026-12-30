#ifndef FM_XPP_STILL_LOOKS_H
#define FM_XPP_STILL_LOOKS_H

/* The looks a chain has a place for, X(order) for each. A pass at another order
 * would never run, with a menu row and a saved setting but nothing in the
 * photograph, so it stops the build: give its order a place here first. The
 * names are fm_look_order.h's, which only a pass's own source needs. */
#define FM_XPP_STILL_LOOKS(X) \
    X(FM_LOOK_FILM_TABLE) X(FM_LOOK_COLOR) X(FM_LOOK_TONE) X(FM_LOOK_SMOOTH) X(FM_LOOK_TEXTURE) \
    X(FM_LOOK_LOCAL_CONTRAST) X(FM_LOOK_LIGHT) X(FM_LOOK_DIFFUSION) X(FM_LOOK_LEAK) X(FM_LOOK_BORDER) X(FM_LOOK_STAMP) \
    X(FM_LOOK_MATTE)
#define FM_XPP_STILL_ONE(look) + 1
enum { FM_XPP_STILL_PLACES = 0 FM_XPP_STILL_LOOKS(FM_XPP_STILL_ONE) };

#endif
