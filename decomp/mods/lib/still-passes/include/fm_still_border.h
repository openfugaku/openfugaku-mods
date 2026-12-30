#ifndef FM_STILL_BORDER_H
#define FM_STILL_BORDER_H

#include "fm_still_feature.h"
#include "fm_film_border.h"
#include "fm_film_negative.h"

/* The large tables a frame drawn over the picture reads (lib/film-border,
 * lib/film-negative), which a generation may keep packed between pictures and
 * unpack where it has room. FM_STILL_HAS_NEGATIVE is 1 on the generations
 * with the inversion's. */
typedef enum {
    FM_STILL_BORDER_PRINT,       /* the smooth letters of the 35-TO-120 edge print */
    FM_STILL_BORDER_NEGATIVE     /* the inversion to a C-41 negative */
} FM_StillBorderTables;

/* In settle: the tables can be read until they are released, from every
 * worker. False when they cannot be had for this picture. */
bool FM_StillBorderHold(FM_StillBorderTables);
/* In cleanup, once for each that was held. */
void FM_StillBorderRelease(FM_StillBorderTables);

/* What is held, for FM_Border_draw's raster and for FM_Negative_rows. The first
 * is a macro where the letters are linked. */
const FM_BorderFont *(FM_StillBorderPrint)(void);
const struct FM_Negative_chroma *FM_StillBorderNegative(void);

/* The user's settings, after every change to them, from any task: whether
 * the edge print's letters are wanted. */
void FM_StillBorderChosen(bool print);

/* FM_STILL_BORDER_ALSO: what the generation adds to the feature's declaration
 * of its pass. */
#ifndef FM_STILL_BORDER_TABLES_H
#include "target/fm_still_border_tables.h"
#endif

#endif
