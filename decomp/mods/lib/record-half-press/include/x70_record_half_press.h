#ifndef X70_RECORD_HALF_PRESS_H
#define X70_RECORD_HALF_PRESS_H

enum x70_record_half_press_kind {
    X70_RECORD_HALF_PRESS_REQUEST = 1,
    X70_RECORD_HALF_PRESS_COMPLETE = 2
};
struct x70_record_half_press_event {
    unsigned int kind, token, code, phase;
    int status; /* Request enqueue result only; completion is not an AF verdict. */
};
typedef void (*x70_record_half_press_observer)(const struct x70_record_half_press_event *event);
/* Boot-time registration, idempotent per function; callbacks are synchronous
 * and must not wait. Copy any needed event values before returning. */
int x70_record_half_press_observe(x70_record_half_press_observer observer);
/* Target adapter emits observations without changing native dispatch. */
void x70_record_half_press_publish(const struct x70_record_half_press_event *event);
/* Target adapter readiness: zero after binding, negative on refusal. */
int x70_record_half_press_ready(void);
#endif
