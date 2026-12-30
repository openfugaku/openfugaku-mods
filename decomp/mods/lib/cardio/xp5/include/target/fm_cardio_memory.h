#ifndef FM_CARDIO_MEMORY_TARGET_H
#define FM_CARDIO_MEMORY_TARGET_H

#include "fm_mod_declarations.h"

/* Stock moves whole cache lines, so a buffer shares none with other variables. */
#define FM_CARDIO_JOB_MEMORY X70_SHARED
#define FM_CARDIO_BUFFER_MEMORY X70_SHARED_READ __attribute__((aligned(64)))

#endif
