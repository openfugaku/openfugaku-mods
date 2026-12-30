#ifndef FM_ASPECT_PRESETS_H
#define FM_ASPECT_PRESETS_H

/* Width, height, short caption, settings key, format name, optional.
 * Expand only the fields each consumer uses. The row number belongs to
 * the menu or settings document, never to the proportion. */
#define FM_ASPECT_17_6     17,  6, "17:6",   "17-6",   0,              0
#define FM_ASPECT_XPAN     65, 24, "65:24",  "65-24",  "TX-1 (XPAN)",  0
#define FM_ASPECT_239     239,100, "2.39:1", "2-39-1", "ANAMORPHIC",   1
#define FM_ASPECT_235      47, 20, "2.35:1", "2-35-1", "CINEMASCOPE",  0
#define FM_ASPECT_185      37, 20, "1.85:1", "1-85-1", "CINEMA",       1
#define FM_ASPECT_21_9      7,  3, "21:9",   "21-9",   0,              0
#define FM_ASPECT_16_9     16,  9, "16:9",   "16-9",   0,              0
#define FM_ASPECT_3_2       3,  2, "3:2",    "3-2",    0,              0
#define FM_ASPECT_143     143,100, "1.43:1", "1-43-1", 0,              0
#define FM_ASPECT_4_3       4,  3, "4:3",    "4-3",    0,              0
#define FM_ASPECT_5_4       5,  4, "5:4",    "5-4",    0,              0
#define FM_ASPECT_7_6       7,  6, "7:6",    "7-6",    0,              0
#define FM_ASPECT_1_1       1,  1, "1:1",    "1-1",    0,              0

/* Expand a preset before passing its fields to a fixed-arity callback. */
#define FM_ASPECT_ROW(X, ...) X(__VA_ARGS__)
#define FM_ASPECT_SKIP(...)
#define FM_ASPECT_PAIR(w, h, ...) {w, h},

/* Widest first. Fixed menus omit the editable catalog's optional rows. */
#define FM_ASPECT_ROWS(X, xpan, optional, fixed) \
    FM_ASPECT_ROW(X, FM_ASPECT_17_6) \
    FM_ASPECT_ROW(xpan, FM_ASPECT_XPAN) \
    FM_ASPECT_ROW(optional, FM_ASPECT_239) \
    FM_ASPECT_ROW(X, FM_ASPECT_235) \
    FM_ASPECT_ROW(fixed, FM_ASPECT_21_9) \
    FM_ASPECT_ROW(optional, FM_ASPECT_185) \
    FM_ASPECT_ROW(X, FM_ASPECT_16_9) \
    FM_ASPECT_ROW(X, FM_ASPECT_3_2) \
    FM_ASPECT_ROW(fixed, FM_ASPECT_143) \
    FM_ASPECT_ROW(X, FM_ASPECT_4_3) \
    FM_ASPECT_ROW(X, FM_ASPECT_5_4) \
    FM_ASPECT_ROW(X, FM_ASPECT_7_6) \
    FM_ASPECT_ROW(X, FM_ASPECT_1_1)
#define FM_ASPECT_CATALOG(X) FM_ASPECT_ROWS(X, X, X, FM_ASPECT_SKIP)
#define FM_ASPECT_DEFAULTS(X) FM_ASPECT_ROWS(X, X, FM_ASPECT_SKIP, FM_ASPECT_SKIP)
#define FM_ASPECT_XP4(X) FM_ASPECT_ROWS(X, X, FM_ASPECT_SKIP, X)

#endif
