#ifndef FM_FILMS_H
#define FM_FILMS_H

#include <stdbool.h>
#include "fm_event.h"
#include "fm_film_engine.h"

/* The registry of films (README.md): the camera's own, built in, from the SD
 * card or provided by a feature. A film id is valid while the camera runs. Its
 * identity, the canonical name or an SD card film's file name, is what is
 * saved and exchanged. */

#define FM_FILMS_LABEL 28       /* with the terminator */
#define FM_FILMS_IDENTITY 32
#define FM_FILMS_LINES 3
#define FM_FILMS_LINE 41
#define FM_FILMS_CAPACITY 64u   /* films installed at once */
#define FM_FILMS_ID_LIMIT 256u  /* ids are below this */

typedef enum { FM_FILMS_STOCK, FM_FILMS_BUILT_IN, FM_FILMS_SD_CARD, FM_FILMS_PROVIDED } FM_FilmSource;
typedef enum { FM_FILMS_TONE_UNKNOWN, FM_FILMS_COLOR, FM_FILMS_MONOCHROME } FM_FilmTone;

/* A copy; nothing in it points into the registry. */
typedef struct {
    FM_FilmId id;
    FM_FilmSource source;
    FM_FilmTone tone;             /* unknown for an SD card film that does not say */
    bool hidden;
    bool starts_hidden;           /* until the user chooses (FM_Films_setHidden) */
    bool fixed;                   /* the camera's lists need it: it cannot be hidden */
    bool stills_only;             /* movies cannot develop it */
    unsigned int group;           /* films of one number, below 256, are one row of the camera's lists, hidden and shown
                                   * together: a film with its filters. 0: a row of its own */
    unsigned int place;               /* films are listed by ascending place, then in the order of their sets */
    unsigned int icon;                /* the film whose artwork it shows */
    unsigned int artwork;             /* that artwork beside a list row, as the camera's menus name it; 0 for none */
    unsigned int caption;             /* the camera's own text for a chosen film, as its menus name it; 0: use label */
    char identity[FM_FILMS_IDENTITY];
    char label[FM_FILMS_LABEL];
    char row[FM_FILMS_LABEL];     /* what its row is called; empty: its label */
    unsigned int line_count;
    unsigned short lines[FM_FILMS_LINES][FM_FILMS_LINE];
} FM_Film;

typedef enum { FM_FILMS_FOUND, FM_FILMS_ABSENT, FM_FILMS_NOT_YET_KNOWN } FM_FilmFind;
typedef enum { FM_FILMS_DONE, FM_FILMS_ALREADY, FM_FILMS_REFUSED, FM_FILMS_FULL, FM_FILMS_LATER } FM_FilmsResult;

/* The list, in picker order: color films, then monochrome; an SD card film
 * says which it joins. */
typedef enum {
    FM_FILMS_OFFERED,             /* installed and not hidden */
    FM_FILMS_INSTALLED,
    FM_FILMS_ROWS,                /* the first installed film of every row of the camera's lists */
    FM_FILMS_FOR_MOVIES           /* offered, and movies can develop it */
} FM_FilmsView;
unsigned int FM_Films_count(FM_FilmsView);
bool FM_Films_at(FM_FilmsView, unsigned int position, FM_FilmId *film);
/* A changed list has a new revision. */
unsigned int FM_Films_revision(void);
struct FM_FilmsChanged { unsigned int revision; };
FM_EVENT(FM_FilmsChanged, FM_EVENT_TASK, "the task that changed the list", FM_EVENT_MAY_SCHEDULE, 0);

/* By canonical name, alias or file name. An unknown name is not a default
 * film; until the SD card has been read it is not yet known. *film is also set
 * for a canonical name whose film is absent. */
FM_FilmFind FM_Films_find(const char *identity, FM_FilmId *film);
bool FM_Films_describe(FM_FilmId film, FM_Film *description);
/* The id a spelling names, installed or not, or -1. */
int FM_Films_lookup(const char *identity);
/* The canonical spelling, or an installed SD card film's file name. */
bool FM_Films_identity(FM_FilmId film, char identity[FM_FILMS_IDENTITY]);

/* A set of films a feature or a service adds. The registry asks the set each
 * time and keeps nothing of a film but its id and place. The set lives as long
 * as the image. */
