#ifndef FOCAL_LAYER_GL_CUSTOM_H
#define FOCAL_LAYER_GL_CUSTOM_H

#include "focal_layer_gl.h"

extern struct Focal_LayerGLCustom Focal_LayerGL_customRegistry[FOCAL_LAYER_GL_CUSTOMS];
extern unsigned int Focal_LayerGL_customCount;
int Focal_LayerGL_customEnabled(unsigned int index);
/* A drawer's own blocks, from what Focal_LayerGL_setCustomMemory named; 0
 * before that. */
void *Focal_LayerGL_customAllocate(unsigned int bytes);
void Focal_LayerGL_customRelease(void *block);

#endif
