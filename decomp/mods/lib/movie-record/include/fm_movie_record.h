/* Movie recording notices. */
#pragma once
#include "fm_event.h"

/* A movie recording has started: once per recording. Delivered on the recorder
 * task while it records, so a subscriber must not block. */
FM_NOTICE_EVENT(FM_MovieRecordStarted, FM_EVENT_TASK, "recorder task", 0, 0);

/* The recording announced by FM_MovieRecordStarted has ended and the recorder
 * is idle again, whatever ended it. Delivered once, on the recorder task, after
 * the recorder's own work for that step, so a subscriber may write files. A
 * start that never reaches recording sends neither notice. */
FM_NOTICE_EVENT(FM_MovieRecordEnded, FM_EVENT_TASK, "recorder task", FM_EVENT_MAY_BLOCK, 0);
