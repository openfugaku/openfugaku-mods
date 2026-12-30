#ifndef FOCAL_IMAGE_H
#define FOCAL_IMAGE_H

#include "clay.h"
#include "focal_layer_gl.h"

/* A pixel image that fills the box layout gives its parent, stretched: the
 * caller sizes and places the parent. Draws nothing where the renderer has
 * no image drawer. */
void Focal_Image(Clay_ElementId id, const struct Focal_LayerGLImage *image);

/* The same image in a tint: its colour channels multiplied by `tint` (a white
 * alpha mask takes the tint as its ink) and its alpha by the tint's. Every
 * view with the same `key` shares one renderer slot, so many elements can
 * draw one image; `smooth` filters it bilinearly when it is scaled. */
void Focal_ImageTinted(Clay_ElementId id, uint32_t key, const struct Focal_LayerGLImage *image,
                       Clay_Color tint, int smooth);

#endif
