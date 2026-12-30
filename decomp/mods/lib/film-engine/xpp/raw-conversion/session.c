/* The film of the open RAW CONVERSION. The converter's own film setting stays PROVIA under it (the picker,
 * lib/films/xt20-raw-conversion). */
#include "fm_event.h"
#include "film_xt20.h"
#include "fm_film_recipe.h"
#include "x70mod.h"
#include "../include/fm_film_xpp_private.h"

enum { PLAY = 4, NO_FILM = FM_FILM_XPP_STOCK };
extern const volatile unsigned char ui_mode;
#ifndef XPP_FILM_RAW_XE3
extern char raw_still_slot_return[];
#endif

X70_SHARED static int session = NO_FILM;

bool FM_FilmXpp_convertsRaw(void)
{
    return true;
}

bool FM_FilmXpp_isConversion(unsigned int caller)
{
#ifdef XPP_FILM_RAW_XE3
    (void)caller;           /* the X-E3 hands a conversion over by its profile owner (processing.c) */
    return false;
#else
    return ui_mode == PLAY && caller == (unsigned int)raw_still_slot_return;
#endif
}

bool FM_FilmConversion_film(FM_FilmId *film)
{
    int value = __atomic_load_n(&session, __ATOMIC_ACQUIRE);
    if (ui_mode != PLAY || value < 0)
        return false;
    *film = (FM_FilmId)value;
    return true;
}

bool FM_FilmConversion_set(FM_FilmId film)
{
    __atomic_store_n(&session, (int)film, __ATOMIC_RELEASE);
    FM_FilmXpp_conversionChanged();
    return true;
}

void FM_FilmConversion_clear(void)
{
    __atomic_store_n(&session, NO_FILM, __ATOMIC_RELEASE);
    FM_FilmXpp_conversionChanged();
}

/* Set by the UI task between conversions, read by the film builders on the developer's task. Two: a new one goes
 * beside the one in use. */
static struct FM_FilmGrade grades[2] X70_DATA_REGION_LATE(film_conversion_grades);
static unsigned int active;     /* 0: none, else 1 + index */

void FM_FilmXpp_setConversionGrade(const struct FM_FilmGrade *grade)
{
    unsigned int next = 0;
    if (FM_film_look_isActive(grade)) {
        next = __atomic_load_n(&active, __ATOMIC_ACQUIRE) == 1u ? 2u : 1u;
        grades[next - 1u] = *grade;
        grades[next - 1u].developed = 0u;
    }
    __atomic_store_n(&active, next, __ATOMIC_RELEASE);
}

const struct FM_FilmGrade *FM_FilmXpp_conversionGrade(void)
{
    unsigned int index = __atomic_load_n(&active, __ATOMIC_ACQUIRE);
    return index && ui_mode == PLAY ? &grades[index - 1u] : 0;
}
