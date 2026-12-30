#ifndef FM_LINEAR_OSD_H
#define FM_LINEAR_OSD_H

#include <stdint.h>

struct FM_LinearOSD {
    unsigned int width, height, stride;
};

/* The secondary buffer contains at least 32 bytes. A mismatched primary
 * means the two addresses belong to different converter publications. */
int FM_LinearOSD_decode(const volatile uint8_t *header, uint64_t primary, struct FM_LinearOSD *out);

#endif
