#include "fm_input_contacts.h"
#include <assert.h>

/* One controller report: contact count, kind, contact 0's identity and
 * position, at 100 ms (300000 timer counts). */
struct sample {
    unsigned int contacts, kind;
    int identity;
    unsigned short x, y;
    unsigned int held;
};

static void set_sample(struct sample *sample, unsigned int contacts,
                       unsigned int kind, int identity, unsigned short x, unsigned short y)
{
    *sample = (struct sample){contacts, kind, identity, x, y, 0};
}

static unsigned int report(struct FM_InputContactState *contacts, const struct sample *sample,
                           struct FM_InputTouch out[2])
{
    struct FM_InputTouch point = {
        .milliseconds = 100,
        .timestamp = 300000,
        .x = sample->x,
        .y = sample->y,
        .stock_held = sample->held,
    };
    return FM_Input_contactReport(contacts, sample->contacts, sample->kind,
                                  (unsigned int)sample->identity, &point, out);
}

int main(void)
{
    struct sample sample = {0};
    struct FM_InputTouch out[2];
    struct FM_InputContactState contacts;
    unsigned int count;

    for (unsigned int kind = 0; kind <= 11; ++kind) {
        FM_Input_contactReset(&contacts);
        set_sample(&sample, 1, kind, 10, 300, 200);
        count = report(&contacts, &sample, out);
        if (kind == 4 || kind == 10) { assert(!count); continue; }
        assert(count == 1 && out[0].phase == FM_INPUT_TOUCH_DOWN);
        assert(out[0].milliseconds == 100 && out[0].timestamp == 300000);
        set_sample(&sample, 1, kind, 10, 310, 200);
        assert(report(&contacts, &sample, out) == 1);
        assert(out[0].phase == FM_INPUT_TOUCH_MOVE);
        /* A lift zeroes the coordinates; the UP keeps the last position. */
        set_sample(&sample, 0, kind, 0, 0, 0);
        assert(report(&contacts, &sample, out) == 1);
        assert(out[0].phase == FM_INPUT_TOUCH_UP && out[0].x == 310 && out[0].y == 200);
        assert(!report(&contacts, &sample, out));
        set_sample(&sample, 1, kind, 10, 300, 200);
    }

    FM_Input_contactReset(&contacts);
    set_sample(&sample, 1, 2, 10, 300, 200);
    assert(report(&contacts, &sample, out) == 1);
    assert(FM_Input_contactLost(&contacts, out) == 1);
    assert(out[0].phase == FM_INPUT_TOUCH_CANCEL);
    set_sample(&sample, 1, 3, 10, 300, 200);
    assert(!report(&contacts, &sample, out));
    /* A missing lift cannot suppress the next physical contact's first tap. */
    set_sample(&sample, 1, 2, 11, 300, 200);
    assert(report(&contacts, &sample, out) == 1);
    assert(out[0].phase == FM_INPUT_TOUCH_DOWN);
    set_sample(&sample, 1, 2, 12, 300, 200);
    assert(report(&contacts, &sample, out) == 2);
    assert(out[0].phase == FM_INPUT_TOUCH_CANCEL && out[1].phase == FM_INPUT_TOUCH_DOWN);
    /* Two contacts cancel the tracked finger and ignore reports until all lift. */
    set_sample(&sample, 2, 5, 12, 300, 200);
    assert(report(&contacts, &sample, out) == 1);
    assert(out[0].phase == FM_INPUT_TOUCH_CANCEL);
    set_sample(&sample, 1, 6, 13, 300, 200);
    assert(!report(&contacts, &sample, out));
    set_sample(&sample, 0, 0, 0, 0, 0);
    assert(!report(&contacts, &sample, out));
    set_sample(&sample, 1, 9, 14, 300, 200);
    assert(report(&contacts, &sample, out) == 1);
    assert(out[0].phase == FM_INPUT_TOUCH_DOWN);
    sample.held = 1;
    assert(report(&contacts, &sample, out) == 1);
    assert(out[0].phase == FM_INPUT_TOUCH_MOVE && out[0].identity == 14 &&
           out[0].stock_held);
    set_sample(&sample, 1, 9, 15, 310, 200);
    assert(report(&contacts, &sample, out) == 2);
    assert(out[0].phase == FM_INPUT_TOUCH_CANCEL && out[0].identity == 14 &&
           out[0].stock_held);
    assert(out[1].phase == FM_INPUT_TOUCH_DOWN && out[1].identity == 15 &&
           !out[1].stock_held);
    set_sample(&sample, 0, 0, 0, 0, 0);
    assert(report(&contacts, &sample, out) == 1);
    assert(out[0].phase == FM_INPUT_TOUCH_UP && out[0].identity == 15 &&
           !out[0].stock_held);
    return 0;
}
