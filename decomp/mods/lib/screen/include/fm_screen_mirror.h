#ifndef FM_SCREEN_MIRROR_H
#define FM_SCREEN_MIRROR_H

#include <stdbool.h>

/* HDMI shows what the rear screen shows, in every mode and beside it, in
 * place of stock's switch to HDMI in playback. Off, HDMI is stock's. An HDMI
 * output already connected keeps what it has until it is connected again.
 * Ask first at FM_BootSettings: a build that never asks starts no task. */
void FM_Screen_followPanel(bool on);

#endif
