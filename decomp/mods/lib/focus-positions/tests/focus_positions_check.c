/* lib/focus-positions on the host. The table is made up here from a lens formula, not a lens' own data: 1000 units from
 * the nearest point to infinity, linear in 1/distance. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fm_focus_positions.h"

enum { LAST = 100, NEAREST_MM = 390 };

static short units[LAST + 1];
static unsigned short mm[LAST + 1];
static struct fm_focus_table table = { units, mm, LAST };
static int failures;

static void expect(const char *name, long long got, long long want)
{
    if (got == want) return;
    fprintf(stderr, "%s: got %lld, want %lld\n", name, got, want);
    ++failures;
}

static void near_to(const char *name, double got, double want, double off)
{
    if (fabs(got - want) <= off) return;
    fprintf(stderr, "%s: got %g, want %g within %g\n", name, got, want, off);
    ++failures;
}

static void make_table(void)
{
    unsigned int i;
    for (i = 0; i < LAST; i++) {
        mm[i] = (unsigned short)(NEAREST_MM * pow(60000.0 / NEAREST_MM, i / (double)(LAST - 1)));
        units[i] = (short)lround(1000.0 * NEAREST_MM / mm[i]);
    }
    mm[LAST] = 65535;
    units[LAST] = 0;
}

static void valid(void)
{
    short zeros[LAST + 1] = { 0 }, kept = units[50];
    struct fm_focus_table none = { zeros, mm, LAST };
    expect("a table", FM_FocusTable_valid(&table), 1);
    expect("zeros", FM_FocusTable_valid(&none), 0);
    units[50] = (short)(units[49] + 1);
    expect("a position that rises", FM_FocusTable_valid(&table), 0);
    units[50] = kept;
    mm[0] = 0;
    expect("a distance of 0", FM_FocusTable_valid(&table), 0);
    make_table();
}

static void ends(void)
{
    unsigned int there = 7;
    expect("nearest point", FM_FocusTable_distance(&table, units[0]), NEAREST_MM * 1000);
    expect("nearer than the table", FM_FocusTable_distance(&table, units[0] + 50), NEAREST_MM * 1000);
    expect("infinity", FM_FocusTable_distance(&table, 0), 0);
    expect("behind infinity", FM_FocusTable_distance(&table, -40), 0);
    expect("position nearer than the table", FM_FocusTable_position(&table, NEAREST_MM * 1000 - 1, &there), units[0]);
    expect("which is not there", there, 0);
    expect("position of the nearest point", FM_FocusTable_position(&table, NEAREST_MM * 1000, &there), units[0]);
    expect("which is there", there, 1);
    expect("position of infinity", FM_FocusTable_position(&table, 65535000u, &there), 0);
    expect("which is not a distance", there, 0);
    expect("the largest number", FM_FocusTable_position(&table, 0xFFFFFFFFu, &there), 0);
    expect("which is none either", there, 0);
}

/* every position to its distance and back, and the distance against the same formula in floating point */
static void there_and_back(void)
{
    unsigned int i, there, um, before = 0;
    int p;
    for (p = units[0]; p > 0; p--) {
        um = FM_FocusTable_distance(&table, p);
        if (um < before) expect("a position further away is nearer", p, 0);
        before = um;
        for (i = 1; units[i] >= p && i < LAST; i++)
            ;
        near_to("distance", um, 1000.0 / (1.0 / mm[i - 1] + (1.0 / mm[i] - 1.0 / mm[i - 1]) * (units[i - 1] - p) /
                                          (units[i - 1] - units[i])), 1.0);
        expect("back", FM_FocusTable_position(&table, um, &there), p);
        expect("back is there", there, 1);
    }
}

