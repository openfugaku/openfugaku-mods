/* When the X-Processor 4 readout of the focus distance asks the display to draw again. Each case differs from its
 * reference in one input, so each fails if following.c stops looking at that input. */
#include <stdio.h>

#include "../xp4/preset/following.h"

static int failures;

static void expect(const char *name, int got, int want)
{
    if (got == want) return;
    fprintf(stderr, "%s: got %d, want %d\n", name, got, want);
    ++failures;
}

/* One look of the UI task at the reported distance: 1 when it asks for a present. */
static void look(const char *name, struct FM_FocusXp4Present *present, unsigned int distance_mm, int want)
{
    const struct FM_FocusXp4Shown now = {1, 0, {distance_mm, 230, 280}};
    expect(name, FM_FocusXp4_ask(present, &now), want);
}

static void draw(struct FM_FocusXp4Present *present, unsigned int distance_mm)
{
    const struct FM_FocusXp4Shown now = {1, 0, {distance_mm, 230, 280}};
    FM_FocusXp4_drawBegin(present);
    FM_FocusXp4_drawEnd(present, &now);
}

static void presents(void)
{
    static const struct FM_FocusXp4Shown at_1000 = {1, 0, {1000, 230, 280}};
    struct FM_FocusXp4Present present = {0};

    look("a change", &present, 1000, 1);
    look("one request a change", &present, 1000, 0);        /* the present is still on its way */
    draw(&present, 1000);
    look("drawn", &present, 1000, 0);
    draw(&present, 1500);                   /* the focus moved, and stock drew before the UI task looked */
    look("stock drew it", &present, 1500, 0);
    look("back to a distance stock drew over", &present, 1000, 1);
    draw(&present, 1000);
    draw(&present, 1500);                   /* the same without a look at 1500 */
    look("back, unseen", &present, 1000, 1);
    look("back, unseen, again", &present, 1000, 0);

    draw(&present, 2000);
    look("before a draw", &present, 1500, 1);
    FM_FocusXp4_drawBegin(&present);        /* it reads 1000, then the focus is back at 1500, already asked for */
    look("asked for before this draw", &present, 1500, 1);
    look("during the draw, again", &present, 1500, 0);
    FM_FocusXp4_drawEnd(&present, &at_1000);
    look("after the draw", &present, 1500, 1);
    look("after the draw, again", &present, 1500, 0);
    draw(&present, 1500);
    look("drawn at last", &present, 1500, 0);
    FM_FocusXp4_drawBegin(&present);        /* it reads 1000, then the focus is back at 1500, drawn before */
    look("drawn before this draw", &present, 1500, 1);
    FM_FocusXp4_drawEnd(&present, &at_1000);
}

int main(void)
{
    static const struct FM_FocusXp4Shown drawn = {1, 7, {949, 230, 280}};
    struct FM_FocusXp4Shown now, other;

    now = drawn; expect("unchanged", FM_FocusXp4_shownSame(&now, &drawn), 1);
    now = drawn; now.visible = 0; expect("visibility", FM_FocusXp4_shownSame(&now, &drawn), 0);
    now = drawn; now.revision = 8; expect("a choice of the user", FM_FocusXp4_shownSame(&now, &drawn), 0);
    now = drawn; now.optics.distance_mm = 950; expect("distance", FM_FocusXp4_shownSame(&now, &drawn), 0);
    now = drawn; now.optics.focal_tenths = 231; expect("focal length", FM_FocusXp4_shownSame(&now, &drawn), 0);
    now = drawn; now.optics.f_number_100 = 400; expect("F-number", FM_FocusXp4_shownSame(&now, &drawn), 0);
    now = other = drawn;
    now.visible = other.visible = 0; other.revision = 8; other.optics.distance_mm = 0;
    expect("two hidden readouts", FM_FocusXp4_shownSame(&now, &other), 1);

    presents();

    expect("known", FM_FocusXp4_opticsKnown(&(struct FM_FocusXp4Optics){2000, 160, 400}), 1);
    expect("no distance", FM_FocusXp4_opticsKnown(&(struct FM_FocusXp4Optics){0, 160, 400}), 0);
    expect("no focal length", FM_FocusXp4_opticsKnown(&(struct FM_FocusXp4Optics){2000, 0, 400}), 0);
    expect("no F-number", FM_FocusXp4_opticsKnown(&(struct FM_FocusXp4Optics){2000, 160, 0}), 0);
    return failures != 0;
}
