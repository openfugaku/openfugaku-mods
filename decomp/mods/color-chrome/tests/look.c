/* Which bank, law and levels a picture's film makes of the user's. */
#include <assert.h>
#include "../look.h"

/* lib/color-chrome's own answer is read from the X100VI's tables: this film has a law of its own. */
enum { FILM_WITH_A_LAW = 99, ITS_FAMILY = 2 };
unsigned int x70_chrome_film_family(unsigned int film)
{
    return film == FILM_WITH_A_LAW ? ITS_FAMILY : 0;
}

static FM_StillColorLook look(FM_StillFilm film, int effect, int blue)
{
    return chrome_look(&film, effect, blue);
}

int main(void)
{
    const FM_StillFilm unknown = {.film = FM_STILL_NO_FILM};
    FM_StillColorLook got = look(unknown, X70_CHROME_WEAK, X70_CHROME_STRONG);
    assert(got.bank == X70_CHROME_ORDINARY && got.family == 0 && got.effect == X70_CHROME_WEAK &&
           got.blue == X70_CHROME_STRONG);

    got = look((FM_StillFilm){.recorded = true, .film = 0, .working_codes = true}, 0, 0);
    assert(got.bank == X70_CHROME_ORDINARY_WORKING && !x70_chrome_applies(got.bank, got.effect, got.blue));

    got = look((FM_StillFilm){.recorded = true, .film = FILM_REALA_ACE}, 0, 0);
    assert(got.bank == X70_CHROME_REALA_ACE && x70_chrome_applies(got.bank, got.effect, got.blue));
    got = look((FM_StillFilm){.recorded = true, .film = FILM_REALA_ACE, .working_codes = true}, 1, 0);
    assert(got.bank == X70_CHROME_REALA_ACE_WORKING && got.effect == 1);

    got = look((FM_StillFilm){.film = FILM_LEICA_X}, X70_CHROME_OFF, X70_CHROME_WEAK);
#if FM_STILL_COLOR_FILM_LOOKS
    assert(got.effect == X70_CHROME_STRONG && got.blue == X70_CHROME_STRONG);
#else
    assert(got.effect == X70_CHROME_OFF && got.blue == X70_CHROME_WEAK);
#endif
    assert(got.bank == X70_CHROME_ORDINARY);

    got = look((FM_StillFilm){.recorded = true, .film = FILM_WITH_A_LAW}, 1, 1);
    assert(got.bank == X70_CHROME_ORDINARY && got.family == ITS_FAMILY);

    assert(chrome_levels_valid(0, 2) && !chrome_levels_valid(-1, 0) && !chrome_levels_valid(0, X70_CHROME_LEVELS));
    return 0;
}
