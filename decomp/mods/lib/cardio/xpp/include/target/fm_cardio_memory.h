#ifndef FM_CARDIO_MEMORY_TARGET_H
#define FM_CARDIO_MEMORY_TARGET_H

#include "fm_mod_declarations.h"
#include "x70mod.h"

/* Stock moves whole cache lines, so a buffer shares none with other variables. No SD card is read before late
 * start, so a body with a retained bulk region keeps the buffers there, off its SD card data region. */
#define FM_CARDIO_JOB_MEMORY X70_SHARED
#define FM_CARDIO_BUFFER_MEMORY X70_DATA_REGION_LATE(cardio_buffer) __attribute__((aligned(64)))

#endif
