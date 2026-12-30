#ifndef FM_STILL_BORDER_TABLES_H
#define FM_STILL_BORDER_TABLES_H

/* The inversion's tables are linked, and so are the letters, except on a
 * target that links them packed and says so in its card_compile_defines, with
 * which a feature is compiled: held/dram/border.c keeps them on the heap while the user or RANDOM EFFECTS wants them. */
#define FM_STILL_HAS_NEGATIVE 1
#ifdef XPP_STILL_PRINT_ON_HEAP
#include "../xpp_shuffle.h"
void FM_StillBorderNextLook(const struct FM_XppNextLookDrawn *next);
#define FM_STILL_BORDER_ALSO(name) FM_ON(FM_XppNextLookDrawn, FM_StillBorderNextLook)
#else
#include "fm_border_print.h"
#define FM_StillBorderPrint() (&FM_Border_edge_font)
#define FM_StillBorderHold(tables) ((void)(tables), true)
#define FM_StillBorderRelease(tables) ((void)(tables))
#define FM_StillBorderChosen(print) ((void)(print))
#define FM_STILL_BORDER_ALSO(name) _Static_assert(1, #name)
#endif

#endif
