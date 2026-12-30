/* The X70's focus distance for a part that shows it (fm_focus_distance.h).
 *
 * Every drawing reads the live lens position and F-number. Stock draws its
 * display again when the aperture or the mode changes but not necessarily
 * when the lens moves, and no event reports a lens move, so while the
 * reading is wanted a check asks for a drawing when it differs from the one
 * drawn last. The check stops once nobody wants the reading; the next
 * drawing starts it again. */
#include "snap_stock.h"
#include "../../include/fm_focus_distance.h"
#include "../../include/fm_focus_preset.h"
#include "fixed_lens.h"
#include "stock_state.h"
#include "fm_hyperfocal_x70.h"
#include "fm_work.h"
#include "x70_osd_image.h"
#include "x70_screen_overlay.h"

#define CHECK_MS 250

static int (*wanted)(void);
static int (*changed)(void);
static void (*ended)(void);

static X70_SHARED volatile int watching;
static X70_SHARED volatile int due = 1;         /* changed() has to run whatever the reading */
/* What the last drawing was made from, compared by the check. */
static X70_SHARED volatile int drawn_position;
static X70_SHARED volatile unsigned int drawn_f_number, drawn_enlargement;

/* The position the lens aims at, without the backlash step the driver
 * counts after a move toward near (FM_FocusPreset_aim adds it). */
static int position(void)
{
    int pulses = FM_FocusPreset_position();

    if (FM_FocusPreset_direction() != 1)
        pulses -= READ(snap_reversal_offset);
    return pulses;
}

/* DIGITAL FOCAL LENGTH: 28, 35 or 50 mm. */
void FM_FocusDistance_enlargement(unsigned int *before, unsigned int *after)
{
    static const unsigned char focal[] = {28, 35, 50};
    int step = READ(ui_input_settings.super_resolution_zoom_step);

    *before = focal[0];
    *after = step >= 0 && step < 3 ? focal[step] : focal[0];
}

static unsigned int enlargement(void)
{
    unsigned int before, after;

    FM_FocusDistance_enlargement(&before, &after);
    return after;
}

static void check(void);
FM_WORK_DEFINE(check_work, check, FM_PHASE_MAIN);
static void check(void)
{
    int moved, ready;

    watching = 0;
    if (!wanted()) {
        due = 1;
        ended();
        return;
    }
    moved = position() != drawn_position || FM_hyperfocalFNumber() != drawn_f_number ||
            enlargement() != drawn_enlargement;
    if (due || moved) {
        int first = due;

        due = 0;
        ready = changed();
        if (!ready)
            due = 1;
        if (moved || (first && ready))
            FM_FocusPreset_redraw();
    }
    watching = FM_Work_scheduleAfter(&check_work, CHECK_MS) >= 0;
}

int FM_FocusDistance_read(struct FM_FocusDistance *reading)
{
    if (!wanted())
        return 0;
    if (!watching)
        watching = FM_Work_schedule(&check_work) >= 0;
    reading->position = drawn_position = position();
    reading->f_number_100 = drawn_f_number = FM_hyperfocalFNumber();
    drawn_enlargement = enlargement();
    reading->focal_tenths = FM_FOCUS_X70_FOCAL_TENTHS;
    reading->distance_mm = FM_FocusX70_distance(reading->position);
    return 1;
}

void FM_FocusDistance_drawAgain(void) { due = 1; }

int FM_FocusDistance_shooting(int autofocus)
{
    unsigned int state;

    if (FM_FocusPreset_uiMode() != 3)
        return 0;
    state = FM_FocusPreset_recState();
    if (state != 4 && state != 5)
        return 0;
    return SNAP_FOCUS_MODE() == 0 || autofocus;
}

int FM_FocusDistance_symbolsShown(void)
{
    unsigned int display = (unsigned int)SNAP_DISPLAY_MODE();

    if (display != 0 && display != 8)
        return 0;
    /* The stock descriptor style is off in AF (observed in AF-S), so it
     * counts only in manual focus. */
    if (SNAP_FOCUS_MODE() == 0 && query_descriptor_style_enabled() == 0)
        return 0;
    return overlay_input_low_flags_are_clear() == 1;
}

static void paint(void *context, int x, int y, const void *pixels,
                  unsigned int width, unsigned int height, unsigned int stride)
{
    (void)context;
    x70_osd_image(x, y, pixels, width, height, stride);
}

int FM_FocusDistance_view(struct FM_FocusDistanceView *view)
{
    *view = (struct FM_FocusDistanceView){paint, 0, 360, 330};
    return 1;
}

void FM_FocusDistance_start(void (*draw)(void), int (*wanted_now)(void), int (*changed_now)(void),
                            void (*ended_now)(void))
{
    wanted = wanted_now;
    changed = changed_now;
    ended = ended_now;
    x70_screen_overlay_register(draw);
}
