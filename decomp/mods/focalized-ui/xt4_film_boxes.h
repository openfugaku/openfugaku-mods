#ifndef FOCALIZED_XT4_FILM_BOXES_H
#define FOCALIZED_XT4_FILM_BOXES_H

#include "LivePicker.h"

/* The box of film `key`, a row key of the body's FILM SIMULATION list. Only a body with colored film names defines
 * it (xt4_film_boxes.c). */
extern const struct Focal_PickerBox *Focalized_xppFilmBox(unsigned int key) __attribute__((weak));

#endif
