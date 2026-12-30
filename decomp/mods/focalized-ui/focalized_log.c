/* Focalized UI's touch outcome records; the layout is Focalized_Touch in
 * lib/log/include/events.def. */
#include "fm_log.h"
#include "focalized_log.h"

/* Screen coordinates are stored in 12 bits each. */
#define COORDINATE_LIMIT 4095u

static unsigned int presentation_canceling;

static unsigned int coordinate(float value)
{
    if (!(value > 0.0f)) return 0;
    if (value >= (float)COORDINATE_LIMIT) return COORDINATE_LIMIT;
    return (unsigned int)(value + 0.5f);
}

static int is_pan(uint8_t kind)
{
    return kind == FOCAL_GESTURE_PAN || kind == FOCAL_GESTURE_EDGE_PAN;
}

static void record(const struct Focal_Gesture *g, unsigned int outcome, unsigned int still)
{
    unsigned int down = coordinate(g->start_x) | coordinate(g->start_y) << 12 |
        outcome << 24 | (unsigned int)(g->swipe & 7u) << 28;
    unsigned int up = coordinate(g->x) | coordinate(g->y) << 12 | still << 24;
    (void)FM_Log_write(Focalized_Touch, g->element, down, up, g->time, g->down_time);
}

/* Taps, pans that end or cancel, pans refused at their start, and gestures a
 * presentation cancels. Other calls (presses, changes, touch-down) are not
 * outcomes. */
static void observe(void *context, const struct Focal_Gesture *g, int result)
{
    (void)context;
    switch (g->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE:
        presentation_canceling = 0;
        break;
    case FOCAL_GESTURE_RECOGNIZED:
        if (g->kind == FOCAL_GESTURE_TAP)
            record(g, FOCALIZED_LOG_TOUCH_TAP, 0);
        break;
    case FOCAL_GESTURE_SHOULD_BEGIN:
        if (!result && is_pan(g->kind))
            record(g, FOCALIZED_LOG_TOUCH_PAN_REFUSED, 0);
        break;
    case FOCAL_GESTURE_ENDED:
        if (is_pan(g->kind))
            record(g, FOCALIZED_LOG_TOUCH_PAN_ENDED, g->velocity_x == 0.0f && g->velocity_y == 0.0f);
        break;
    case FOCAL_GESTURE_CANCELED:
        if (presentation_canceling)
            record(g, FOCALIZED_LOG_TOUCH_PRESENTATION_CANCELED, 0);
        else if (is_pan(g->kind))
            record(g, FOCALIZED_LOG_TOUCH_PAN_CANCELED, 0);
        break;
    default:
        break;
    }
}

void Focalized_logTouchInstall(struct Focal_UI *ui)
{
    Focal_setGestureObserver(ui, observe, 0);
}

void Focalized_logTouchPresentation(void)
{
    presentation_canceling = 1;
}
