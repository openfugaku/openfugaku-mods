#include <assert.h>
#include <stdio.h>

#include "fm_gl_display.h"

/* Vendors count resolved rectangles as (left, top, right, bottom). */
static unsigned int collect(const struct FM_GLDamage *damage,
                            struct FM_Rect *out, unsigned int capacity)
{
    struct FM_GLResolve resolve;
    struct FM_Rect rectangle;
    unsigned int count = 0;
    for (FM_GLResolve_begin(&resolve, damage); FM_GLResolve_next(&resolve, &rectangle);) {
        assert(count < capacity);
        out[count++] = rectangle;
    }
    return count;
}

static int same(const struct FM_Rect *a, const struct FM_Rect *b)
{
    return a->left == b->left && a->top == b->top &&
           a->right == b->right && a->bottom == b->bottom;
}

int main(void)
{
    static struct FM_Rect pieces[2 * FM_GL_DAMAGE_RECTS];
    struct FM_Rect want[2 * FM_GL_DAMAGE_RECTS];
    unsigned int count, i;

    /* Without a list the whole damage is converted, rectangle by rectangle. */
    {
        struct FM_GLDamage damage = {.left = 4, .top = 8, .right = 40, .bottom = 32};
        count = collect(&damage, pieces, 2 * FM_GL_DAMAGE_RECTS);
        assert(count == 1 && pieces[0].left == 4 && pieces[0].top == 8 &&
               pieces[0].right == 40 && pieces[0].bottom == 32);
    }
    {
        struct FM_GLDamage damage = {
            .left = 4, .top = 8, .right = 40, .bottom = 32, .count = 2,
            .rectangles = {{4, 8, 24, 16}, {16, 20, 40, 32}}};
        count = collect(&damage, pieces, 2 * FM_GL_DAMAGE_RECTS);
        assert(count == 2 && same(&pieces[0], &damage.rectangles[0]) &&
               same(&pieces[1], &damage.rectangles[1]));
    }

    /* A known list converts only its part of the damage. */
    {
        struct FM_GLDamage damage = {
            .left = 0, .top = 0, .right = 64, .bottom = 48,
            .resolve_known = 1, .resolve_count = 2,
            .resolve = {{-8, 8, 72, 16}, {16, 24, 32, 40}}};
        count = collect(&damage, pieces, 2 * FM_GL_DAMAGE_RECTS);
        assert(count == 2);
        assert(pieces[0].left == 0 && pieces[0].top == 8 &&
               pieces[0].right == 64 && pieces[0].bottom == 16);
        assert(same(&pieces[1], &damage.resolve[1]));
    }

    /* Each damage rectangle intersects each listed rectangle; empty
     * intersections and listed rectangles outside the damage emit nothing. */
    {
        struct FM_GLDamage damage = {
            .left = 8, .top = 8, .right = 48, .bottom = 40, .count = 2,
            .rectangles = {{8, 8, 24, 24}, {32, 24, 48, 40}},
            .resolve_known = 1, .resolve_count = 3,
            .resolve = {{0, 0, 16, 16}, {20, 20, 40, 40}, {56, 32, 64, 40}}};
        want[0] = (struct FM_Rect){8, 8, 16, 16};
        want[1] = (struct FM_Rect){20, 20, 24, 24};
        want[2] = (struct FM_Rect){32, 24, 40, 40};
        count = collect(&damage, pieces, 2 * FM_GL_DAMAGE_RECTS);
        assert(count == 3);
        for (i = 0; i < count; ++i) assert(same(&pieces[i], &want[i]));
    }

    /* A known, empty list converts nothing: every damaged pixel is opaque,
     * empty or black. */
    {
        struct FM_GLDamage damage = {.left = 0, .top = 0, .right = 64,
                                     .bottom = 48, .resolve_known = 1};
        assert(collect(&damage, pieces, 2 * FM_GL_DAMAGE_RECTS) == 0);
    }

    /* A count the list cannot hold is no list: convert the whole damage
     * rather than trust entries that may not be there. */
    {
        struct FM_GLDamage damage = {.left = 0, .top = 0, .right = 64,
                                     .bottom = 48, .resolve_known = 1,
                                     .resolve_count = FM_GL_RESOLVE_RECTS + 1u};
        count = collect(&damage, pieces, 2 * FM_GL_DAMAGE_RECTS);
        assert(count == 1 && pieces[0].right == 64 && pieces[0].bottom == 48);
    }

    printf("resolve rectangles OK\n");
    return 0;
}
