#include <stddef.h>
#include <string.h>
#include "registry.h"
#include "fm_film_names.h"
#include "target/fm_film_look.h"

FM_EVENT_DEFINE(FM_FilmsChanged);

static FM_FilmSet *sets;
static unsigned char group[FM_FILMS_CAPACITY];    /* of FM_Films_list.films[n] */
struct FM_FilmsList FM_Films_list;

static struct FM_FilmIds stills_only, fixed;
static volatile unsigned int revision;
static bool waiting_for_sd_card;

static enum { NONE_HIDDEN, START_HIDDEN, CHOSEN_HIDDEN } hiding;
static struct { unsigned char film, by; } substitutes[8];
static unsigned int substitute_count;

static const FM_FilmSetting *setting;
static char wanted[FM_FILMS_IDENTITY];      /* chosen before its film arrived */

static bool has(const struct FM_FilmIds *set, FM_FilmId film)
{
    return film < FM_FILMS_ID_LIMIT && (set->words[film / 32] >> (film % 32) & 1u);
}

static void put(struct FM_FilmIds *set, FM_FilmId film, bool in)
{
    if (in)
        set->words[film / 32] |= 1u << (film % 32);
    else
        set->words[film / 32] &= ~(1u << (film % 32));
}

static bool is_hidden(FM_FilmId film)
{
    return has(&FM_Films_list.hidden, film);
}

bool FM_Films_hidden(FM_FilmId film)
{
    return !FM_Films_list.suspended && is_hidden(film);
}

/* Whether FM_Films_list.films[place] is in the row of `film`, whose group is `of`. */
static bool in_row(unsigned int place, FM_FilmId film, unsigned int of)
{
    return FM_Films_list.films[place] == film || (of && group[place] == of);
}

static unsigned int group_of(FM_FilmId film)
{
    unsigned int i;
    for (i = 0; i < FM_Films_list.count; ++i)
        if (FM_Films_list.films[i] == film)
            return group[i];
    return 0;
}

bool FM_Films_rowHidden(FM_FilmId film)
{
    const unsigned int of = group_of(film);
    unsigned int i;
    for (i = 0; i < FM_Films_list.count; ++i)
        if (in_row(i, film, of) && !is_hidden(FM_Films_list.films[i]))
            return false;
    return is_hidden(film);
}

bool FM_Films_canHide(FM_FilmId film)
{
    const unsigned int of = group_of(film);
    unsigned int i;
    if (film >= FM_FILMS_ID_LIMIT || has(&fixed, film))
        return false;
    if (FM_Films_rowHidden(film))
        return true;
    for (i = 0; i < FM_Films_list.count; ++i)
        if (!in_row(i, film, of) && !is_hidden(FM_Films_list.films[i]))
            return true;
    return false;
}

static bool find_entry(FM_FilmId film, FM_Film *out)
{
    const FM_FilmSet *set;
    for (set = sets; set; set = set->next) {
        unsigned int index, count = set->count();
        for (index = 0; index < count; ++index)
            if (set->describe(index, out) && out->id == film)
                return true;
    }
    return false;
}

bool FM_Films_describe(FM_FilmId film, FM_Film *description)
{
    if (!find_entry(film, description))
        return false;
    description->hidden = FM_Films_hidden(film);
    return true;
}

bool FM_Films_identity(FM_FilmId film, char identity[FM_FILMS_IDENTITY])
{
    FM_Film found;
    const char *canonical = film < FM_FILMS_ID_LIMIT ? FM_FilmNames_name((int)film) : NULL;
    if (canonical) {
        strcpy(identity, canonical);
        return true;
    }
    if (!find_entry(film, &found))
        return false;
    memcpy(identity, found.identity, FM_FILMS_IDENTITY);
    return true;
}

int FM_Films_lookup(const char *identity)
{
    FM_FilmId film = FM_FILMS_ID_LIMIT;
    return FM_Films_find(identity, &film) == FM_FILMS_FOUND || film != FM_FILMS_ID_LIMIT ? (int)film : -1;
}

FM_FilmFind FM_Films_find(const char *identity, FM_FilmId *film)
{
    const FM_FilmSet *set;
    int canonical = FM_FilmNames_lookup(identity);
    FM_Film entry;
    if (canonical >= 0) {
        *film = (FM_FilmId)canonical;
        return find_entry(*film, &entry) ? FM_FILMS_FOUND : FM_FILMS_ABSENT;
    }
    for (set = sets; set; set = set->next) {
        unsigned int index, count = set->count();
        for (index = 0; index < count; ++index)
            if (set->describe(index, &entry) &&
                FM_FilmNames_match(identity, entry.identity, FM_FilmSpelling_Filename)) {
                *film = entry.id;
                return FM_FILMS_FOUND;
            }
    }
    return waiting_for_sd_card ? FM_FILMS_NOT_YET_KNOWN : FM_FILMS_ABSENT;
}

