#ifndef FILM_XT20_BRACKETS_H
#define FILM_XT20_BRACKETS_H

#ifndef XPP_FILM_BRACKET_FIRST
#define XPP_FILM_BRACKET_FIRST 0x1d9u
#endif

enum {
    FILM_XT20_BRACKET_FIRST = XPP_FILM_BRACKET_FIRST,
    FILM_XT20_BRACKET_COUNT = 3
};

/* Ordinal is 1–3. Capture uses this identity only over native PROVIA. */
unsigned int FM_filmBracketIdentity(unsigned int ordinal);

#endif
