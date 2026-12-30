#ifndef FM_FILM_ISP_SNAPSHOT_H
#define FM_FILM_ISP_SNAPSHOT_H

#include "../../include/fm_film_editing.h"
#include "film_xt20.h"

/* The builders' side of fm_film_editing.h. */

/* As film_value: a build whose stock values belong to no stock film. */
enum { FM_FILM_ISP_NO_STOCK_FILM = 0xff };

void FM_FilmIsp_recordMatrix(unsigned int film_value, const short matrix[9]);
void FM_FilmIsp_recordChroma(unsigned int film_value, const short chroma[4]);
void FM_FilmIsp_recordCurve(unsigned int film_value, const unsigned short points[28]);
void FM_FilmIsp_recordLuma(unsigned int film_value, unsigned int luma_on,
                           const unsigned char bounds[4], const short corrections[5],
                           const unsigned short gains[5]);

/* The recipe being edited, or NULL. preview_with_recipe (optional) receives the stored flag, 0 without one. */
const struct xt20_film_recipe *FM_FilmIsp_editorOverride(int *preview_with_recipe);

#endif
