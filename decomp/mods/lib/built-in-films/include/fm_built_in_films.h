#ifndef FM_BUILT_IN_FILMS_H
#define FM_BUILT_IN_FILMS_H

#include <stdbool.h>

/* Add the built-in films to the camera's lists and offer them. Once, from
 * FM_BootSettings, before the camera restores a saved choice. */
void FM_BuiltInFilms_start(void);
/* While they are not offered the camera's own films develop, and a chosen
 * built-in film stays saved. */
void FM_BuiltInFilms_offer(bool offered);

#endif
