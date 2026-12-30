/* The scene brightness at the autofocus area, for the half-press that is focusing. */
#ifndef FM_EXPOSURE_AF_AREA_H
#define FM_EXPOSURE_AF_AREA_H

/* The brightness the camera measured at the autofocus area for the half-press in progress, in centi-EV (100 is one
 * stop, larger is brighter) on the camera's own scale: the value its autofocus compares with its phase-detection
 * gate. Ask on the autofocus task while a half-press focuses; between half-presses the value means nothing.
 *
 * EXR II (X70, exr2/af-area): the S1 setup's corrected area metric for the request's item plus the configured
 * reference. The X-S10 3.11's S1 setup adds the same two terms before its own gate, so an X-Processor 4 provider
 * reads the same quantity. */
int FM_Exposure_afAreaBrightness(void);

#endif
