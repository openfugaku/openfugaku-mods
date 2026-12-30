#include "fm_bright_areas.h"

enum { LEFT_OUT = 2, HARSHEST = 6 };

/* The sum of the `count` brightest cells. */
static int brightest(const short *cells, int count)
{
    int low = -32768, high = 32767, above = 0, sum = 0;
    /* The largest value that at least `count` cells reach. */
    while (low < high) {
        const int middle = low + (high - low + 1) / 2;
        int reach = 0;
        for (int i = 0; i < FM_BRIGHT_AREAS_CELLS; ++i) reach += cells[i] >= middle;
        if (reach >= count) low = middle;
        else high = middle - 1;
    }
    for (int i = 0; i < FM_BRIGHT_AREAS_CELLS; ++i)
        if (cells[i] > low) { ++above; sum += cells[i]; }
    return sum + (count - above) * low;
}

int FM_BrightAreas_expose(const short cells[FM_BRIGHT_AREAS_CELLS])
{
    const int first = brightest(cells, LEFT_OUT);
    const int background = (brightest(cells, LEFT_OUT + FM_BRIGHT_AREAS_BACKGROUND) - first) / FM_BRIGHT_AREAS_BACKGROUND;
    int darker = (brightest(cells, LEFT_OUT + HARSHEST) - first) / HARSHEST - FM_BRIGHT_AREAS_HIGHLIGHTS - background;
    if (darker < FM_BRIGHT_AREAS_LEAST) darker = FM_BRIGHT_AREAS_LEAST;
    if (darker > FM_BRIGHT_AREAS_MOST) darker = FM_BRIGHT_AREAS_MOST;
    return background + darker;
}
