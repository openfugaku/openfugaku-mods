#ifndef FM_SCREEN_XP5_PLANE_H
#define FM_SCREEN_XP5_PLANE_H

#include <stdint.h>

/* The display task lends the converted plane until the installer returns. */
void FM_Screen_overlayPlane(const uint16_t *dimensions, uint8_t *rows, uint16_t *lengths);

#endif
