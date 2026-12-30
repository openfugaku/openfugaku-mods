#ifndef FOCALIZED_LOOK_H
#define FOCALIZED_LOOK_H

#include "fm_look.h"

struct look_key {
    signed char theme, size, place, rec, setup, play, background;
};

/* The builder is cold code: it runs when a screen opens or a setting changes,
 * and is reached through this pointer alone. */
void FM_Look_build(struct Focal_Theme *theme, const struct look_key *key);
extern void (*const FM_Look_builder)(struct Focal_Theme *, const struct look_key *);

#endif
