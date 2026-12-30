#ifndef FM_FILM_LIVE_RECIPE_H
#define FM_FILM_LIVE_RECIPE_H

struct film_user;

/* Native XPP tone geometry: 28 u14 points per channel on the standard
 * nine segments, and one 3×3 signed Q10 matrix in row-major order. */
struct FM_FilmLiveRecipe {
    short matrix[9];
    unsigned short points[3][28];
    unsigned int present;
};

enum FM_FilmStillMode {
    FM_FILM_STILL_RESIDUAL,
    FM_FILM_STILL_NEUTRAL,
    FM_FILM_STILL_HARDWARE,
};

struct FM_FilmStillRecipe {
    enum FM_FilmStillMode mode;
    unsigned int channels;
    unsigned short points[3][28];
};

/* Parse a prepared recipe with its independent still and optional live payloads.
 * A null still output selects the ordinary card-film parser. */
int FM_FilmDocument_parsePrepared(struct film_user *, const char *, int,
                         struct FM_FilmStillRecipe *, struct FM_FilmLiveRecipe *);

#endif
