/* The one hook on film_slot_for_stored(slot, stored) (README.md). */
#include "x70mod.h"
#include "film_xt20.h"
#include "fm_hook.h"
#include "include/fm_film_xpp_private.h"

typedef unsigned int stock2(unsigned int, unsigned int);
void film_slot_hook_stock(void);

unsigned int FM_FilmXpp_stockSlot(unsigned int slot, unsigned int stored)
{
    return FM_ENTRY_ARGS_STOCK(film_slot_hook, stock2)(slot, stored);
}

FM_FilmDevelopment FM_FilmXpp_liveDevelopment(unsigned int stored)
{
    FM_FilmDevelopment development = {.purpose = FM_FILM_LIVE_VIEW, .stored = stored};
    FM_FilmId movie;
    if (FM_FilmXpp_inMovie() && FM_FilmEngine_askMovie(stored, &movie)) {
        development.stored = movie;
        development.purpose = FM_FILM_MOVIE;
    }
    return development;
}

/* The movie film replaces the stored value: stock processes a stock film chosen for movies, and the look source
 * answers for an added one. */
int film_slot_hook(unsigned int *args)
{
    const FM_FilmDevelopment development = FM_FilmXpp_liveDevelopment(args[1]);
    args[1] = development.stored;
    return FM_FilmXpp_selectSlot(args, development.purpose);
}
FM_HOOK_ENTRY_ARGS(film_slot_for_stored, film_slot_hook);
