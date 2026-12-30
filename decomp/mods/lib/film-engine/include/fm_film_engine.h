#ifndef FM_FILM_ENGINE_H
#define FM_FILM_ENGINE_H

#include <stdbool.h>
#include "fm_event.h"
#include "fm_film_recipe_data.h"

/* The camera's own engine develops a picture with a film's look (README.md).
 * Which films exist is lib/films' knowledge; the engine asks a look source. */

typedef unsigned int FM_FilmId;

typedef enum {
    FM_FILM_STILL, FM_FILM_LIVE_VIEW, FM_FILM_MOVIE, FM_FILM_RAW_CONVERSION
} FM_FilmPurpose;

typedef enum { FM_FILM_SRGB, FM_FILM_ADOBE_RGB } FM_FilmColorSpace;

/* What the engine is about to develop. */
typedef struct {
    FM_FilmPurpose purpose;
    unsigned int stored;               /* the stored film value */
    unsigned int bracket;              /* the frame's ordinal in a film bracket, 0 outside one */
    FM_FilmColorSpace color_space; /* the picture's own, whatever the look's codes are */
} FM_FilmDevelopment;

/* A look in the selected generation's own terms (target/fm_film_look.h).
 * Shared code copies it and never reads it. */
typedef struct FM_FilmLook FM_FilmLook;

typedef enum {
    FM_FILM_STOCK, /* the camera's own look for the stored value */
    FM_FILM_ADDED, /* *look develops */
    FM_FILM_BUSY   /* an added film whose look cannot be read now: the camera's default look stands */
} FM_FilmAnswer;

/* Which film a development uses and its look. Called from the engine's build
 * context: no blocking, no allocation, no SD card. *film is the film that
 * develops, which differs from the stored value under a substitute. look is
 * NULL when only the film is asked for. */
typedef FM_FilmAnswer (*FM_FilmLookSource)(const FM_FilmDevelopment *, FM_FilmId *film, FM_FilmLook *look);
/* Once, at start-up, before the first development. False when one is set. */
bool FM_FilmEngine_setLookSource(FM_FilmLookSource);

/* The film movies use, asked from entry into movie mode until it is left.
 * False leaves the camera's own. */
typedef bool (*FM_FilmMovieSource)(unsigned int stored, FM_FilmId *film);
bool FM_FilmEngine_setMovieSource(FM_FilmMovieSource);
/* The movie source's answer changed: publish it again. No effect outside movie mode. */
void FM_FilmEngine_refreshMovie(void);
/* The camera entered or left movie mode, after the film of the new mode was
 * published. */
struct FM_FilmMovieModeChanged { bool was_movie, movie; };
FM_EVENT(FM_FilmMovieModeChanged, FM_EVENT_TASK, "the camera's mode transition", 0, 0);

/* From now on live view and a still may develop on different cores at once,
 * each with a look of its own. Once, at start-up. */
void FM_FilmEngine_developConcurrently(void);
/* Live view is about to develop with this added film. Only where
 * FM_FilmEngine_refresh answers FM_FILM_REFRESH_UNKNOWN. */
struct FM_FilmLiveDeveloping { FM_FilmId film; };
FM_EVENT(FM_FilmLiveDeveloping, FM_EVENT_TASK, "the camera's film profile build", 0, 0);

/* The added film of a build that runs now, for code inside it: `build` is the
 * generation's own settings of the build, NULL for the caller's core's. False
 * for the camera's own film, and where the generation cannot tell. */
bool FM_FilmEngine_developing(const void *build, FM_FilmId *film);

/* How much of a look the engine develops; a still pass owes the rest. */
typedef enum { FM_FILM_DEVELOPS_NONE, FM_FILM_DEVELOPS_PART, FM_FILM_DEVELOPS_ALL } FM_FilmDevelops;
FM_FilmDevelops FM_FilmEngine_develops(const FM_FilmLook *);

/* The look of `film` changed: live view rebuilds when it is the film in
 * effect. Ask FM_FilmEngine_refreshState until it is no longer pending. */
typedef enum { FM_FILM_REFRESH_DONE, FM_FILM_REFRESH_PENDING, FM_FILM_REFRESH_UNKNOWN } FM_FilmRefresh;
FM_FilmRefresh FM_FilmEngine_refresh(FM_FilmId film);
FM_FilmRefresh FM_FilmEngine_refreshState(FM_FilmId film);

/* A look that stands in for `film`'s own until it is withdrawn. The engine
 * keeps a copy; a later call replaces it. Refresh to show it. False where the
 * generation cannot preview. */
bool FM_FilmEngine_preview(FM_FilmId film, const FM_FilmLook *look);
void FM_FilmEngine_endPreview(void);

typedef enum {
    FM_FILM_CAN_BRACKET,        /* an added film on a bracket frame */
    FM_FILM_CAN_STORE_WIDE_IDS, /* film ids wider than the camera's own field */
    FM_FILM_CAN_MOVIE,
    FM_FILM_CAN_CONVERT_RAW,
    FM_FILM_CAN_PREVIEW,
    FM_FILM_PREVIEW_IN_STILLS,  /* a still taken during a preview uses it */
    FM_FILM_CAN_RECORD_STILLS   /* fm_film_still.h answers */
} FM_FilmCapability;
bool FM_FilmEngine_supports(FM_FilmCapability);

/* The film of the open RAW CONVERSION session. False: the camera's own choice.
 * A film set here lasts until the session ends or it is cleared. */
bool FM_FilmConversion_film(FM_FilmId *film);
bool FM_FilmConversion_set(FM_FilmId film);
void FM_FilmConversion_clear(void);

/* Show a look being edited (fm_film_recipe.h) in the camera's own color and tone stages of live view, as a developed
 * photo gets it, and set *shown; its curves and mix are what those stages take. It is read until another one takes its
 * place, 0 for none, and never reaches a photo. Without an answer this camera's live build is not known, and a table
 * has to show all of it. */
struct FM_FilmGrade;
struct FM_FilmLiveGradeAsked { const struct FM_FilmGrade *grade; bool *shown; };
FM_EVENT(FM_FilmLiveGradeAsked, FM_EVENT_TASK, "the live effects' work", FM_EVENT_MAY_SCHEDULE, 0);

#endif