static void tenths(void)
{
    /* f/5.6 and 4.13 um: 2 x 5.6 x 4.13 = 46.3 um of depth; a unit moves the image by 3.06 um: 15.1 units, times 2.4 */
    near_to("f/5.6", FM_FocusSteps_tenths(560, 413, 306), 363, 1);
    expect("twice the F number, twice the step", FM_FocusSteps_tenths(1120, 413, 306) / 2, FM_FocusSteps_tenths(560, 413, 306));
    expect("no F number", FM_FocusSteps_tenths(0, 413, 306), 0);
    expect("no blur", FM_FocusSteps_tenths(560, 0, 306), 0);
    expect("the lens says 0", FM_FocusSteps_tenths(560, 413, 0), 0);
    expect("the lens does not say", FM_FocusSteps_tenths(560, 413, 0xFFFF), 0);
    expect("the largest step", FM_FocusSteps_tenths(6400, 5000, 1), 10000);
}

/* what holds for every stack: inside the limits, always away from the camera, even steps, both marks covered */
static unsigned int stack(int a, int b, unsigned int step, int far, int near)
{
    int first = -9999, last = -9999, other_first, other_last, before = 0, to, way, shortest = 1 << 20, longest = 0;
    int nearest = a > b ? a : b, farthest = a > b ? b : a;
    unsigned int k, n = FM_FocusSteps_count(a, b, step, far, near, &first, &last);
    expect("the marks in the other order", FM_FocusSteps_count(b, a, step, far, near, &other_first, &other_last), n);
    if (n == 0) return 0;
    expect("the same first", other_first, first);
    expect("the same last", other_last, last);
    expect("first inside", first <= near && first >= far, 1);
    expect("last inside", last <= near && last >= far, 1);
    if (n < 2) return n;
    for (k = 0; k < n; k++) {
        to = FM_FocusSteps_position(first, last, n, k);
        if (k == 0) expect("position 0", to, first);
        else {
            way = before - to;
            if (way < shortest) shortest = way;
            if (way > longest) longest = way;
        }
        before = to;
    }
    expect("the last position", before, last);
    expect("away from the camera", shortest >= 0, 1);
    expect("even steps", longest - shortest <= 1, 1);
    expect("no step longer than asked", longest <= (int)step / 10 + 1, 1);
    if (nearest <= near && farthest >= far) {
        expect("the near mark is covered", first >= nearest, 1);
        expect("the far mark is covered", last <= farthest, 1);
    }
    return n;
}

static void counts(void)
{
    int first = 5, last = 6, a, b;
    unsigned int step, most = 0;
    expect("two marks", stack(500, 300, 200, 0, 1000), 13);
    expect("two positions", stack(1000, 995, 200, 0, 1000), 2);
    expect("30 positions", stack(800, 250, 200, 0, 1000), 30);
    expect("one mark twice", stack(400, 400, 200, 0, 1000), 3);
    FM_FocusSteps_count(300, 5, 200, 0, 1000, &first, &last);
    expect("a far mark at infinity ends at the limit", last, 0);
    FM_FocusSteps_count(995, 700, 200, 0, 1000, &first, &last);
    expect("a near mark at the limit starts there", first, 1000);
    first = 5;
    expect("no step", FM_FocusSteps_count(500, 300, 0, 0, 1000, &first, &last), 0);
    expect("no room", FM_FocusSteps_count(500, 300, 200, 1000, 1000, &first, &last), 0);
    expect("marks behind the far limit", FM_FocusSteps_count(-500, -400, 200, 0, 1000, &first, &last), 0);
    expect("first is left alone", first, 5);
    for (step = 20; step <= 10000; step = step * 3 / 2)
        for (a = -300; a <= 900; a += 37)
            for (b = -300; b <= 900; b += 41) {
                unsigned int n = stack(a, b, step, -300, 900);
                if (n > most) most = n;
            }
    expect("many positions were seen", most > 100, 1);
}

int main(void)
{
    make_table();
    valid();
    ends();
    there_and_back();
    tenths();
    counts();
    if (failures) return 1;
    puts("focus positions OK");
    return 0;
}
