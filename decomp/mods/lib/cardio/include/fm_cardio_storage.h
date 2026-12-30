#ifndef FM_CARDIO_STORAGE_H
#define FM_CARDIO_STORAGE_H

#include "../../../include/fm_mod_declarations.h"

/* Card DMA buffers need exclusive cache lines. Size each buffer in
 * multiples of 64 bytes as well as aligning its starting address. */
#define FM_CARDIO_BUFFER X70_SHARED_READ __attribute__((aligned(64)))

#endif
