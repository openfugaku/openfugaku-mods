#ifndef FOCAL_GL_RENDERER_QUAD_H
#define FOCAL_GL_RENDERER_QUAD_H

#include "focal_layer_gl.h"

_Static_assert(sizeof(struct Focal_LayerGLVertex) == 12, "GL vertex stride");

static inline void store_vertex(struct Focal_LayerGLVertex *vertex, int x, int y,
                                 int u, int v, uint32_t paint)
{
    vertex->x = (short)x;
    vertex->y = (short)y;
    vertex->u = (short)u;
    vertex->v = (short)v;
    vertex->paint = paint;
}

static inline void store_quad(struct Focal_LayerGLVertex *vertices,
                               int x0, int y0, int x1, int y1,
                               int u0, int v0, int u1, int v1,
                               uint32_t from, uint32_t to, int across)
{
    store_vertex(&vertices[0], x0, y0, u0, v0, from);
    store_vertex(&vertices[1], x1, y0, u1, v0, across ? to : from);
    store_vertex(&vertices[2], x1, y1, u1, v1, to);
    store_vertex(&vertices[3], x0, y1, u0, v1, across ? from : to);
}

#endif
