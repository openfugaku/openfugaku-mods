#include <assert.h>
#include <string.h>

#include "target/fm_input_provider.h"

static const struct FM_InputControl controls[] = {
    {0, FM_INPUT_BUTTON, "shutter", 0},
    {1, FM_INPUT_LEVER, "auto", 2},
};
static unsigned int taken, given, decided, wakes, notifies;
static struct FM_InputEvent sent;
static volatile unsigned int touch_head;
static struct FM_InputTouch touch_slots[32];

struct FM_InputCapabilities FM_Input_providerCapabilities(void)
{
    return (struct FM_InputCapabilities){1, 1, 0, 1, 2};
}
unsigned int FM_Input_providerControlCount(void)
{
    return sizeof controls / sizeof controls[0];
}
int FM_Input_providerControl(unsigned int index, struct FM_InputControl *out)
{
    if (index >= sizeof controls / sizeof controls[0]) return 0;
    *out = controls[index];
    return 1;
}
int FM_Input_providerTake(unsigned int control)
{
    ++taken;
    return control == 0;
}
void FM_Input_providerGive(unsigned int control) { (void)control; ++given; }
void FM_Input_providerSendToStock(const struct FM_InputEvent *event) { sent = *event; }
int FM_Input_providerPosition(unsigned int control) { return control == 1 ? 1 : 0; }
void FM_Input_providerHandPosition(unsigned int control, int position)
{
    (void)control;
    (void)position;
}
int FM_Input_providerTouchDecide(unsigned int identity, int claimed)
{
    ++decided;
    return identity == 7u && claimed;
}
int FM_Input_providerTouchPresent(void) { return 1; }
int FM_Input_providerTouchStockEnabled(void) { return 1; }
enum FM_InputCodeKind FM_Input_providerCodeKind(unsigned int code)
{
    return code < FM_INPUT_KEY_NOTIFICATION_MIN ? FM_INPUT_CODE_KEY : FM_INPUT_CODE_OTHER;
}
const struct FM_InputTouchRing *FM_Input_providerTouchRing(void)
{
    static const struct FM_InputTouchRing ring = { &touch_head, touch_slots, 32 };
    return &ring;
}
int FM_Input_providerTouchWake(void (*wake)(void))
{
    (void)wake;
    ++wakes;
    return 0;
}
void FM_Input_providerTouchNotify(void) { ++notifies; }
unsigned int FM_Input_providerEnter(void) { return 0; }
void FM_Input_providerLeave(unsigned int token) { (void)token; }

static struct FM_InputKeyFilterEntry filter_entries[FM_INPUT_KEY_FILTER_LIMIT];
static volatile unsigned int filter_count;
static struct FM_InputKeyEvent filter_events[FM_INPUT_KEY_EVENT_LIMIT];
static FM_InputKeyFilterResultFn filter_results[FM_INPUT_KEY_FILTER_LIMIT];
static volatile unsigned int filter_result_count;
const struct FM_InputKeyFilterStore *FM_Input_providerKeyFilters(void)
{
    static const struct FM_InputKeyFilterStore store = {
        filter_entries, &filter_count, filter_events, filter_results, &filter_result_count,
    };
    return &store;
}

static unsigned int key_events;
static void touch_event_wake(void) { ++notifies; }
static unsigned int filter_seen, filter_result_code;
static int filter_result_consumed;
static unsigned int hidden_feature, feature_calls;

/* lib/features supplies this in a camera image; the test supplies its own. */
int fm_feature_hidden(unsigned int key) { return key == hidden_feature; }

static int first_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation; (void)phase;
    ++filter_seen;
    return code == 5;
}

static int second_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation;
    ++filter_seen;
    return code == 5 && phase == FM_INPUT_KEY_RELEASE;
}

static int feature_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation; (void)phase;
    if (code != 6) return 0;
    ++feature_calls;
    return 1;
}

static void filter_result(unsigned int code, unsigned int operation, unsigned int phase,
                          int consumed)
{
    (void)operation; (void)phase;
    filter_result_code = code;
    filter_result_consumed = consumed;
}

/* Swaps keys 20 and 21, sends 25 on as 5 and answers 24 with itself. */
static unsigned int redirect_calls;
static int redirected_seen[32];
static int redirect_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation; (void)phase;
    if (code < 32) redirected_seen[code] = FM_Input_keyRedirected();
    if (code == 20) return ++redirect_calls, FM_INPUT_KEY_TO_STOCK(21);
    if (code == 21) return ++redirect_calls, FM_INPUT_KEY_TO_STOCK(20);
    if (code == 24) return FM_INPUT_KEY_TO_STOCK(24);
    if (code == 25) return FM_INPUT_KEY_TO_STOCK(5);
    return 0;
}

