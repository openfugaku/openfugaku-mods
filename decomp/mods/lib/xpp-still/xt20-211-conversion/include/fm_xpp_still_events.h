#ifndef FM_XPP_STILL_EVENTS_H
#define FM_XPP_STILL_EVENTS_H

#include "fm_event.h"

/* A RAW conversion session restored its saved LUT fingerprint. */
struct FM_RawConversionRestore {
    unsigned int fingerprint;
};
FM_EVENT(FM_RawConversionRestore, FM_EVENT_TASK, "raw conversion init task", 0, 0);

/* The capture fingerprint of a still record, when the film table pass is linked. */
struct FM_XppFilmTableCaptureFingerprintAsked {
    const unsigned char *shot;
    unsigned int *fingerprint;
    int *answered;
};
FM_EVENT(FM_XppFilmTableCaptureFingerprintAsked, FM_EVENT_TASK, "still capture metadata task", 0, 0);

/* The RAW editor's FILM EFFECTS request changed. */
FM_NOTICE_EVENT(FM_RawEffectsRequestChanged, FM_EVENT_TASK, "UI task between conversions", 0, 0);

#endif
