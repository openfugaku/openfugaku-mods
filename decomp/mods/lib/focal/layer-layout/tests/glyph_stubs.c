/* Host stand-ins for the glyph and vector functions the layout and batch checks
 * link: every code is one 6-pixel glyph that advances 8 pixels, narrower in
 * proportion for a condensed glyph size, and there are no vectors. Both renderers call the same stand-ins, so their output is
 * comparable. */
#include "x70_glyphs.h"
#include "x70_vectors.h"

/* Checks that count glyph runs give their atlas a generation: its cells then
 * live in its own table, as a real atlas's do, so a text's run can keep
 * their indices. Every cell is the same glyph, so cells may share a slot. */
const struct x70_glyph *x70_glyphs_find(const struct x70_glyphs *g,
                                         unsigned int code, unsigned int size)
{
    static struct x70_glyph cell;
    struct x70_glyph *glyph = g && g->generation
        ? (struct x70_glyph *)&g->glyphs[(code * 31u + size) % X70_GLYPHS_MAX] : &cell;
    glyph->code = code;
    glyph->size = (unsigned short)size;
    glyph->page = 0;
    glyph->x = 0;
    glyph->y = 0;
    glyph->w = 6;
    glyph->h = 8;
    glyph->left = 1;
    glyph->top = 2;
    glyph->advance = 8 * X70_GLYPH_SUBPIXEL;
    return glyph;
}

int x70_glyphs_ink_bounds(struct x70_glyphs *g, unsigned int code, unsigned int size,
                          int *left, unsigned int *width)
{
    const struct x70_glyph *glyph = x70_glyphs_find(g, code, size);
    *left = glyph->left;
    *width = glyph->w;
    return 1;
}

unsigned int x70_utf8_next(const char **text, const char *end)
{
    if (*text >= end) return 0;
    return (unsigned char)*(*text)++;
}

/* One byte per code, as the stand-in decoder above reads it. */
__attribute__((weak))
unsigned int x70_utf8_encode(char *out, unsigned int code)
{
    out[0] = (char)(code & 0xffu);
    out[1] = 0;
    return 1;
}

int x70_glyphs_advance(const struct x70_glyphs *g, const struct x70_glyph *glyph, int tracking)
{
    return (int)glyph->advance + g->tracking * X70_GLYPH_SUBPIXEL + tracking;
}

int x70_glyphs_measure(const struct x70_glyphs *g, const char *utf8,
                       unsigned int length, unsigned int size, int tracking)
{
    unsigned int height = X70_GLYPH_HEIGHT(size);
    (void)utf8;
    int pixels = height ? (int)((8u * X70_GLYPH_WIDTH(size) + height / 2u) / height) : 8;
    return (int)length * ((pixels + g->tracking) * X70_GLYPH_SUBPIXEL + tracking);
}

/* Every stand-in vector has the 4:3 proportions of menu artwork. */
int x70_vectors_measure(unsigned int id, unsigned int height, unsigned int *width_out)
{
    (void)id;
    if (!width_out || !height) return -1;
    *width_out = (height * 4u + 1u) / 3u;
    return 0;
}

const struct x70_vector *x70_vectors_find_painted(const struct x70_vectors *v,
                                                   unsigned int id, unsigned int height,
                                                   unsigned int width, unsigned int paint_set)
{
    (void)v;
    (void)id;
    (void)height;
    (void)width;
    (void)paint_set;
    return 0;
}
const struct x70_vector *x70_vectors_find(const struct x70_vectors *v,
                                           unsigned int id, unsigned int height)
{ return x70_vectors_find_painted(v, id, height, 0, 0); }

/* Every stand-in glyph exists and nothing writes the atlas. */
int x70_glyphs_read_begin(struct x70_glyphs *g) { (void)g; return 1; }
void x70_glyphs_read_end(struct x70_glyphs *g) { (void)g; }
