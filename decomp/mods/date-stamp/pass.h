#ifndef FM_DATE_STAMP_PASS_H
#define FM_DATE_STAMP_PASS_H

#include "fm_still_passes.h"
#include "stamp.h"

extern const FM_StillPass FM_DateStampPass;

int FM_DateStampValue(FM_StillOrigin);
void FM_DateStampReadClock(struct stamp_clock *);
bool FM_DateStampOnNegative(void);

#endif
