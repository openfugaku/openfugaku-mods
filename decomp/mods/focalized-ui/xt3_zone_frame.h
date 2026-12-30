/* Stock's AF zone frame under an open Focal page. In AF ZONE the X-T3 draws the zone frame with
 * the display controller's own frame and grid registers, which an opaque page does not cover;
 * while a page is up its words hold their SINGLE POINT values. The X-T3's words, display state
 * stride and commit routine come from an emulator diff on X-T3 5.11 (xt3_zone_frame.c). The X-T4
 * 2.12, X-E4 2.01 and X-S10 3.11 targets place no display_layer_commit, and on the X-T4 and X-S10
 * the display state stride is 0xb24, not 0xb0c (tools/bringup/locators/xp4_video_mods.py), so those
 * bodies leave the zone frame as stock draws it (xt3_zone_frame_none.c) until their own words are
 * measured. */
#ifndef FOCALIZED_XT3_ZONE_FRAME_H
#define FOCALIZED_XT3_ZONE_FRAME_H

/* A page is open: hide the zone frame. */
void Focalized_xt3ZoneHide(void);
/* The page closed: the zone frame comes back if a zone mode is still set. */
void Focalized_xt3ZoneRestore(void);

#endif
