#ifndef X70_SCREEN_OVERLAY_REGISTRY_H
#define X70_SCREEN_OVERLAY_REGISTRY_H
/* Runs the passive overlays (unless the foreground painter is visible), then the visible
 * foreground painter, between x70_screen_cache_begin and _end. */
void x70_screen_overlay_run(void);
extern volatile unsigned int x70_screen_overlay_passes[2];
#endif
