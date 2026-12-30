#ifndef FM_PICTURE_EFFECTS_H
#define FM_PICTURE_EFFECTS_H

#include "fm_event.h"

/* Effects drawn over the finished photo: LIGHT LEAKS, FILM BORDERS, NEGATIVE, DATE STAMP and MATTE. Photos that will be
 * combined into one cannot have them, so a series is saved without them. Each photo's MakerNote says which effects it has,
 * or which ones were left off and belong on the combined photo. */

/* The MakerNote value: a field for each effect's settings as that effect writes them, 0 when it is off. */
enum {
    FM_PICTURE_EFFECTS_STAMP = 0,    /* 6 bits */
    FM_PICTURE_EFFECTS_LEAKS = 6,    /* 5 */
    FM_PICTURE_EFFECTS_BORDERS = 11, /* 4, NEGATIVE with them */
    FM_PICTURE_EFFECTS_MATTE = 15,   /* 1 */
    FM_PICTURE_EFFECTS_FILM = 16,    /* 9: the film FILM BORDERS prints, as lib/films numbers it */
};
#define FM_PICTURE_EFFECTS_DRAWN 0xffffu      /* the fields of effects that change the photo */
#define FM_PICTURE_EFFECTS_SERIES 0x80000000u /* left off: the photo is one of a series */
#define FM_PICTURE_EFFECTS_TAG 0x1f06u        /* MakerNote, a LONG */

static inline unsigned int FM_PictureEffects_field(unsigned int value, unsigned int shift, unsigned int bits)
{
    return value >> shift & ((1u << bits) - 1u);
}

/* Is the photo being taken one of a series that will be combined? Whoever takes the series sets `*series`, with the same
 * answer from before the exposure until the photo is saved. */
struct FM_PictureSeriesAsked { int *series; };
FM_EVENT(FM_PictureSeriesAsked, FM_EVENT_TASK, "the capture path's locks", 0, 0);
int FM_PictureEffects_inSeries(void);

/* Each effect that the current settings draw over a photo adds its field to `*settings`. */
struct FM_PictureEffectsAsked { unsigned int *settings; };
FM_EVENT(FM_PictureEffectsAsked, FM_EVENT_TASK, "the MakerNote writer's locks", 0, 0);
/* The MakerNote value for the photo being taken. */
unsigned int FM_PictureEffects_value(void);

struct FM_PictureEffectsTime { unsigned short year; unsigned char month, day, hour, minute; };

/* A combined photo, packed YCbCr 4:2:2 (Y0 Y1 Cb Cr), and what its effects need to know. */
struct FM_PictureEffectsFinish {
    unsigned char *pixels;
    unsigned int width, height, pitch; /* pitch in bytes */
    unsigned int settings;             /* a photo's MakerNote value */
    const struct FM_PictureEffectsTime *taken;
    int *failed; /* set when the photo is damaged and must not be saved */
};
FM_EVENT(FM_PictureEffectsFinish, FM_EVENT_TASK, "none", 0, 0);
/* Draw the effects left off a series over the combined photo. Returns 0 when the photo must not be saved. */
int FM_PictureEffects_finish(unsigned char *pixels, unsigned int width, unsigned int height, unsigned int pitch,
                             unsigned int settings, const struct FM_PictureEffectsTime *taken);

#endif
