#ifndef FM_COLOR_CHROME_LOOK_H
#define FM_COLOR_CHROME_LOOK_H

#include "fm_still_color.h"
#include "fm_still_film.h"
#include "x70_color_chrome_setting.h"

/* lib/films' ids. */
enum { FILM_REALA_ACE = 18, FILM_LEICA_X = 24 };

static inline bool chrome_levels_valid(int effect, int blue)
{
    return effect >= 0 && effect < X70_CHROME_LEVELS && blue >= 0 && blue < X70_CHROME_LEVELS;
}

/* The film is this look, whatever the user chose. */
static inline bool chrome_film_has_levels(const FM_StillFilm *film)
{
    return FM_STILL_COLOR_FILM_LOOKS && film->film == FILM_LEICA_X;
}

/* The look of a picture on this film at the user's levels.
 *
 * REALA ACE takes its own bank, whose OFF / OFF is the film's built-in
 * correction. A picture that still holds working codes takes the bank of the
 * X100VI's node law, which is defined on them; sRGB codes take the law fitted
 * on those. A film with a law of its own in law.json takes that one. */
static inline FM_StillColorLook chrome_look(const FM_StillFilm *film, int effect, int blue)
{
    const bool reala = film->film == FILM_REALA_ACE;
    if (chrome_film_has_levels(film))
        effect = blue = X70_CHROME_STRONG;
    return (FM_StillColorLook){
        .bank = film->working_codes ? (reala ? X70_CHROME_REALA_ACE_WORKING : X70_CHROME_ORDINARY_WORKING)
                                    : (reala ? X70_CHROME_REALA_ACE : X70_CHROME_ORDINARY),
        .family = film->recorded ? x70_chrome_film_family(film->film) : 0,
        .effect = effect, .blue = blue,
    };
}

#endif
