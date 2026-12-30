#include "abort.h"

int software_nd_abort_begin(struct software_nd_abort *s, int reason)
{
    if (!s || reason > 0) return -22;
    if (s->phase && s->phase != ND_ABORT_DONE) return -16;
    s->phase = ND_ABORT_RELEASE;
    s->reason = reason ? reason : -125;
    s->error = 0;
    s->pending = s->views = 0;
    return 0;
}
static int issue(struct software_nd_abort *s, unsigned int action)
{
    s->pending = action;
    return (int)action;
}
int software_nd_abort_poll(struct software_nd_abort *s, const struct software_nd_abort_input *in)
{
    if (!s || !in) return -22;
    if (s->phase == ND_ABORT_ERROR) return s->error;
    if (s->pending) return ND_ABORT_WAIT;
    if (s->phase == ND_ABORT_RELEASE) return issue(s, ND_ABORT_RELEASE_KEYS);
    if (s->phase == ND_ABORT_RESTORE) {
        if (in->restore_ready < 0) {
            s->error = in->restore_ready;
            s->phase = ND_ABORT_ERROR;
            return s->error;
        }
        if (!in->restore_ready) return ND_ABORT_WAIT;
        s->phase = ND_ABORT_DONE;
        return ND_ABORT_FINISHED;
    }
    if (s->phase == ND_ABORT_VIEW) {
        if (in->views == s->views || in->page != 0x4a || !in->ui_idle) return ND_ABORT_WAIT;
        s->phase = ND_ABORT_DRAIN;
    }
    if (s->phase != ND_ABORT_DRAIN || in->processing || in->retained || !in->ui_idle)
        return ND_ABORT_WAIT;
    if (in->page == 0xa2 || in->page == 0xa4 || in->page == 0xa6) {
        if (!in->processed_ready || in->native_phase != 4) return ND_ABORT_WAIT;
        s->views = in->views;
        return issue(s, ND_ABORT_RETAKE);
    }
    if (in->page != 0x4a) return ND_ABORT_WAIT;
    if (in->native_phase == 8 && in->objects)
        return issue(s, ND_ABORT_DISCARD_RETAINED);
    if ((in->native_phase == 0 || in->native_phase == 9) &&
        !in->objects && !in->capture_tokens)
        return issue(s, ND_ABORT_FREE);
    return ND_ABORT_WAIT;
}
int software_nd_abort_result(struct software_nd_abort *s, unsigned int action, int status)
{
    if (!s || !action || s->pending != action) return -22;
    s->pending = 0;
    if (status) {
        s->error = status < 0 ? status : -5;
        s->phase = ND_ABORT_ERROR;
        return s->error;
    }
    if (action == ND_ABORT_RELEASE_KEYS || action == ND_ABORT_DISCARD_RETAINED)
        s->phase = ND_ABORT_DRAIN;
    else if (action == ND_ABORT_RETAKE) s->phase = ND_ABORT_VIEW;
    else if (action == ND_ABORT_FREE) s->phase = ND_ABORT_RESTORE;
    return 0;
}
