#ifndef FM_FILM_TABLES_XPP_H
#define FM_FILM_TABLES_XPP_H

/* Copy the active live film's sRGB 17^3 residual table into out (out may be
 * NULL to ask whether one applies), returning 1 when a table applies and 0
 * otherwise. Called on FM_PHASE_MAIN by the live-effects LUT composer. */
int FM_XppFilmTable_liveNodes(unsigned int out[17u * 17u * 17u], unsigned int *key_out);
/* The same for any film (a built-in one's ID or a card film's number) at a COLOR level 0..8 (4: COLOR 0). */
int FM_XppFilmTable_nodes(unsigned int film, unsigned int color, unsigned int out[17u * 17u * 17u], unsigned int *key_out);

#endif