static void rebuild(void)
{
    static unsigned int place[FM_FILMS_CAPACITY];
    const FM_FilmSet *set;
    unsigned int at, n = 0;
    FM_Film entry;
    for (set = sets; set; set = set->next) {
        unsigned int index, count = set->count();
        for (index = 0; index < count && n < FM_FILMS_CAPACITY; ++index) {
            if (!set->describe(index, &entry) || entry.id >= FM_FILMS_ID_LIMIT)
                continue;
            for (at = n++; at && place[at - 1] > entry.place; --at) {
                place[at] = place[at - 1];
                FM_Films_list.films[at] = FM_Films_list.films[at - 1];
                group[at] = group[at - 1];
            }
            place[at] = entry.place;
            FM_Films_list.films[at] = (unsigned char)entry.id;
            group[at] = (unsigned char)entry.group;
            put(&stills_only, entry.id, entry.stills_only);
            put(&fixed, entry.id, entry.fixed);
            put(&FM_Films_list.starts_hidden, entry.id, entry.starts_hidden);
        }
    }
    FM_Films_list.count = n;
    if (hiding == START_HIDDEN)
        FM_Films_list.hidden = FM_Films_list.starts_hidden;
}

bool FM_Films_listed(FM_FilmId film)
{
    unsigned int i;
    for (i = 0; i < FM_Films_list.count; ++i)
        if (FM_Films_list.films[i] == film)
            return true;
    return false;
}

static bool in_view(FM_FilmsView view, unsigned int place)
{
    const FM_FilmId film = FM_Films_list.films[place];
    unsigned int i;
    switch (view) {
    case FM_FILMS_ROWS:
        for (i = 0; i < place; ++i)
            if (group[place] && group[i] == group[place])
                return false;
        return true;
    case FM_FILMS_OFFERED: return !FM_Films_hidden(film);
    case FM_FILMS_FOR_MOVIES: return !FM_Films_hidden(film) && !has(&stills_only, film);
    default: return true;
    }
}

bool FM_Films_at(FM_FilmsView view, unsigned int position, FM_FilmId *film)
{
    const unsigned int count = FM_Films_list.count;
    unsigned int i, n = 0;
    for (i = 0; i < count; ++i)
        if (in_view(view, i) && n++ == position) {
            *film = FM_Films_list.films[i];
            return true;
        }
    if (n || position || !count)
        return false;
    *film = FM_Films_list.films[0];    /* one film stays offered */
    return true;
}

unsigned int FM_Films_count(FM_FilmsView view)
{
    const unsigned int count = FM_Films_list.count;
    unsigned int i, n = 0;
    for (i = 0; i < count; ++i)
        n += in_view(view, i);
    return n || !count ? n : 1;
}

unsigned int FM_Films_revision(void)
{
    return revision;
}

/* The films gather from FM_BootSettings on, but whoever follows them reaches menus and drawings that
 * are loaded only at FM_BootBackground. One event then covers what came before. */
static void (*told)(void);

static void tell(void)
{
    FM_FilmsChanged_emit(&(struct FM_FilmsChanged){revision});
}

static void started(void)
{
    told = tell;
    if (revision)
        tell();
}
FM_ON(FM_BootBackground, started);

static void announce(void)
{
    ++revision;
    if (told)
        told();
}

void FM_Films_publish(void)
{
    FM_FilmId film;
    rebuild();
    if (wanted[0] && FM_Films_find(wanted, &film) == FM_FILMS_FOUND && setting && setting->apply(film))
        wanted[0] = 0;
    announce();
}

/* What movies and development ask of a film. */
static FM_FilmAnswer look_in_sets(FM_FilmId film, const FM_FilmDevelopment *development, FM_FilmLook *look)
{
    const FM_FilmSet *set;
    for (set = sets; set; set = set->next) {
        FM_FilmAnswer answer = set->look ? set->look(film, development, look) : FM_FILM_STOCK;
        if (answer != FM_FILM_STOCK)
            return answer;
    }
    return FM_FILM_STOCK;
}

FM_FilmId FM_Films_developed(FM_FilmId film)
{
    unsigned int i;
    if (!FM_Films_hidden(film))
        return film;
    for (i = 0; i != substitute_count; ++i)
        if (substitutes[i].film == film && look_in_sets(substitutes[i].by, NULL, NULL) != FM_FILM_STOCK)
            return substitutes[i].by;
    return film;
}

static FM_FilmAnswer look_source(const FM_FilmDevelopment *development, FM_FilmId *film, FM_FilmLook *look)
{
    *film = development->stored;
    if (setting && setting->film_for && !setting->film_for(development, film))
        return FM_FILM_STOCK;
    *film = FM_Films_developed(*film);
    return look_in_sets(*film, development, look);
}

FM_FilmAnswer FM_Films_look(FM_FilmId film, FM_FilmPurpose purpose, FM_FilmLook *look)
{
    return look_in_sets(film, &(FM_FilmDevelopment){.purpose = purpose, .stored = film}, look);
}

