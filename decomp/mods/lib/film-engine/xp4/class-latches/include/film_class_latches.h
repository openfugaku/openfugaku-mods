/* What the parts of this film stage share (processing.c, curve-select/, curve-channels/). */
#ifndef FILM_CLASS_LATCHES_H
#define FILM_CLASS_LATCHES_H

#include "film_xe4.h"

/* The image-parameter profile (against the X-T3's: slot +0x58, film flag +0x57, alternate mode +0x13a, band mode +0x7d,
 * matrix scale +0x73/+0x96..0x98). */
enum {
    PROFILE_IDENTITY_ROW = 0x4a,    /* 0x18: the first matrix row is identity */
    PROFILE_FILM_FLAG2 = 0x4b,
    PROFILE_FILM_FLAG = 0x59,       /* 0: stock's film-independent curves and matrix */
    PROFILE_SLOT = 0x5a,            /* slot byte stock's film_slot_for_stored wrote */
    PROFILE_SCALE_MODE = 0x6f,      /* 7: the matrix is scaled */
    PROFILE_BAND_MODE = 0x79,       /* 0: the slot-keyed luma band table */
    PROFILE_SCALE_STEP = 0x92,
    PROFILE_SCALE_ON = 0x93,
    PROFILE_SCALE_OWN = 0x94,
    PROFILE_SPECIAL = 0x136,        /* 0: normal; 1 and 2: alternate cfg ids, left stock */
#ifdef XP4_FILM_PROFILE_IDENTITY
    PROFILE_IDENTITY = XP4_FILM_PROFILE_IDENTITY,   /* X-Pro3 2.00: +0x143 (film_matrix_row_read / film_chroma_build) */
#else
    PROFILE_IDENTITY = 0x144,       /* 7: stock writes identity matrix and chroma */
#endif
};

/* A tone-curve build's output: 3 curves of 31 u16 at these offsets, then the 10-byte segment header of the second
 * curve's registry record: 3,3,4,5,6,6,6,7,6,6 for every stock film but CLASSIC Neg. (1,1,2,3,4,5,6,7,7,7). A
 * recipe's knots are fitted on its base's segments. */
enum { CURVE_STRIDE = 0x3e, CURVE_HEADER = 0xba, SEGMENTS = 10 };

extern volatile unsigned int film_sims_applied, film_sims_curve_applied;

/* The recipe of the profile's last slot computation, while the profile is on its slot; else 0. */
const struct xe4_film_recipe *film_class_recipe_for(const unsigned char *profile);

/* The wired part's: does stock read the film's own matrix row, chroma row and luma bands for this profile? */
int film_class_matrix_keyed(const unsigned char *profile);
int film_class_chroma_keyed(const unsigned char *profile);
int film_class_luma_keyed(const unsigned char *profile);

#endif
