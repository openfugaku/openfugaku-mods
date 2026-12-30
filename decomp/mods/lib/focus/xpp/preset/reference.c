/* Captured position -> canonical absolute target, using the stock profile and
 * context converters. All firmware bindings are supplied by the target. */
#include "reference.h"

extern int lens_reference_offset(int calibration, unsigned int variant);
extern unsigned int lens_mapping_profile_count(void);
extern int lens_map_profile_position(int position, int calibration, int from_profile,
    int to_profile, int unused4, int unused5, unsigned int direction);
extern int lens_correct_reference_context(int calibration, int variant,
    unsigned int context, int position);
extern int lens_correct_focus_direction(int position, unsigned int from, unsigned int to);
extern int lens_build_focus_range(int operation, int selection, int calibration,
    int variant, unsigned int iris, short *minimum, short *maximum,
    unsigned int context, unsigned int unused8, unsigned int margins,
    unsigned int unused10, unsigned int options);

/* Same coordinate conversion as the native absolute resolver before its
 * arrival-direction selection. Compare in the captured direction's frame;
 * the stock movement path selects its arrival direction afterward. */
static int mapped_position(const struct FM_FocusXppReferenceFrame *frame,
                           int target, int offset)
{
    int position = lens_map_profile_position(target + offset, 0, 0, frame->iris,
                                             0, 0, frame->direction);
    position = lens_correct_reference_context(0, 0, frame->context, position);
    return lens_correct_focus_direction(position, 1, frame->direction);
}

int FM_FocusXpp_windowBegin(struct FM_FocusXppWindowCheck *check,
    const struct FM_FocusXppReferenceFrame *frame)
{
    short first = -32768, last = -32768;
    int offset, low, high;
    if (!check) return 0;
    check->state = 3;
    if (!frame || frame->iris >= lens_mapping_profile_count()) return 0;
    offset = lens_reference_offset(0, 0);
    /* Canonical calibration, reference iris and reference context, without
     * requested margin expansion: use stock's normal AF range as on X70. */
    if (!lens_build_focus_range(0, 0, 0, 0, 0, &first, &last, 25, 0, 0, 0, 0) ||
        first == -32768 || last == -32768 || first >= last ||
        offset < -32768 || offset > 32767) return 0;
    low = (int)first - offset;
    high = (int)last - offset;
    if (low < -32768 || high > 32767) return 0;
    check->frame = *frame;
    check->window.minimum = low;
    check->window.maximum = high;
    check->offset = offset;
    check->next = low;
    check->state = 1;
    return 1;
}

int FM_FocusXpp_windowStep(struct FM_FocusXppWindowCheck *check,
    struct FM_FocusXppReferenceWindow *window)
{
    struct FM_FocusXppReferenceFrame frame;
    unsigned int budget = 32, direction;
    int position;
    if (!check || !window) return -1;
    if (check->state == 2) { *window = check->window; return 1; }
    if (check->state != 1) return -1;
    frame = check->frame;
    while (budget-- && check->next <= check->window.maximum) {
        for (direction = 0; direction != 2; ++direction) {
            frame.direction = direction;
            position = mapped_position(&frame, check->next, check->offset);
            if (position <= -32768 || (check->next != check->window.minimum &&
                position < check->previous[direction])) {
                check->state = 3;
                return -1;
            }
            if (check->next == check->window.minimum) check->first[direction] = position;
            check->previous[direction] = position;
        }
        ++check->next;
    }
    if (check->next <= check->window.maximum) return 0;
    if (check->window.minimum != check->window.maximum &&
        (check->previous[0] == check->first[0] || check->previous[1] == check->first[1])) {
        check->state = 3;
        return -1;
    }
    check->state = 2;
    *window = check->window;
    return 1;
}

int FM_FocusXpp_captureReference(const struct FM_FocusXppReferenceFrame *frame,
    const struct FM_FocusXppReferenceWindow *window, int *target)
{
    int low, high, offset, first, last, current, previous, candidate;
    if (!frame || !window || !target || frame->position <= -32768 ||
        frame->position > 32767 || frame->direction > 1 ||
        window->minimum < -32768 || window->maximum > 32767 ||
        window->minimum > window->maximum || frame->iris >= lens_mapping_profile_count())
        return 0;
    low = window->minimum;
    high = window->maximum;
    offset = lens_reference_offset(0, 0);
    if (offset < -32768 || offset > 32767 ||
        low + offset < -32768 || high + offset > 32767) return 0;
    first = mapped_position(frame, low, offset);
    last = mapped_position(frame, high, offset);
    if (first <= -32768 || last <= -32768 || first > last ||
        (low < high && first == last) || frame->position < first || frame->position > last)
        return 0;
    /* Lower bound: at most sixteen probes for a signed-halfword interval.
     * The caller's calibration validation establishes monotonicity; endpoint
     * checks alone cannot prove it for an arbitrary or changing calibration. */
    while (low < high) {
        int middle = low + (high - low) / 2;
        current = mapped_position(frame, middle, offset);
        if (current <= -32768) return 0;
        if (current < frame->position) low = middle + 1;
        else high = middle;
    }
    candidate = low;
    current = mapped_position(frame, candidate, offset);
    if (current <= -32768 || current < frame->position) return 0;
    if (candidate > window->minimum) {
        previous = mapped_position(frame, candidate - 1, offset);
        if (previous <= -32768 || previous >= frame->position || previous > current) return 0;
        if (frame->position - previous <= current - frame->position) candidate--;
    }
    *target = candidate;
    return 1;
}


int FM_FocusXpp_aimReference(const struct FM_FocusXppReferenceFrame *frame,
    const struct FM_FocusXppReferenceWindow *window, int reference,
    struct FM_FocusXppReferenceTarget *target)
{
    int offset, first, last, position;
    if (!target || !frame || !window || reference <= -32768 || reference > 32767 ||
        reference == 30000 || frame->position <= -32768 || frame->position > 32767 ||
        frame->direction > 1 || frame->iris >= lens_mapping_profile_count() ||
        window->minimum <= -32768 || window->maximum > 32767 ||
        window->minimum > window->maximum) return 0;
    offset = lens_reference_offset(0, 0);
    if (offset <= -32768 || offset > 32767 ||
        window->minimum + offset <= -32768 || window->maximum + offset > 32767) return 0;
    if (reference < window->minimum) reference = window->minimum;
    if (reference > window->maximum) reference = window->maximum;
    if (reference == 30000) return 0; /* Native UI unset, including a clipped endpoint. */
    first = mapped_position(frame, window->minimum, offset);
    last = mapped_position(frame, window->maximum, offset);
    position = mapped_position(frame, reference, offset);
    if (first <= -32768 || last > 32767 || first > last ||
        (window->minimum != window->maximum && first == last) ||
        position < first || position > last) return 0;
    target->reference = reference;
    target->position = position;
    return 1;
}
