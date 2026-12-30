#ifndef FM_FILM_STILL_H
#define FM_FILM_STILL_H

#include <stdbool.h>
#include "fm_event.h"
#include "fm_film_engine.h"
#include "fm_still_passes.h"

/* What a still was developed with. A record belongs to one development. */

struct FM_FilmStillGain;

/* What the film stage left for software to do with its codes. */
typedef enum { FM_FILM_CODES_FINAL, FM_FILM_CODES_TO_SRGB, FM_FILM_CODES_ADOBE_RGB } FM_FilmCodes;

typedef struct {
    unsigned int chosen;          /* the stored film value of the picture, or an added film's id */
    unsigned int film;            /* the film that developed; 255 for a value past a byte */
    bool monochrome_detail;   /* it develops with ACROS's own detail */
    bool toned;               /* MONOCHROMATIC COLOR toned it */
    unsigned int iso_class;       /* whole stops: 0 below ISO 200, 9 at ISO 51200 */
    unsigned int noise_reduction; /* NOISE REDUCTION + 2 */
    unsigned int color_level;     /* COLOR's chroma level, 128 at COLOR 0 */
    FM_FilmColorSpace color_space;
    /* Working codes still to be taken to color_space, or kept there. */
    FM_FilmCodes codes;
    bool converts;            /* the pass that renders the film also converts them */
    /* The part of the gain stage left to software, NULL for none. Valid as
     * long as the record. */
    const struct FM_FilmStillGain *gain;
} FM_FilmStill;

/* The record of the picture being offered to the still passes. False, with
 * *still untouched, when the picture has none; no other picture's record is
 * ever returned. A second encode of the same picture finds the first's. */
bool FM_FilmStill_read(const FM_StillShot *, FM_FilmStill *still);
/* The record of the picture whose metadata is being written. */
bool FM_FilmStill_readForMetadata(FM_FilmStill *still);

/* What the next still will develop with, so a software stage can prepare its
 * tables. Delivered while live view takes its settings (development false),
 * where a subscriber looks for a change, and when a development starts. Only
 * live view's report prepares ahead: a development's still computes a table it
 * finds missing itself, so nothing long runs beside the shot. */
struct FM_FilmStillNext {
    unsigned int film;
    unsigned int color_level;
    FM_FilmCodes codes;
    const struct FM_FilmStillGain *gain; /* NULL for none; valid during delivery */
    bool development;
    const FM_FilmStill *still;    /* what a development recorded, NULL in live view; valid during delivery */
};
FM_EVENT(FM_FilmStillNext, FM_EVENT_TASK, "image pipeline build", 0, 0);

#endif
