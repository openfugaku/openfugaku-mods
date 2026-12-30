#ifndef FM_FILM_LOOK_EXR2_H
#define FM_FILM_LOOK_EXR2_H

#include <stdbool.h>
#include "../../../include/fm_film_recipe_data.h"

/* EXR II: the content of the film stage's builders and gain table. */
struct FM_FilmLook {
    struct film_recipe recipe;
    unsigned short maker_code;    /* the MakerNote FilmMode of a still of this film, set with a busy answer too */
    bool ported;            /* an X100VI film: its still words, WB SHIFT words and carried gain row */
    bool monochrome_detail; /* ACROS: its own detail, demosaic and one step less NOISE REDUCTION */
    bool working_codes;     /* a still leaves its stage in Adobe RGB working codes */
};

#endif