FM_FilmsResult FM_Films_provide(FM_FilmSet *set)
{
    FM_FilmSet **at = &sets;
    /* The first set registers the registry with the engine. */
    if (!sets) {
        (void)FM_FilmEngine_setLookSource(look_source);
        (void)FM_FilmEngine_setMovieSource(FM_Films_movieFilm);
    }
    /* By source, so that a set provided late keeps its place. */
    while (*at && (*at)->source <= set->source) {
        if (*at == set)
            return FM_FILMS_ALREADY;
        at = &(*at)->next;
    }
    set->next = *at;
    *at = set;
    FM_Films_publish();
    return FM_FILMS_DONE;
}

FM_FilmsResult FM_Films_withdraw(FM_FilmSet *set)
{
    FM_FilmSet **at;
    for (at = &sets; *at; at = &(*at)->next)
        if (*at == set) {
            /* set->next stays valid for a reader that is on this set. */
            *at = set->next;
            FM_Films_publish();
            return FM_FILMS_DONE;
        }
    return FM_FILMS_REFUSED;
}

void FM_Films_setReady(bool ready)
{
    waiting_for_sd_card = !ready;
}

bool FM_Films_ready(void)
{
    return !waiting_for_sd_card;
}

FM_FilmsResult FM_Films_hide(FM_FilmId film, bool hide)
{
    const unsigned int of = group_of(film);
    unsigned int i;
    bool already = is_hidden(film) == hide;
    if (film >= FM_FILMS_ID_LIMIT)
        return FM_FILMS_REFUSED;
    for (i = 0; i < FM_Films_list.count; ++i)
        already &= !in_row(i, film, of) || is_hidden(FM_Films_list.films[i]) == hide;
    if (already)
        return FM_FILMS_ALREADY;
    if (hide && !FM_Films_canHide(film))
        return FM_FILMS_REFUSED;
    hiding = CHOSEN_HIDDEN;
    put(&FM_Films_list.hidden, film, hide);
    for (i = 0; i < FM_Films_list.count; ++i)
        if (in_row(i, film, of))
            put(&FM_Films_list.hidden, FM_Films_list.films[i], hide);
    announce();
    return FM_FILMS_DONE;
}

void FM_Films_setHidden(const unsigned int films[FM_FILMS_ID_LIMIT / 32])
{
    memcpy(FM_Films_list.hidden.words, films ? films : FM_Films_list.starts_hidden.words, sizeof FM_Films_list.hidden.words);
    hiding = films ? CHOSEN_HIDDEN : START_HIDDEN;
    announce();
}

bool FM_Films_hiddenSet(unsigned int films[FM_FILMS_ID_LIMIT / 32])
{
    memcpy(films, FM_Films_list.hidden.words, sizeof FM_Films_list.hidden.words);
    return hiding == CHOSEN_HIDDEN;
}

FM_FilmsResult FM_Films_substitute(FM_FilmId film, FM_FilmId by)
{
    if (film >= FM_FILMS_ID_LIMIT || by >= FM_FILMS_ID_LIMIT)
        return FM_FILMS_REFUSED;
    if (substitute_count == sizeof substitutes / sizeof substitutes[0])
        return FM_FILMS_FULL;
    substitutes[substitute_count].film = (unsigned char)film;
    substitutes[substitute_count].by = (unsigned char)by;
    ++substitute_count;
    return FM_FILMS_DONE;
}

void FM_Films_suspendHiding(bool suspend)
{
    if (FM_Films_list.suspended == suspend)
        return;
    FM_Films_list.suspended = suspend;
    announce();
}

bool FM_Films_setSetting(const FM_FilmSetting *owner)
{
    if (setting && setting != owner)
        return false;
    setting = owner;
    return true;
}

FM_FilmsResult FM_Films_chooseFilm(FM_FilmId film)
{
    FM_Film entry;
    if (!setting || !find_entry(film, &entry) || !setting->apply(film))
        return FM_FILMS_REFUSED;
    wanted[0] = 0;
    return FM_FILMS_DONE;
}

FM_FilmsResult FM_Films_choose(const char *identity)
{
    FM_FilmId film;
    size_t length = strlen(identity);
    if (FM_Films_find(identity, &film) == FM_FILMS_FOUND)
        return FM_Films_chooseFilm(film);
    if (!length || length >= sizeof wanted)
        return FM_FILMS_REFUSED;
    memcpy(wanted, identity, length + 1);
    return FM_FILMS_LATER;
}

bool FM_Films_chosen(FM_FilmId *film)
{
    if (wanted[0] && FM_Films_find(wanted, film) != FM_FILMS_NOT_YET_KNOWN)
        return true;
    return setting && setting->read(film);
}

bool FM_Films_inEffect(FM_FilmId *film)
{
    if (!setting || !setting->read(film))
        return false;
    *film = FM_Films_developed(*film);
    return true;
}
