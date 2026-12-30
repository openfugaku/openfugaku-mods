#include "film_sims.h"
#include "fm_film_names.h"
#include "fm_still_film.h"
#if FILM_TARGET_X70
#include "film_icon_packs.h"
#endif
#include "x70mod.h"

unsigned int film_catalog_count(void)
{
    unsigned int n=0;
    while (n < FILM_CHOICE_CAPACITY-1 && film_children[2*n] != FILM_CHOICE_END) ++n;
    return n;
}
static int key_id(unsigned int key)
{
    return key >= FILM_FIRST + FILM_COUNT ?
        (int)(key - FILM_FIRST - FILM_COUNT + FILM_USER_FIRST) : (int)key;
}
/* Decode the published picker key, whose row may now be a positioned card. */
int film_catalog_id(unsigned int index)
{
    if (index >= film_catalog_count()) return -1;
    return key_id(film_children[2 * index]);
}
/* Name of the film a capture used, from its selected key (film_capture_selected):
 * a card film's name or a built-in or stock film's, null when none is known. */
const char *film_capture_name(unsigned int key)
{
    int id=key_id(key);
    const struct film_user *film=film_user_find(id);
    return film ? film->name : FM_FilmNames_name(id);
}
static void answer_name(const struct FM_StillFilmNameAsked *asked)
{
    *asked->name = film_capture_name(asked->film);
}
FM_ON(FM_StillFilmNameAsked, answer_name);
int film_catalog_index(int id)
{
    unsigned int i;
    for (i=0; i<film_catalog_count(); ++i)
        if (film_catalog_id(i)==id) return i;
    return -1;
}
const char *film_catalog_label(unsigned int index)
{
    int id=film_catalog_id(index);
    const struct film_user *film=id<0 ? 0 : film_user_find(id);
    return film ? film->name : FM_FilmNames_name(id);
}
unsigned int film_catalog_resource(unsigned int index)
{
    /* The located name column of the description table (X70 word 3). */
    return index < film_catalog_count() ?
        film_record_tables[FILM_DESCRIPTION_TABLE][FILM_RECORD_WORDS*index+FILM_NAME_WORD] : 0;
}
unsigned int film_catalog_value_resource(unsigned int index)
{
    /* Same word the stock shooting-menu row reads for its current value. */
    return index < film_catalog_count() ? film_record_tables[FILM_SHOOTING_TABLE][FILM_RECORD_WORDS*index] : 0;
}
unsigned int film_catalog_stock_value_resource(int id)
{
    unsigned int i;
    if (id < 0) return 0;
    for (i = 0; i < FILM_STATIC_CHOICES; ++i)
        if (film_static_order[i] == (unsigned int)id)
            return film_static_stock_value_resources[i];
    return 0;
}
/* Picker badge of a film identity (stock/built-in enums,
 * card ids), whether or not the picker lists it now (HIDE FILMS). */
unsigned int film_identity_icon(int id)
{
    const struct film_user *film=id<0 ? 0 : film_user_find((unsigned int)id);
    unsigned int k;
    if (id < 0) return 0;
    if (film) {
#if FILM_TARGET_X70
        unsigned int slot = (unsigned int)(film - film_users.films);
        unsigned int icon = film_icon_monogram_id(slot, 0);
        return icon ? icon : film->icon_picker;
#else
        return film->icon_picker;
#endif
    }
    for (k = 0; k < FILM_STATIC_CHOICES; ++k)
        if ((int)film_static_order[k] == id) return film_static_icons[k];
    return 0;
}
unsigned int film_catalog_icon(unsigned int index)
{
    return film_identity_icon(film_catalog_id(index));
}

/* Parent-row value icons (shooting menu word 0) are vector artwork, which the
 * native tree places right-aligned only when its owner says so. */
int x70_resources_tree_value_icon(unsigned int id)
{
    unsigned int k;
    for (k = 0; k < FILM_STATIC_CHOICES; ++k)
        if (film_static_icons[k] == id) return 1;
    for (k = 0; k < film_users.count; ++k)
#if FILM_TARGET_X70
        if (film_users.films[k].icon_picker == id || film_icon_monogram_id(k, 0) == id) return 1;
#else
        if (film_users.films[k].icon_picker == id) return 1;
#endif
    return 0;
}
