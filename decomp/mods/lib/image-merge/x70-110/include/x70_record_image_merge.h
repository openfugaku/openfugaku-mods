#ifndef X70_RECORD_IMAGE_MERGE_H
#define X70_RECORD_IMAGE_MERGE_H
#include "x70_image_merge.h"
#include "capture/reccont/record_image_options.h"
struct stage_state;

int x70_record_image_plane(const struct record_image_description *record,
    struct x70_image_plane *plane);
/* Call only in the original native processing task, with its live stage.
 * The original geometry API performs the real completion wait and release. */
int x70_record_image_transfer(void *stage, const struct x70_image_plane *a,
    const struct x70_image_plane *b, const struct x70_image_plane *output, int copy);
/* Q8 convex blend: coefficients are (256-weight_b, weight_b). Preserves the
 * neutral chroma offset and a constant field. Same native owner contract as
 * transfer; both sources and the disjoint destination remain live to return. */
int x70_record_image_blend(void *stage, const struct x70_image_plane *a,
    const struct x70_image_plane *b, const struct x70_image_plane *output,
    unsigned int weight_b);
/* Weighted carry-tree callback; validates the normalized Q8 pair. */
int x70_record_image_weighted_transfer(void *stage, const struct x70_image_plane *a,
    const struct x70_image_plane *b, const struct x70_image_plane *output,
    unsigned int weight_a, unsigned int weight_b, int copy);
#endif
