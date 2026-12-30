#ifndef FM_FILM_EXR2_PRIVATE_H
#define FM_FILM_EXR2_PRIVATE_H

#include "../../include/fm_film_provider.h"
#include "../../include/fm_film_still.h"
#include "fm_film_still_exr2.h"
#include "target/fm_film_look.h"

/* develop.c: the look a film value develops a still with. */
FM_FilmAnswer FM_FilmExr2_lookOf(unsigned int stored, FM_FilmId *film, FM_FilmLook *look);

/* The X100VI's COLOR chroma levels, -4 ... +4; index 4 is COLOR 0 (128). */
extern const unsigned char film_still_color_levels[9];
#define FILM_STILL_COLOR_ZERO 4u

/* H and S in half steps, -4..8 (hs_scale.c): from neutral controls, and from
 * controls already at +2 on an axis past it; film_hs_base gives PROVIA's
 * neutral controls the row's own base gain (ratio[3]). */
void film_hs_base(unsigned short out[FM_FILM_GAIN_CONTROLS], const unsigned short ratio[4][FM_FILM_GAIN_CONTROLS]);
void film_hs_strong_scale(unsigned short out[FM_FILM_GAIN_CONTROLS], const unsigned short ratio[FM_FILM_GAIN_CONTROLS]);
void film_hs_scale(unsigned short out[FM_FILM_GAIN_CONTROLS], int h, int s,
                   const unsigned short ratio[4][FM_FILM_GAIN_CONTROLS], unsigned int split);
void film_hs_extend(unsigned short out[FM_FILM_GAIN_CONTROLS], int h, int s,
                    const unsigned short ratio[4][FM_FILM_GAIN_CONTROLS], unsigned int split);

/* The stored film of a capture stage. */
unsigned int FM_FilmExr2_captureFilm(const void *stage);

/* What each still development was made with (still_record.c).
 *
 * Stock names a photo by its capture stage: the development, the frame sink, the MakerNote and the encode all
 * carry the same struct stage_state. A record is filed under that stage when the development starts and is found by
 * it afterwards, so nothing depends on how many frames develop before one encodes. A photo without a record has
 * none: no reader is ever given another photo's. */
struct film_still_record {
    const void *stage;                  /* 0: free, or no longer its stage's latest development */
    unsigned int order;
    FM_FilmStill still;
    struct FM_FilmStillGain gain;
};

/* The development: open a record, fill still and gain, then file it under its stage. One task develops every
 * stage. */
struct film_still_record *film_still_record_open(const void *stage);
static inline void film_still_record_file(struct film_still_record *record, const void *stage)
{
    __sync_synchronize();
    *(const void *volatile *)&record->stage = stage;
}
/* The stage whose MakerNote stock is writing; its primary encode follows. */
extern const void *volatile film_still_maker_stage;
/* Before the passes of a photo that has not had them: its record is kept until the next photo's passes, and is 0
 * when its stage has none. stage 0: the MakerNote's stage. */
const struct film_still_record *film_still_encode(const void *stage);
/* Photos whose passes ran without a record, for tests. */
extern volatile unsigned int film_still_missing;

/* raw-conversion/session.c, or no-raw-conversion/session.c. */
bool FM_FilmExr2_convertsRaw(void);
/* Whether the part for movies publishes a film of its own. */
bool FM_FilmExr2_hasMovie(void);

#endif
