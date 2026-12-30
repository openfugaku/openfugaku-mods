#ifndef FM_HASHED_GRAIN_H
#define FM_HASHED_GRAIN_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t seed;
    bool strong, large;
} FM_GrainLook;

/* One packed Y0 Y1 Cb Cr row, y relative to the saved picture. */
void FM_Grain_row(FM_GrainLook look, uint8_t *pixels, uint32_t pairs, uint32_t y);

#endif
