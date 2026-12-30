/* film_xt3_packs.h: the X-T3 FILM ICONS pack data (lib/films/xt3-packs). Every pack has, for
 * every film below, one GVFF blob (stock icon format, kind 1) per style, all const and linked
 * into the data region (FILM_XT3_PACKS_DATA_SECTION). Blobs never move, so a record's data
 * word can point at one for the life of the image. The tables are declared by the build's
 * generated film_xt3_packs.generated.c (generate.py).
 *
 * Packs (FILM_XT3_PACK_*): TILES (review set A) and FRAMES (set E). STOCK is not a pack: it is
 * the stock records' own words, which the pack switch saves before it overwrites them.
 *
 * Films, in film_xt3_pack_blobs order:
 *   0..15  the stock films, the order of film_xt3_pack_stock_ids:
 *          PROVIA, Velvia, ASTIA, CLASSIC CHROME, PRO Neg. Hi, PRO Neg. Std, ETERNA, SEPIA,
 *          MONOCHROME, MONO+Ye, MONO+R, MONO+G, ACROS, ACROS+Ye, ACROS+R, ACROS+G
 *   16..20 the added films, in lib/films/xt3-icons order (FILM_XT3_ICONS):
 *          Classic Neg., Bleach Bypass, Nostalgic Neg., REALA ACE, Neutral
 *
 * Styles (FILM_XT3_STYLE_*), the three stock record sizes:
 *   PICKER 36x36   I.Q. picker strip and Fn list (record word 4)
 *   Q      80x48   Q tile
 *   BADGE  150x42  I.Q. menu row value and picker list column (record word 1)
 */
#ifndef FILM_XT3_PACKS_H
#define FILM_XT3_PACKS_H

#include "x70mod.h"

#define FILM_XT3_PACKS 2
#define FILM_XT3_PACK_TILES 0
#define FILM_XT3_PACK_FRAMES 1

#define FILM_XT3_STYLES 3
#define FILM_XT3_STYLE_PICKER 0
#define FILM_XT3_STYLE_Q 1
#define FILM_XT3_STYLE_BADGE 2

#define FILM_XT3_PACK_STOCK_FILMS 16
#define FILM_XT3_PACK_FILMS 21
#define FILM_XT3_PACK_FIRST_ADDED 16

#define FILM_XT3_PACKS_DATA_SECTION X70_DATA_REGION(film_xt3_packs)

/* The icon's GVFF data: [pack][film][style]. Never null. */
extern const unsigned char *const film_xt3_pack_blobs[FILM_XT3_PACKS][FILM_XT3_PACK_FILMS][FILM_XT3_STYLES];

/* The stock icon resource ids (0xff000000 | index) of films 0..15, per style. The record of
 * resource id N is at icon_table + 12 * (N & 0xffffff), its data pointer at +8. Added films
 * (16..20) have none: their records are the lib/xpp-icons records
 * film_xt3_<slug>_<style>_icon (XPP_ICON_WORD). */
extern const unsigned int film_xt3_pack_stock_ids[FILM_XT3_PACK_STOCK_FILMS][FILM_XT3_STYLES];

#endif
