#ifndef FOCAL_EFFECTS_LAYOUT_H
#define FOCAL_EFFECTS_LAYOUT_H

#include "focal_layer_layout.h"
#include "focal_effects_payloads.h"

void *Focal_Effects_backdrop(Clay_Color fill, Clay_CornerRadius corners, float blur,
                            float saturation, float quality, float refraction, int thumb_refraction);
/* Both markers use the same layout box, with the mask geometry between them. */
void *Focal_Effects_backdropBegin(float blur, float saturation, float quality,
                                 float refraction, int thumb_refraction);
void *Focal_Effects_backdropEnd(void);
/* Vertices and triangle indices are copied for the declaring pass. */
void *Focal_Effects_mesh(const struct Focal_EffectsMeshVertex *vertices, uint32_t vertex_count,
                        const uint16_t *indices, uint32_t index_count, uint32_t flags);

#endif
