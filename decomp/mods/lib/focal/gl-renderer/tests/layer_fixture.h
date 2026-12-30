#ifndef FOCAL_TEST_LAYER_FIXTURE_H
#define FOCAL_TEST_LAYER_FIXTURE_H

#include "scene.h"
#include <string.h>
#include "utest.h"
#include <math.h>
#include <stdlib.h>

/* Minimal ASCII font backend for the layer composition checks. */
const struct x70_glyph *x70_glyphs_find(const struct x70_glyphs *g,
                                         unsigned int code, unsigned int size)
{
    for (unsigned int i = 0; i < g->count; ++i)
        if (g->glyphs[i].code == code && g->glyphs[i].size == size) return &g->glyphs[i];
    return 0;
}
unsigned int x70_utf8_next(const char **text, const char *end)
{ return *text < end ? (unsigned char)*(*text)++ : 0; }
int x70_glyphs_advance(const struct x70_glyphs *cache, const struct x70_glyph *glyph, int tracking)
{
    return glyph->advance ? (int)glyph->advance + cache->tracking * X70_GLYPH_SUBPIXEL + tracking : 0;
}
int x70_glyphs_measure(const struct x70_glyphs *g, const char *utf8,
                       unsigned int length, unsigned int size, int tracking)
{ (void)g; (void)utf8; (void)length; (void)size; (void)tracking; return 0; }
const struct x70_vector *x70_vectors_find_painted(const struct x70_vectors *v,
                                                  unsigned int id, unsigned int height,
                                                  unsigned int width, unsigned int paint_set)
{
    for (unsigned int i = 0; v && i < v->count; ++i)
        if (id == v->entries[i].id && height == v->entries[i].height &&
            width == v->entries[i].width && paint_set == v->entries[i].paint_set)
            return &v->entries[i];
    return 0;
}
const struct x70_vector *x70_vectors_find(const struct x70_vectors *v,
                                          unsigned int id, unsigned int height)
{ return x70_vectors_find_painted(v, id, height, 0, 0); }

static struct Focal_LayerGL batch;
static int *check_result;

static void expect(int condition, const char *message)
{
    int *utest_result = check_result;
    EXPECT_TRUE_MSG(condition, message);
}

static int near(float a, float b) { return fabsf(a - b) < 1e-4f; }

static const uint32_t paint = RGBA(255, 255, 255, 200);

static void fill(struct Focal_DLWriter *writer, int in_frame, int x, int y,
                 int w, int h, uint32_t rgba)
{
    scene_item(writer, FOCAL_DL_RECT, in_frame, x, y, w, h, rgba);
}

/* Layer 0 is the root; ids 7 and 9 are its children, as in the old checks. */
static uint16_t add(struct scene *scene, uint16_t parent, uint32_t id, uint16_t flags)
{
    return Focal_Layer_add(&scene->tree, parent, id, flags);
}

static void *payload_allocate(unsigned int bytes) { return malloc(bytes); }


static int build(struct scene *scene, int width, int height)
{
    if (!batch.allocate) Focal_LayerGL_setAllocator(&batch, payload_allocate, free);
    return Focal_LayerGL_build(&batch, &scene->tree, width, height, 0, 0);
}

#endif
