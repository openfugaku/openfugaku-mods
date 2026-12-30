#ifndef FM_CARDIO_BINDING_H
#define FM_CARDIO_BINDING_H

#define FM_CARDIO_HANDLE_LIMIT 0xffffffffu
#define FM_CARDIO_OPEN_MAKES_FOLDERS 0
#define FM_CARDIO_CALLS_BACK_INSIDE 1
#define FM_CARDIO_CLOSES_LATE_READS 1
#define FM_CARDIO_SESSIONS_IN_JOB 1
#define FM_CARDIO_PREPARES 1
int FM_CardioProvider_prepare(void);
#define FM_CARDIO_BLOCKS 1
int FM_CardioProvider_blocked(void);

#include "../../../include/fm_cardio_plain.h"

#endif
