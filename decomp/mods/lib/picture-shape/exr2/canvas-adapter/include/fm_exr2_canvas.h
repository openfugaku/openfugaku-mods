#ifndef FM_EXR2_CANVAS_H
#define FM_EXR2_CANVAS_H

#include "media/image_work.h"
#include "capture/frame/current_frame_processing_requests.h"

/* A canvas composed around the shaped photograph. The encoder's call sites compose it after
 * their crop and desqueeze work and before stock packs the encoder packet, so it holds exactly
 * the photograph stock would save. The body's wiring selects the part that defines the first
 * two: canvas, or no-canvas. */

/* Render the composed canvas and describe it as the primary encoder input. 0 leaves the shaped
 * photograph unchanged. */
int FM_Exr2Canvas_compose(const struct image_input *primary, struct image_input *adjusted,
                          struct current_resize_packet *packet);
/* The stock compression call that consumed the canvas has returned, after its encode wait. */
void FM_Exr2Canvas_finish(void);

#endif
