#ifndef FM_STILL_BORDER_TABLES_H
#define FM_STILL_BORDER_TABLES_H

#include "fm_border_print.h"

/* The letters are linked. The inversion has no tables here. */
#define FM_STILL_HAS_NEGATIVE 0
#define FM_StillBorderHold(tables) ((void)(tables), true)
#define FM_StillBorderRelease(tables) ((void)(tables))
#define FM_StillBorderChosen(print) ((void)(print))
#define FM_StillBorderPrint() (&FM_Border_edge_font)
#define FM_STILL_BORDER_ALSO(name) _Static_assert(1, #name)

#endif
