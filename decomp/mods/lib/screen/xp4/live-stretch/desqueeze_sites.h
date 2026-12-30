/* X-Processor 4: the two calls video_layer.c redirects, as offsets from
 * display_layer_commit. Each is the call to the LCDC store accessor that writes a display's video
 * layer source size (register +0x170), after `ldr r1,[r4,#0x15c]`. A body's target defines set
 * them (tools.bringup.locators.xp4_video_mods, which also checks the block around each call);
 * the defaults are the X-T3 5.11's. */
#ifndef DESQUEEZE_SITES_H
#define DESQUEEZE_SITES_H

/* Rear screen (LCDC 0xfffa9000). */
#ifndef XP4_DESQUEEZE_REAR_SOURCE_OFFSET
#define XP4_DESQUEEZE_REAR_SOURCE_OFFSET 0x2b14
#endif
/* Viewfinder (LCDC 0xfff7a000). */
#ifndef XP4_DESQUEEZE_EVF_SOURCE_OFFSET
#define XP4_DESQUEEZE_EVF_SOURCE_OFFSET 0x4370
#endif

#endif
