#ifndef FM_FILM_CONTRIBUTION_H
#define FM_FILM_CONTRIBUTION_H

#include <stdbool.h>
#include "fm_event.h"

/* A feature that changes one stage of a development and is not a film. The
 * engine builds its own copy of the stage from the look, then hands it to each
 * contribution of that stage in ascending order. */

typedef enum {
    FM_FILM_STAGE_LEVELS, /* the settings a stage is built from */
    FM_FILM_STAGE_COLOR,  /* levels.color again, as an added film's still stage applies it */
    FM_FILM_STAGE_GAIN,   /* the camera's own brightness gain table */
    FM_FILM_STAGE_BANDS,  /* the luma band record */
    FM_FILM_STAGE_CURVE   /* the tone curve */
} FM_FilmStage;

typedef struct {
    int highlight, shadow; /* half steps */
    unsigned int color;            /* chroma level, 128 at COLOR 0 */
    bool strong_range;         /* D RANGE PRIORITY STRONG replaces HIGHLIGHT and SHADOW */
    bool toned;                /* a monochrome film that develops in color */
    bool converts;             /* the pass that renders the film also takes its codes to the picture's color space */
} FM_FilmLevels;

/* Valid for the call. Only the pointers of the stage are set. */
typedef struct {
    void *development;    /* the generation's own settings of this development */
    unsigned int film;        /* the film value the engine develops */
    bool added;           /* its look came from the look source */
    FM_FilmLevels *levels;
    unsigned short *gain;       /* the generation's number of controls, 512 = x1 */
    unsigned char *bands;       /* the generation's own record */
    unsigned char *segments;    /* 9 segment widths, */
    unsigned short *points;     /* and their 28 u14 points */
} FM_FilmStageEdit;

typedef struct FM_FilmContribution {
    FM_FilmStage stage;
    unsigned int order;       /* FM_FILM_ORDER_* */
    void (*edit)(const FM_FilmStageEdit *);
    struct FM_FilmContribution *next; /* the engine's */
} FM_FilmContribution;

enum { FM_FILM_ORDER_TABLES = 5, FM_FILM_ORDER_TONE = 10, FM_FILM_ORDER_RANGE = 20, FM_FILM_ORDER_TONING = 30 };

/* The contribution is the caller's and lives as long as the image. */
void FM_FilmEngine_contribute(FM_FilmContribution *);

/* Declare one at file scope:
 *     FM_FILM_CONTRIBUTION(range_gain, FM_FILM_STAGE_GAIN, FM_FILM_ORDER_RANGE, edit_gain);  */
#define FM_FILM_CONTRIBUTION(name, STAGE, ORDER, function) \
    static FM_FilmContribution fm_film_contribution_##name = { .stage = (STAGE), .order = (ORDER), .edit = (function) }; \
    static void fm_film_contribute_##name(void) { FM_FilmEngine_contribute(&fm_film_contribution_##name); } \
    FM_ON(FM_BootScreenOn, fm_film_contribute_##name)

#endif
