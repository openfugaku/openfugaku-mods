/* The focus distance on X-Processor Pro for a part that shows it
 * (fm_focus_distance.h).
 *
 * A reading is one coherent sample: the accepted lens position converted
 * with the optics and the conversion window that were live when it was
 * taken. It is taken on the UI task, where the conversion window is, and
 * kept under a sequence counter, so a drawing never sees half of one. Each
 * drawing checks that the reading still describes the lens and asks the UI
 * task for another when it does not; no timer runs. */
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_screen_overlay.h"
#include "xpp_osd_image.h"
#include "fm_focus_scale.h"
#include "fm_focus_scale_units.h"
#include "fm_hyperfocal_xpp.h"
#include "../../include/fm_focus_distance.h"
#include "output.h"
#include "target_cache.h"
#include "ui_state.h"

extern volatile unsigned char ui_mode, input_focus_mode, input_display_mode;
extern volatile unsigned short ui_c_rec_state;

struct sample {
    unsigned int scalar;
    struct FM_FocusXppFrameSample lens;
    struct FM_hyperfocal_optics optics;
};

static int (*wanted)(void);
static int (*changed)(void);
static void (*ended)(void);

static X70_SHARED struct sample cached;
static X70_SHARED volatile unsigned int sequence;
static X70_SHARED unsigned int valid, refresh_pending, end_pending, following;
/* Display task only: the sample this drawing was given. */
static struct sample drawing;
static unsigned int rotation;

/* ---------------------------------------------------------- one sample */

static int same_frame(const struct FM_FocusXppFrameSample *a,
                      const struct FM_FocusXppFrameSample *b)
{
    return a->context == b->context && a->serial == b->serial &&
        a->frame.position == b->frame.position &&
        a->frame.direction == b->frame.direction &&
        a->frame.iris == b->frame.iris && a->frame.context == b->frame.context;
}

static int same_window(const struct FM_FocusXppReferenceWindow *a,
                       const struct FM_FocusXppReferenceWindow *b)
{
    return a->minimum == b->minimum && a->maximum == b->maximum;
}

static int sample_current(const struct sample *sample)
{
    struct FM_FocusXppFrameSample before, after;
    struct FM_hyperfocal_optics optics;

    return FM_FocusXpp_frameSnapshot(&before) && same_frame(&sample->lens, &before) &&
        FM_hyperfocalReadOptics(&optics) &&
        FM_hyperfocalSameOptics(&sample->optics, &optics) &&
        FM_FocusXpp_frameSnapshot(&after) && same_frame(&sample->lens, &after);
}

/* UI task. Every input is checked again around the conversion. */
static int sample_read(struct sample *sample)
{
    struct sample candidate;
    struct FM_FocusXppTargetSample before, after;
    struct FM_hyperfocal_optics optics;
    int reference;

    if (!FM_hyperfocalReadOptics(&candidate.optics) ||
        !FM_hyperfocalOpticsValid(&candidate.optics) ||
        !FM_FocusXpp_targetSnapshot(&before) ||
        !FM_FocusXpp_captureReference(&before.lens.frame, &before.window, &reference) ||
        !FM_FocusScale_referenceToScalar(reference, &candidate.scalar) ||
        !FM_FocusXpp_targetSnapshot(&after) ||
        !same_frame(&before.lens, &after.lens) || !same_window(&before.window, &after.window) ||
        !FM_hyperfocalReadOptics(&optics) ||
        !FM_hyperfocalSameOptics(&candidate.optics, &optics)) return 0;
    candidate.lens = after.lens;
    if (!sample_current(&candidate)) return 0;
    *sample = candidate;
    return 1;
}

/* ---------------------------------------------------------- the kept sample */

static void cached_invalidate(void)
{
    __atomic_add_fetch(&sequence, 1u, __ATOMIC_ACQ_REL);
    __atomic_store_n(&valid, 0u, __ATOMIC_RELAXED);
    __atomic_add_fetch(&sequence, 1u, __ATOMIC_RELEASE);
}

static void cached_publish(const struct sample *sample)
{
    const unsigned char *source = (const unsigned char *)sample;
    volatile unsigned char *destination = (volatile unsigned char *)&cached;
    unsigned int i;

    __atomic_add_fetch(&sequence, 1u, __ATOMIC_ACQ_REL);
    for (i = 0; i < sizeof *sample; ++i)
        __atomic_store_n(&destination[i], source[i], __ATOMIC_RELAXED);
    __atomic_store_n(&valid, 1u, __ATOMIC_RELAXED);
    __atomic_add_fetch(&sequence, 1u, __ATOMIC_RELEASE);
}

