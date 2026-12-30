/* The focus distance on X-Processor 4 for a part that shows it (fm_focus_distance.h).
 *
 * The three optics are stock's own values: the focus distance in millimeters is the u16 at +0x10 of the report
 * stock's shooting task publishes to its own MF distance indicator, and lib/hyperfocal reads the lens focal length
 * and the displayed F-number. There is no lens position here. Nothing in this file writes stock state or moves the
 * lens.
 *
 * draw() is a screen overlay painter: it runs on every present of the OSD and reads the values then, so a present
 * stock makes for its own reasons already shows the new reading. For a change stock does not present by itself the
 * UI task looks at each stock UI event (stock posts one after every new distance report) and asks for one present
 * when the reading differs from the one last drawn and from the one asked for since then (following.h). No timer. */
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_osd_image.h"
#include "x70_screen_overlay.h"
#include "fm_hyperfocal_xp4.h"
#include "../../include/fm_focus_distance.h"
#include "following.h"

extern volatile unsigned char ui_mode, menu_open, input_focus_mode;
extern const volatile unsigned char lens_focus_distance_report[];
extern void disp_osd_present_request(void);

enum { UI_MODE_REC = 3, FOCUS_MODE_MF = 0, REPORT_DISTANCE_MM = 0x10, REPORT_INFINITY = 65535 };

static void (*draw)(void);
static int (*wanted)(void);
static int (*changed)(void);
static void (*ended)(void);
static void (*next_observer)(unsigned int, unsigned int, unsigned int);

static X70_SHARED struct FM_FocusXp4Present present;
/* The user of the reading may draw: changed() answered 1. A draw at work holds `drawing`, so ended() waits for it. */
static X70_SHARED unsigned int following, drawing, revision;
/* Display task only: what this drawing shows. */
static struct FM_FocusXp4Shown shown;

static unsigned int report_distance_mm(void)
{
    return *(const volatile unsigned short *)(lens_focus_distance_report + REPORT_DISTANCE_MM);
}

/* 1 with the distance and optics of one moment: the distance read before and after the optics agrees. */
static int optics_read(struct FM_FocusXp4Optics *optics)
{
    struct FM_hyperfocal_optics lens;

    optics->distance_mm = report_distance_mm();
    if (!FM_hyperfocalReadOptics(&lens) || !FM_hyperfocalOpticsValid(&lens) ||
        report_distance_mm() != optics->distance_mm) return 0;
    optics->focal_tenths = lens.focal_tenths;
    optics->f_number_100 = lens.f_number_100;
    return FM_FocusXp4_opticsKnown(optics);
}

static void now(struct FM_FocusXp4Shown *state)
{
    state->visible = (unsigned int)(wanted() != 0);
    state->revision = __atomic_load_n(&revision, __ATOMIC_ACQUIRE);
    if (!state->visible || !optics_read(&state->optics)) state->optics = (struct FM_FocusXp4Optics){0, 0, 0};
}

/* UI task, once per stock UI event. One request per change: the display driver's queue is not to be filled with a
 * request per event while a present is still on its way (or, during start-up, not served yet). */
static void observe(unsigned int code, unsigned int operation, unsigned int phase)
{
    struct FM_FocusXp4Shown state;

    if (next_observer) next_observer(code, operation, phase);
    now(&state);
    if (state.visible) {
        if (!following) {
            if (!changed()) return;             /* asked again at the next event */
            __atomic_store_n(&following, 1u, __ATOMIC_SEQ_CST);
        }
    } else if (following) {
        __atomic_store_n(&following, 0u, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&drawing, __ATOMIC_SEQ_CST))
            __atomic_store_n(&following, 1u, __ATOMIC_RELEASE);     /* a draw is using it: at the next event */
        else ended();
    }
    if (FM_FocusXp4_ask(&present, &state)) disp_osd_present_request();
}

/* The OSD's task, on every present. */
static void paint(void)
{
    FM_FocusXp4_drawBegin(&present);
    now(&shown);
    __atomic_store_n(&drawing, 1u, __ATOMIC_SEQ_CST);
    if (!__atomic_load_n(&following, __ATOMIC_SEQ_CST)) shown.visible = 0;
    FM_FocusXp4_drawEnd(&present, &shown);
    if (x70_osd_frame_width() && x70_osd_frame_height()) draw();
    __atomic_store_n(&drawing, 0u, __ATOMIC_RELEASE);
}

int FM_FocusDistance_read(struct FM_FocusDistance *reading)
{
    if (!shown.visible || !FM_FocusXp4_opticsKnown(&shown.optics)) return 0;
    *reading = (struct FM_FocusDistance){
        shown.optics.distance_mm == REPORT_INFINITY ? FM_FOCUS_DISTANCE_INFINITE : shown.optics.distance_mm,
        shown.optics.focal_tenths, shown.optics.f_number_100, 0,
    };
    return 1;
}

void FM_FocusDistance_drawAgain(void) { __atomic_add_fetch(&revision, 1u, __ATOMIC_RELEASE); }

/* No digital crop setting is read on these bodies. */
void FM_FocusDistance_enlargement(unsigned int *before, unsigned int *after) { *before = *after = 1; }

int FM_FocusDistance_shooting(int autofocus)
{
    return ui_mode == UI_MODE_REC && !menu_open && (input_focus_mode == FOCUS_MODE_MF || autofocus);
}

int FM_FocusDistance_symbolsShown(void) { return 1; }

/* A,B,G,R bytes, straight alpha. A zero stride is one color over the rectangle. */
static unsigned int argb(unsigned int pixel)
{
    return (pixel & 0xffu) << 24 | (pixel >> 24) << 16 | (pixel >> 16 & 0xffu) << 8 | (pixel >> 8 & 0xffu);
}

static void image(void *context, int x, int y, const void *pixels,
                  unsigned int width, unsigned int height, unsigned int stride)
{
    const unsigned int *row = pixels;
    unsigned int line;

    (void)context;
    if (!stride) {
        (void)x70_osd_fill_rect(x, y, (int)width, (int)height, argb(*row));
        return;
    }
    for (line = 0; line < height; ++line, row += stride) FM_Osd_drawBitmap(x, y + (int)line, row, width, 1);
}

int FM_FocusDistance_view(struct FM_FocusDistanceView *view)
{
    unsigned int width = x70_osd_frame_width(), height = x70_osd_frame_height(), top = 0, live = height;

    if (width == XPP_OVERLAY_EVF_WIDTH && height == XPP_OVERLAY_EVF_HEIGHT) {
        top = XPP_OVERLAY_EVF_LIVE_TOP;
        live = XPP_OVERLAY_EVF_LIVE_HEIGHT;
    }
    /* 69 % down the live view: the X-T20's 330 of 480 rows. */
    *view = (struct FM_FocusDistanceView){image, 0, (int)width / 2, (int)(top + live * 69u / 100u)};
    return 1;
}

void FM_FocusDistance_start(void (*draw_now)(void), int (*wanted_now)(void), int (*changed_now)(void),
                            void (*ended_now)(void))
{
    draw = draw_now;
    wanted = wanted_now;
    changed = changed_now;
    ended = ended_now;
    x70_screen_overlay_register(paint);
    next_observer = x70_menu_input_observer;
    x70_menu_input_observer = observe;
}
