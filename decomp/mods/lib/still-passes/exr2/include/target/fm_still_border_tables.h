#ifndef FM_STILL_BORDER_TABLES_H
#define FM_STILL_BORDER_TABLES_H

#include "../../../include/fm_still_run_events.h"
#include "fm_border_print.h"

/* The letters are linked; the inversion's tables are packed (workers/border.c).
 * How core 1 shared its rows is known when the run has finished. */
void FM_StillBorderRunFinished(const struct FM_StillRunFinished *);

#define FM_STILL_HAS_NEGATIVE 1
#define FM_StillBorderPrint() (&FM_Border_edge_font)
#define FM_STILL_BORDER_ALSO(name) FM_ON(FM_StillRunFinished, FM_StillBorderRunFinished)

#endif