typedef struct FM_FilmSet {
    FM_FilmSource source;
    unsigned int (*count)(void);
    bool (*describe)(unsigned int index, FM_Film *);
    /* The look of one of its films; FM_FILM_STOCK when the camera develops it
     * or it is not this set's. Called while a picture develops: no blocking.
     * look is NULL when only the answer is asked for. */
    FM_FilmAnswer (*look)(FM_FilmId, const FM_FilmDevelopment *, FM_FilmLook *look);
    struct FM_FilmSet *next;      /* the registry's */
} FM_FilmSet;
FM_FilmsResult FM_Films_provide(FM_FilmSet *);
/* Development stops using its films at once; the saved choice stays saved. */
FM_FilmsResult FM_Films_withdraw(FM_FilmSet *);
/* The films of a provided set changed. */
void FM_Films_publish(void);

/* The SD card's films are known. Without a call the registry knows all it
 * will know. */
void FM_Films_setReady(bool ready);
bool FM_Films_ready(void);

/* Hide a film and its group from the offered list. Refused for the last row
 * offered and for a fixed film. The film in effect stays in effect. */
FM_FilmsResult FM_Films_hide(FM_FilmId film, bool hidden);
bool FM_Films_canHide(FM_FilmId film);
bool FM_Films_hidden(FM_FilmId film);
/* Every film of its row is hidden, whether or not hiding is suspended. */
bool FM_Films_rowHidden(FM_FilmId film);
/* The whole hidden set at once, bit n for film n, as saved settings give it:
 * also films that are not installed. NULL: the films that start hidden. No
 * film is hidden before the first call. If nothing would be offered, the
 * first installed film is. */
void FM_Films_setHidden(const unsigned int films[FM_FILMS_ID_LIMIT / 32]);
/* The set to save. False while the films that start hidden stand. */
bool FM_Films_hiddenSet(unsigned int films[FM_FILMS_ID_LIMIT / 32]);
/* While `film` is hidden, `by` develops in its place, if it is installed. */
FM_FilmsResult FM_Films_substitute(FM_FilmId film, FM_FilmId by);
/* While suspended every film is offered; the hidden set is kept. */
void FM_Films_suspendHiding(bool suspended);
/* The film a stored value develops with, after hiding and substitutes. */
FM_FilmId FM_Films_developed(FM_FilmId film);
/* The look of a film, for a preview made from it. */
FM_FilmAnswer FM_Films_look(FM_FilmId film, FM_FilmPurpose, FM_FilmLook *look);

/* The film for stills. The camera's own setting holds it; the service that
 * owns the setting says how to read and set it. */
typedef struct {
    bool (*read)(FM_FilmId *film);
    bool (*apply)(FM_FilmId film);
    /* Where the camera's setting cannot hold every film: the film a
     * development's stored value stands for, false for the camera's own. Without
     * it a stored value is a film id. Called while a picture develops. */
    bool (*film_for)(const FM_FilmDevelopment *, FM_FilmId *film);
} FM_FilmSetting;
bool FM_Films_setSetting(const FM_FilmSetting *);
/* A film not yet known, or absent, is remembered and applied when it arrives;
 * FM_FILMS_LATER says so. On the UI task. */
FM_FilmsResult FM_Films_choose(const char *identity);
FM_FilmsResult FM_Films_chooseFilm(FM_FilmId film);
bool FM_Films_chosen(FM_FilmId *film);   /* or the one waited for, by id when it is known */
bool FM_Films_inEffect(FM_FilmId *film);

/* The film for movies. The requester of the highest priority that answers
 * wins; none leaves the camera's own. */
typedef struct FM_FilmMovieRequest {
    unsigned int priority;
    /* True with *film for a choice of its own; the camera's film is `stored`. */
    bool (*select)(unsigned int stored, FM_FilmId *film);
    /* Optional: a menu must not offer the choice now, and what its row reads
     * meanwhile. */
    bool (*blocked)(void);
    const char *blocked_text;
    struct FM_FilmMovieRequest *next; /* the registry's */
} FM_FilmMovieRequest;
/* Refused when its priority is taken. */
FM_FilmsResult FM_Films_requestMovie(FM_FilmMovieRequest *);
/* The blocking request, NULL while a menu can offer the choice. */
const FM_FilmMovieRequest *FM_Films_movieBlocked(void);
/* A requester's answers changed. FM_FilmMovieRequestChanged follows. */
void FM_Films_movieRequestChanged(void);
FM_NOTICE_EVENT(FM_FilmMovieRequestChanged, FM_EVENT_TASK, "the task that changed the answer", FM_EVENT_MAY_SCHEDULE, 0);
/* The film movies use for the camera's stored value; false leaves it. A film
 * movies cannot develop is PROVIA. */
bool FM_Films_movieFilm(unsigned int stored, FM_FilmId *film);

#endif
