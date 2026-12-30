/* The profile bytes the matrix hook (processing.c) and the gate read. The slot and the identity-row byte are the
 * same on every body here; the others are the target's film_profile_* fields: the X-E4's lie four bytes below the
 * X-T4's. lib/films/xt4's test_body_constants.py and test_xe4_body.py derive each from the bodies' code. */
#ifndef FILM_PROFILE_OFFSETS_H
#define FILM_PROFILE_OFFSETS_H

#include "film_engine_xp4_profile_latches_target.generated.h"

enum {
    PROFILE_SLOT = 0x5a,            /* slot byte stock's film_slot_for_stored wrote (X-T3: 0x58) */
    PROFILE_IDENTITY_ROW = 0x4a,    /* 0x18: the first matrix row is identity */
    PROFILE_SPECIAL = FILM_ENGINE_XP4_PROFILE_LATCHES_FILM_PROFILE_SPECIAL,    /* 0: normal; 1 and 2: alternate store bytes, left stock */
    PROFILE_IDENTITY_MATRIX = FILM_ENGINE_XP4_PROFILE_LATCHES_FILM_PROFILE_IDENTITY_MATRIX,    /* 7: stock emits the identity matrix */
    PROFILE_SCALE_MODE = FILM_ENGINE_XP4_PROFILE_LATCHES_FILM_PROFILE_SCALE_MODE,    /* 7: the matrix is scaled */
    PROFILE_SCALE_ON = FILM_ENGINE_XP4_PROFILE_LATCHES_FILM_PROFILE_SCALE_ON,
    PROFILE_SCALE_STEP = FILM_ENGINE_XP4_PROFILE_LATCHES_FILM_PROFILE_SCALE_STEP,
    PROFILE_SCALE_OWN = FILM_ENGINE_XP4_PROFILE_LATCHES_FILM_PROFILE_SCALE_OWN
};

#endif
