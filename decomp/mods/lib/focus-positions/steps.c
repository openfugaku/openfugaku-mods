#include "fm_focus_positions.h"

#define FACTOR     24u          /* tenths of the depth of focus */
#define TENTHS_MAX 10000u

unsigned int FM_FocusSteps_tenths(unsigned int f_number, unsigned int blur, unsigned int sensitivity)
{
    unsigned int step;
    if (f_number < 70 || f_number > 6400 || blur < 50 || blur > 5000 || sensitivity == 0 || sensitivity >= 0xFFFFu)
        return 0;
    step = (f_number * blur + 25) * 2 / 100 * FACTOR / sensitivity;
    return step > TENTHS_MAX ? TENTHS_MAX : step;
}

unsigned int FM_FocusSteps_count(int a, int b, unsigned int tenths, int far, int near, int *first, int *last)
{
    int step = (int)tenths, nearest = a > b ? a : b, farthest = a > b ? b : a;
    int from = nearest * 10 + step, to = farthest * 10 - (step + 1) / 2, steps;
    if (tenths == 0 || far >= near)
        return 0;
    if (from > near * 10)
        from = near * 10;
    if (from <= far * 10)
        return 0;
    steps = to < from ? (from - to + step - 1) / step : 1;
    to = from - steps * step;
    if (to < far * 10) {
        to = far * 10;
        steps = (from - to + step - 1) / step;
    }
    *first = (from + 100005) / 10 - 10000;      /* rounded; the positions are s16 */
    *last = (to + 100005) / 10 - 10000;
    return (unsigned int)steps + 1;
}

int FM_FocusSteps_position(int first, int last, unsigned int n, unsigned int k)
{
    unsigned int steps = n - 1;
    return first - (int)(((unsigned int)(first - last) * k * 2 + steps) / (2 * steps));
}
