#ifndef FM_CARDIO_BINDING_H
#define FM_CARDIO_BINDING_H

#define FM_CARDIO_HANDLE_LIMIT 0x100u
#define FM_CARDIO_OPEN_MAKES_FOLDERS 0
#define FM_CARDIO_CALLS_BACK_INSIDE 0
#define FM_CARDIO_CLOSES_LATE_READS 0
#define FM_CARDIO_SESSIONS_IN_JOB 1

#define FM_CARDIO_HIDES_REFUSED_WRITES 1
unsigned int FM_CardioProvider_refusedWrites(void);

#include "../../../include/fm_cardio_plain.h"

#endif
