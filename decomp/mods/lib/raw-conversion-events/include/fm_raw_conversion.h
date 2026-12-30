/* Playback RAW CONVERSION events (../../event/README.md). */
#ifndef FM_RAW_CONVERSION_H
#define FM_RAW_CONVERSION_H

#include "fm_event.h"

/* Emitted on the UI task each time RAW CONVERSION opens, after playback has
 * parsed the RAF it converts and before its list is drawn: subscribers reset
 * their RAW CONVERSION rows to that shot's settings. */
struct FM_PictureSource;
struct FM_RawConversionOpened {
    unsigned int count;
    const struct FM_PictureSource *source; /* Borrowed for the delivery on X70. */
};
FM_EVENT(FM_RawConversionOpened, FM_EVENT_TASK, "emitter locks", 0, 0);

/* A mode exit or a rejected selection invalidates the edited settings even
 * when stock keeps its rows and skips the initialization callback. */
struct FM_RawConversionInvalidated { unsigned int revision; };
FM_EVENT(FM_RawConversionInvalidated, FM_EVENT_TASK, "emitter locks", 0, 0);

#endif
