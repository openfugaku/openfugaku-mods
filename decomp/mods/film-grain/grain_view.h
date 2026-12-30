#ifndef FM_FILM_GRAIN_VIEW_H
#define FM_FILM_GRAIN_VIEW_H
/* The part of a still pass's view that lies in the saved window, grained at its place in the window: the same bytes
 * however the picture is divided into views (tests/grain_view_check.c). */
#include "fm_still_passes.h"
#include "x70_grain.h"

/* Always in its caller, the stage core 1 runs (FM_CORE1_CODE). */
static inline __attribute__((always_inline)) void grain_view(const struct x70_grain_run *run, const FM_StillRect saved,
                                                             const FM_StillWriteView *view)
{
    unsigned int first = view->rect.y > saved.y ? view->rect.y : saved.y;
    unsigned int last = view->rect.y + view->rect.height;
    unsigned int left = view->rect.x > saved.x ? view->rect.x : saved.x;
    unsigned int right = view->rect.x + view->rect.width;
    if (last > saved.y + saved.height)
        last = saved.y + saved.height;
    if (right > saved.x + saved.width)
        right = saved.x + saved.width;
    if (last > first && right > left) {
        unsigned char *pixels = view->pixels + (first - view->rect.y) * view->stride + 2u * (left - view->rect.x);
        if (left == saved.x && right == saved.x + saved.width)
            x70_grain_rows(run, pixels, last - first, view->stride, first - saved.y, view->worker);
        else
            FM_GrainTile_run(run, pixels, last - first, view->stride, first - saved.y, left - saved.x,
                             right - left, view->worker);
    }
}

#endif