/* Older than redirect_filter: it sees 21 only as the key 20 went on as. */
static int redirected_21;
static int watch_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation;
    if (code == 21 && phase == FM_INPUT_KEY_PRESS) redirected_21 = FM_Input_keyRedirected();
    return 0;
}

static unsigned int results_seen;
static void count_result(unsigned int code, unsigned int operation, unsigned int phase,
                         int consumed)
{
    (void)code; (void)operation; (void)phase; (void)consumed;
    ++results_seen;
}

/* Takes key 26 and sends 27 on as 28. */
static unsigned int leaving_calls;
static int leaving_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation; (void)phase;
    ++leaving_calls;
    if (code == 27) return FM_INPUT_KEY_TO_STOCK(28);
    return code == 26;
}

/* Registered into the slot leaving_filter left. */
static unsigned int late_calls;
static int late_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)code; (void)operation; (void)phase;
    ++late_calls;
    return 0;
}

static void key_event(const struct FM_InputEvent *event, void *context)
{
    assert(event->control == 0 && event->phase == FM_INPUT_PRESS);
    ++*(unsigned int *)context;
    ++key_events;
}
int main(void)
{
    struct FM_InputCapabilities capabilities = FM_Input_capabilities();
    struct FM_InputControl control;
    struct FM_InputEvent event = {0, FM_INPUT_PRESS, 0, 1000, 0, 1};
    struct FM_InputTouch touch = {10, 20, FM_INPUT_TOUCH_DOWN, 7, 1000, 0, 1, 1};
    unsigned int context = 0;

    assert(capabilities.touch && capabilities.levers && capabilities.controls == 2);
    assert(FM_Input_controlCount() == 2);
    assert(FM_Input_control(1, &control) && !strcmp(control.name, "auto") &&
           control.kind == FM_INPUT_LEVER && control.positions == 2);
    assert(!FM_Input_control(2, &control));

    assert(FM_Input_subscribe(key_event, &context) == 0);
    assert(FM_Input_subscribe(key_event, &context) == 0);
    FM_Input_publish(&event);
    assert(key_events == 1 && context == 1);
    FM_Input_unsubscribe(key_event, &context);
    FM_Input_publish(&event);
    assert(key_events == 1);

    {
        struct FM_InputTouchReader *reader = FM_Input_touchOpen();
        struct FM_InputTouch read = {0};
        unsigned int lost = 99;
        assert(reader);
        FM_Input_touchPublish(&touch);
        assert(FM_Input_touchRead(reader, &read, &lost) == 1 && lost == 0);
        assert(read.identity == 7u && read.phase == FM_INPUT_TOUCH_DOWN);
        assert(FM_Input_touchRead(reader, &read, &lost) == 0 && lost == 0);
        FM_Input_touchClose(reader);
    }

    assert(FM_Input_take(0) == 1 && taken == 1);
    FM_Input_give(0);
    assert(given == 1);
    FM_Input_sendToStock(&event);
    assert(sent.control == 0);
    assert(FM_Input_position(1) == 1);
    FM_Input_handPosition(1, 0);
    assert(FM_Input_touchWake(0) == -1 && FM_Input_touchWake(touch_event_wake) == 0 && wakes == 1);
    assert(notifies >= 1);
    assert(FM_Input_touchDecide(7, 1) == 1 && decided == 1);
    assert(FM_Input_touchPresent());

    assert(FM_Input_keyFilterRegister(first_filter) == 0);
    assert(FM_Input_keyFilterRegister(second_filter) == 0);
    assert(FM_Input_keyFilterRegister(first_filter) == 0 && filter_count == 2);
    assert(FM_Input_keyFilterDispatch(5, 1, FM_INPUT_KEY_PRESS) == 1);
    assert(FM_Input_keyHeld(5) == 1 && filter_seen == 2);
    assert(FM_Input_keyFilterDispatch(5, 2, FM_INPUT_KEY_REPEAT) == 1);
    assert(FM_Input_keyFilterDispatch(5, 3, FM_INPUT_KEY_RELEASE) == 1);
    assert(FM_Input_keyHeld(5) == 0 && filter_seen == 6);
    assert(FM_Input_keyFilterDispatch(FM_INPUT_KEY_NOTIFICATION_MIN, 4, FM_INPUT_KEY_PRESS) == 0);
    assert(FM_Input_keyHeld(FM_INPUT_KEY_NOTIFICATION_MIN) == 0 && filter_seen == 8);
    assert(FM_Input_keyFilterResultRegister(filter_result) == 0);
    assert(FM_Input_keyFilterDispatch(5, 5, FM_INPUT_KEY_PRESS) == 1);
    assert(filter_result_code == 5 && filter_result_consumed == 1);
    assert(FM_Input_keyFilterRegisterFeature(feature_filter, 9) == 0);
    hidden_feature = 9;
    assert(FM_Input_keyFilterDispatch(6, 6, FM_INPUT_KEY_PRESS) == 0 && feature_calls == 0);
    hidden_feature = 0;
    assert(FM_Input_keyFilterDispatch(6, 7, FM_INPUT_KEY_PRESS) == 1 && feature_calls == 1);
    assert(FM_Input_keyFilterDispatch(6, 7, FM_INPUT_KEY_RELEASE) == 1);

    /* A swap: each press goes on as the other key, once, with its lifetime. */
    assert(FM_Input_keyFilterRegister(watch_filter) == 0);
    assert(FM_Input_keyFilterRegister(redirect_filter) == 0);
    assert(FM_Input_keyFilterResultRegister(count_result) == 0);
    results_seen = 0;
    assert(FM_Input_keyFilterDispatch(20, 8, FM_INPUT_KEY_PRESS) == FM_INPUT_KEY_TO_STOCK(21));
    assert(redirect_calls == 1 && results_seen == 2);
    assert(filter_result_code == 21 && filter_result_consumed == 0);
    assert(FM_Input_keyHeld(20) == 1 && FM_Input_keyHeld(21) == 1);
    assert(redirected_seen[20] == 0 && redirected_21 == 1 && FM_Input_keyRedirected() == 0);
    assert(FM_Input_keyFilterDispatch(20, 8, FM_INPUT_KEY_REPEAT) == FM_INPUT_KEY_TO_STOCK(21));
    assert(FM_Input_keyFilterDispatch(20, 8, FM_INPUT_KEY_RELEASE) == FM_INPUT_KEY_TO_STOCK(21));
    assert(FM_Input_keyHeld(20) == 0 && FM_Input_keyHeld(21) == 0);
    assert(FM_Input_keyFilterDispatch(21, 9, FM_INPUT_KEY_PRESS) == FM_INPUT_KEY_TO_STOCK(20));
    assert(FM_Input_keyFilterDispatch(21, 9, FM_INPUT_KEY_RELEASE) == FM_INPUT_KEY_TO_STOCK(20));
    assert(FM_Input_keyHeld(21) == 0 && FM_Input_keyHeld(20) == 0);

    /* A redirect to the key itself is not taken. */
    assert(FM_Input_keyFilterDispatch(24, 10, FM_INPUT_KEY_PRESS) == 0);
    assert(FM_Input_keyFilterDispatch(24, 10, FM_INPUT_KEY_RELEASE) == 0);

    /* The new key meets the remaining filters: one of them takes it, and its
     * release is that filter's too. */
    filter_seen = 0;
    assert(FM_Input_keyFilterDispatch(25, 11, FM_INPUT_KEY_PRESS) == 1);
    assert(FM_Input_keyHeld(25) == 1 && FM_Input_keyHeld(5) == 1 && filter_seen == 2);
    assert(FM_Input_keyFilterDispatch(25, 11, FM_INPUT_KEY_RELEASE) == 1);
    assert(FM_Input_keyHeld(25) == 0 && FM_Input_keyHeld(5) == 0);

    /* A withdrawn filter gets no release of a press it took, and neither does
     * a filter registered later in its slot. A redirect it answered holds. */
    {
        unsigned int registered = filter_count;
        assert(FM_Input_keyFilterUnregister(leaving_filter) == 0 && filter_count == registered);
        assert(FM_Input_keyFilterRegister(leaving_filter) == 0 && filter_count == registered + 1);
        assert(FM_Input_keyFilterDispatch(26, 12, FM_INPUT_KEY_PRESS) == 1);
        assert(FM_Input_keyFilterDispatch(27, 12, FM_INPUT_KEY_PRESS) == FM_INPUT_KEY_TO_STOCK(28));
        assert(FM_Input_keyFilterUnregister(leaving_filter) == 0 && filter_count == registered);
        assert(FM_Input_keyFilterRegister(late_filter) == 0 && filter_count == registered + 1);
        leaving_calls = 0;
        assert(FM_Input_keyFilterDispatch(26, 12, FM_INPUT_KEY_RELEASE) == 0);
        assert(FM_Input_keyFilterDispatch(27, 12, FM_INPUT_KEY_RELEASE) == FM_INPUT_KEY_TO_STOCK(28));
        assert(leaving_calls == 0 && late_calls == 0);
        assert(FM_Input_keyHeld(27) == 0 && FM_Input_keyHeld(28) == 0);
        /* An emptied slot below the newest filter keeps the order. */
        assert(FM_Input_keyFilterUnregister(redirect_filter) == 0 && filter_count == registered + 1);
        assert(FM_Input_keyFilterDispatch(20, 13, FM_INPUT_KEY_PRESS) == 0 && late_calls == 1);
        assert(FM_Input_keyFilterUnregister(late_filter) == 0 && filter_count == registered - 1);
    }
    return 0;
}
