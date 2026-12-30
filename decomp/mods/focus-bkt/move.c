#include "move.h"

/* Lens units of STEP n. An XF23mmF1.4 R spans about 754 from infinity to
 * 0.28 m. STEP 1 is the least a lens can be asked to move. */
#define STEP_UNITS(step) (5 * (step) + 5)
/* AUTO's frames are at most this much of one depth of field apart, in percent:
 * at 0.55 of the full width measured on kit 105b (XF16mmF1.4 R WR, F1.4, 33
 * frames) every point of the stack was at least ~80% of its sharpest, with no
 * soft band. */
#define AUTO_OVERLAP 55

struct FocusBkt_Plan FocusBkt_planTo(int position, int last, int spacing, int most)
{
    const int span = last > position ? last - position : position - last;
    int gaps = (span + spacing - 1) / spacing;
    if (gaps > span / FOCUS_BKT_MOVE_MIN) gaps = span / FOCUS_BKT_MOVE_MIN;
    if (gaps > most - 1) gaps = most - 1;
    return (struct FocusBkt_Plan){.first = position, .last = last, .frames = gaps + 1};
}

struct FocusBkt_Plan FocusBkt_planManual(int position, int infinity, int step, int frames)
{
    int last = position - STEP_UNITS(step) * (frames - 1);
    if (last < infinity) last = infinity < position ? infinity : position;
    return FocusBkt_planTo(position, last, STEP_UNITS(step), frames);
}

struct FocusBkt_Plan FocusBkt_planAuto(int position, int start, int depth, int most)
{
    const int spacing = depth * AUTO_OVERLAP / 100;
    return FocusBkt_planTo(position, start, spacing > FOCUS_BKT_MOVE_MIN ? spacing : FOCUS_BKT_MOVE_MIN, most);
}

int FocusBkt_fallbackDepth(unsigned int n100) { return (int)((n100 * 32u + 50u) / 100u); }

/* a / b to the nearest, for b > 0. */
static int nearest(int a, int b) { return (a < 0 ? a - b / 2 : a + b / 2) / b; }

int FocusBkt_stepOf(const struct FocusBkt_Plan *plan)
{
    int units = plan->frames > 1 ? nearest(plan->last - plan->first, plan->frames - 1) : 0;
    int step;
    if (units < 0) units = -units;
    step = nearest(units - STEP_UNITS(0), STEP_UNITS(1) - STEP_UNITS(0));
    return step > 1 ? step : 1;
}

int FocusBkt_move(const struct FocusBkt_Plan *plan, int taken, int position)
{
    const int span = plan->last - plan->first;
    const int change = plan->first + nearest(span * taken, plan->frames - 1) - position;
    if (span < 0) return change < -FOCUS_BKT_MOVE_MIN ? change : -FOCUS_BKT_MOVE_MIN;
    return change > FOCUS_BKT_MOVE_MIN ? change : FOCUS_BKT_MOVE_MIN;
}