/* Every shared sample byte is accessed atomically, and the sequence rejects
 * any copy that overlapped a UI publication or invalidation. */
static int cached_copy_current(struct sample *sample)
{
    unsigned char *destination = (unsigned char *)sample;
    const volatile unsigned char *source = (const volatile unsigned char *)&cached;
    unsigned int start = __atomic_load_n(&sequence, __ATOMIC_ACQUIRE);
    unsigned int i;

    if ((start & 1u) || !__atomic_load_n(&valid, __ATOMIC_ACQUIRE)) return 0;
    for (i = 0; i < sizeof *sample; ++i)
        destination[i] = __atomic_load_n(&source[i], __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (start != __atomic_load_n(&sequence, __ATOMIC_ACQUIRE) ||
        !__atomic_load_n(&valid, __ATOMIC_ACQUIRE) ||
        !sample_current(sample)) return 0;
    return start == __atomic_load_n(&sequence, __ATOMIC_ACQUIRE) &&
        __atomic_load_n(&valid, __ATOMIC_ACQUIRE);
}

/* ---------------------------------------------------------- following */

/* Stock's next drawing shows the new sample; none is asked for, since every
 * accepted lens position would ask for one. */
static void refresh_ui(void)
{
    struct sample next;
    int accepted = 0;

    if (wanted() && sample_read(&next) && wanted()) {
        __atomic_store_n(&following, 1u, __ATOMIC_RELEASE);
        accepted = changed();
    }
    if (accepted) cached_publish(&next);
    else cached_invalidate();
    __atomic_store_n(&refresh_pending, 0u, __ATOMIC_RELEASE);
}

static void end_ui(void)
{
    __atomic_store_n(&end_pending, 0u, __ATOMIC_RELEASE);
    if (wanted()) return;
    __atomic_store_n(&following, 0u, __ATOMIC_RELEASE);
    ended();
}

/* One post of callback at a time. */
static void post_once(unsigned int *pending, void (*callback)(void))
{
    if (!__atomic_exchange_n(pending, 1u, __ATOMIC_ACQ_REL) && x70_menu_post(callback))
        __atomic_store_n(pending, 0u, __ATOMIC_RELEASE);
}

int FM_FocusDistance_read(struct FM_FocusDistance *reading)
{
    if (!wanted()) {
        if (__atomic_load_n(&following, __ATOMIC_ACQUIRE)) post_once(&end_pending, end_ui);
        return 0;
    }
    if (!cached_copy_current(&drawing)) {
        post_once(&refresh_pending, refresh_ui);
        return 0;
    }
    reading->position = drawing.lens.frame.position;
    reading->f_number_100 = drawing.optics.f_number_100;
    reading->focal_tenths = drawing.optics.focal_tenths;
    reading->distance_mm = drawing.scalar == FM_FOCUS_SCALE_INFINITY ? FM_FOCUS_DISTANCE_INFINITE
                                                                    : drawing.scalar;
    return 1;
}

/* Stock's next drawing follows by itself. */
void FM_FocusDistance_drawAgain(void) {}

/* No digital crop setting is read on these bodies. */
void FM_FocusDistance_enlargement(unsigned int *before, unsigned int *after) { *before = *after = 1; }

/* ---------------------------------------------------------- the display */

int FM_FocusDistance_shooting(int autofocus)
{
    return ui_mode == 3u && snap_rec_is_idle(ui_c_rec_state) &&
        x70_menu_rec_without_active_menu() && (input_focus_mode == 0u || autofocus);
}

int FM_FocusDistance_symbolsShown(void)
{
    unsigned int display = input_display_mode;

    return (display == 0u || display == 8u) &&
        (input_focus_mode != 0u || FM_FocusXpp_mfElementShown());
}

static void paint(void *context, int x, int y, const void *pixels,
                  unsigned int width, unsigned int height, unsigned int stride)
{
    (void)context;
    xpp_osd_canvas_image_in_group(1u, x, y, pixels, width, height, stride,
        width, height, (enum xpp_osd_view_rotation)rotation);
}

int FM_FocusDistance_view(struct FM_FocusDistanceView *view)
{
    struct FM_FocusXppOutput before, after;

    if (!FM_FocusXpp_readOutput(&before) || before.snapshot != drawing.optics.lens_snapshot ||
        !sample_current(&drawing) || !FM_FocusXpp_readOutput(&after) ||
        before.output != after.output || before.orientation != after.orientation ||
        before.snapshot != after.snapshot) return 0;
    rotation = before.rotation;
    *view = (struct FM_FocusDistanceView){
        paint, 0,
        rotation ? 240 : before.output == 0u ? 360 : 320,
        rotation ? 480 : before.output == 0u ? 330 : 350,
    };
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
