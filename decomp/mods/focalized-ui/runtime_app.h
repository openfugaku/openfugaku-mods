#ifndef FOCALIZED_RUNTIME_APP_H
#define FOCALIZED_RUNTIME_APP_H

#include "fm_focal_host.h"

/* Focalized UI's root, artwork and camera services for the runtime
 * (runtime_app.c), and the display clock it supplies
 * (presentation_clock_x70_110.c). */
/* Observe changes on stock frames to schedule the overlay state machine. */
void Focalized_overlayObserve(int shooting);

extern const struct FM_FocalPage Focalized_runtimeApp;
extern const struct FM_FocalClock Focalized_presentationClock;

#endif
