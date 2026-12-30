#include "fm_input.h"
#include "target/fm_input_provider.h"

#define SUBSCRIBERS 4
#define TOUCH_READERS 4

struct EventSlot {
    FM_InputEventFn fn;
    void *context;
};

static struct EventSlot events[SUBSCRIBERS];
static struct FM_InputTouchReader touch_readers[TOUCH_READERS];
static unsigned int touch_reader_open[TOUCH_READERS];

struct FM_InputCapabilities FM_Input_capabilities(void)
{
    return FM_Input_providerCapabilities();
}

unsigned int FM_Input_controlCount(void)
{
    return FM_Input_providerControlCount();
}

int FM_Input_control(unsigned int index, struct FM_InputControl *out)
{
    if (!out) return 0;
    return FM_Input_providerControl(index, out);
}

int FM_Input_subscribe(FM_InputEventFn fn, void *context)
{
    unsigned int token, i;
    int result = -1;
    if (!fn) return -1;
    token = FM_Input_providerEnter();
    for (i = 0; i < SUBSCRIBERS; ++i)
        if (events[i].fn == fn && events[i].context == context) result = 0;
    for (i = 0; i < SUBSCRIBERS && result < 0; ++i)
        if (!events[i].fn) {
            events[i].fn = fn;
            events[i].context = context;
            result = 0;
        }
    FM_Input_providerLeave(token);
    return result;
}

void FM_Input_unsubscribe(FM_InputEventFn fn, void *context)
{
    unsigned int token, i;
    if (!fn) return;
    token = FM_Input_providerEnter();
    for (i = 0; i < SUBSCRIBERS; ++i)
        if (events[i].fn == fn && events[i].context == context) {
            events[i].fn = 0;
            events[i].context = 0;
        }
    FM_Input_providerLeave(token);
}

void FM_Input_publish(const struct FM_InputEvent *event)
{
    unsigned int token, i;
    struct EventSlot copy[SUBSCRIBERS];
    if (!event) return;
    token = FM_Input_providerEnter();
    for (i = 0; i < SUBSCRIBERS; ++i) copy[i] = events[i];
    FM_Input_providerLeave(token);
    for (i = 0; i < SUBSCRIBERS; ++i)
        if (copy[i].fn) copy[i].fn(event, copy[i].context);
}

struct FM_InputTouchReader *FM_Input_touchOpen(void)
{
    unsigned int token, i;
    const struct FM_InputTouchRing *ring = FM_Input_providerTouchRing();
    struct FM_InputTouchReader *reader = 0;
    token = FM_Input_providerEnter();
    if (ring && ring->capacity) {
        for (i = 0; i < TOUCH_READERS; ++i)
            if (!touch_reader_open[i]) {
                touch_readers[i].tail = *ring->head;
                touch_reader_open[i] = 1;
                reader = &touch_readers[i];
                break;
            }
    }
    FM_Input_providerLeave(token);
    return reader;
}

void FM_Input_touchClose(struct FM_InputTouchReader *reader)
{
    unsigned int token, i;
    if (!reader) return;
    token = FM_Input_providerEnter();
    for (i = 0; i < TOUCH_READERS; ++i)
        if (&touch_readers[i] == reader) {
            touch_reader_open[i] = 0;
            reader->tail = 0;
        }
    FM_Input_providerLeave(token);
}

int FM_Input_touchRead(struct FM_InputTouchReader *reader,
                       struct FM_InputTouch *out, unsigned int *lost)
{
    const struct FM_InputTouchRing *ring = FM_Input_providerTouchRing();
    unsigned int token, position, head, dropped = 0;
    int result = 0;
    if (!reader || !out || !ring || !ring->capacity) {
        if (lost) *lost = 0;
        return 0;
    }
    token = FM_Input_providerEnter();
    position = reader->tail;
    head = *ring->head;
    if (head - position >= ring->capacity) {
        dropped = head - position - (ring->capacity - 1u);
        position = head - (ring->capacity - 1u);
        __sync_synchronize();
    }
    if (position != head) {
        __sync_synchronize();
        *out = ring->slots[position % ring->capacity];
        __sync_synchronize();
        reader->tail = position + 1u;
        result = 1;
    }
    FM_Input_providerLeave(token);
    if (lost) *lost = dropped;
    return result;
}

void FM_Input_touchPublish(const struct FM_InputTouch *touch)
{
    const struct FM_InputTouchRing *ring = FM_Input_providerTouchRing();
    unsigned int token, head;
    if (!touch || !ring || !ring->capacity) return;
    token = FM_Input_providerEnter();
    head = *ring->head;
    __sync_synchronize();
    ring->slots[head % ring->capacity] = *touch;
    __sync_synchronize();
    *ring->head = head + 1u;
    FM_Input_providerLeave(token);
    FM_Input_providerTouchNotify();
}

int FM_Input_touchWake(void (*wake)(void))
{
    if (!wake) return -1;
    return FM_Input_providerTouchWake(wake);
}

int FM_Input_take(unsigned int control) { return FM_Input_providerTake(control); }
void FM_Input_give(unsigned int control) { FM_Input_providerGive(control); }
void FM_Input_sendToStock(const struct FM_InputEvent *event)
{
    if (event) FM_Input_providerSendToStock(event);
}
int FM_Input_position(unsigned int control) { return FM_Input_providerPosition(control); }
void FM_Input_handPosition(unsigned int control, int position)
{
    FM_Input_providerHandPosition(control, position);
}

/* lib/features answers whether a registering mod's feature is hidden; a
 * build without it runs every filter. */
extern int fm_feature_hidden(unsigned int key) __attribute__((weak));

void (*FM_Input_keyFilterResultObserver)(unsigned int, unsigned int, unsigned int, int);

static const struct FM_InputKeyFilterStore *key_filters(void)
{
    return FM_Input_providerKeyFilters();
}

enum FM_InputCodeKind FM_Input_codeKind(unsigned int code)
{
    return FM_Input_providerCodeKind(code);
}

int FM_Input_keyFilterRegisterFeature(FM_InputKeyFilterFn filter, unsigned int feature)
{
    const struct FM_InputKeyFilterStore *store = key_filters();
    unsigned int i, count;
    if (!store || !filter) return -22;
    count = *store->count;
    for (i = 0; i < count && i < FM_INPUT_KEY_FILTER_LIMIT; ++i)
        if (store->entries[i].filter == filter) return 0;
    if (count >= FM_INPUT_KEY_FILTER_LIMIT) {
        /* A slot an unregister emptied below the newest filter. */
        for (i = 0; i < FM_INPUT_KEY_FILTER_LIMIT && store->entries[i].filter; ++i) {}
        if (i == FM_INPUT_KEY_FILTER_LIMIT) return -28;
        store->entries[i].feature = feature;
        __sync_synchronize();
        store->entries[i].filter = filter;
        return 0;
    }
    store->entries[count].filter = filter;
    store->entries[count].feature = feature;
    __sync_synchronize();
    *store->count = count + 1;
    return 0;
}

int FM_Input_keyFilterUnregister(FM_InputKeyFilterFn filter)
{
    const struct FM_InputKeyFilterStore *store = key_filters();
    unsigned int i, event, count;
    if (!store || !filter) return -22;
    count = *store->count;
    for (i = 0; i < count && i < FM_INPUT_KEY_FILTER_LIMIT; ++i) {
        if (store->entries[i].filter != filter) continue;
        store->entries[i].filter = 0;
        /* A later filter in this slot must not get the release of a press it
         * never saw. */
        for (event = 0; event < FM_INPUT_KEY_EVENT_LIMIT; ++event)
            store->events[event].filters &= ~(1u << i);
        __sync_synchronize();
        while (count && !store->entries[count - 1].filter) --count;
        *store->count = count;
        break;
    }
    return 0;
}

int (FM_Input_keyFilterRegister)(FM_InputKeyFilterFn filter)
{
    return FM_Input_keyFilterRegisterFeature(filter, 0);
}

static int key_filter_event_index(unsigned int code)
{
    const struct FM_InputKeyFilterStore *store = key_filters();
    unsigned int i;
    for (i = 0; i < FM_INPUT_KEY_EVENT_LIMIT; ++i)
        if (store->events[i].active && store->events[i].code == code) return (int)i;
    return -1;
}

static int key_filter_free_event_index(void)
{
    const struct FM_InputKeyFilterStore *store = key_filters();
    unsigned int i;
    for (i = 0; i < FM_INPUT_KEY_EVENT_LIMIT; ++i)
        if (!store->events[i].active) return (int)i;
    return -1;
}

/* A redirect answer a press of code may take: to another key of the body. */
static int redirect_allowed(unsigned int code, int answer)
{
    unsigned int target;
    if (!FM_INPUT_KEY_IS_TO_STOCK(answer)) return 0;
    target = FM_INPUT_KEY_TO_STOCK_CODE(answer);
    return target != code && FM_Input_providerCodeKind(code) == FM_INPUT_CODE_KEY &&
           FM_Input_providerCodeKind(target) == FM_INPUT_CODE_KEY;
}

/* A press (unpaired) stops at the first filter that takes or redirects it and
 * reports that filter in *redirecting when it redirected. Paired phases reach
 * every filter in mask; only taking counts there, the press's redirect holds. */
static int run_key_filters(unsigned int code, unsigned int operation, unsigned int phase,
                           unsigned int mask, int paired, unsigned int skip,
                           unsigned int *reached, unsigned int *redirecting)
{
    const struct FM_InputKeyFilterStore *store = key_filters();
    unsigned int i, count = *store->count;
    int consumed = 0;
    if (count > FM_INPUT_KEY_FILTER_LIMIT) count = FM_INPUT_KEY_FILTER_LIMIT;
    for (i = count; i > 0; --i) {
        FM_InputKeyFilterFn filter;
        unsigned int bit = 1u << (i - 1);
        int answer;
        if (paired && !(mask & bit)) continue;
        if (skip & bit) continue;
        filter = store->entries[i - 1].filter;
        if (!filter) continue;
        if (store->entries[i - 1].feature && fm_feature_hidden &&
            fm_feature_hidden(store->entries[i - 1].feature)) continue;
        if (reached) *reached |= bit;
        answer = filter(code, operation, phase);
        if (!answer) continue;
        if (FM_INPUT_KEY_IS_TO_STOCK(answer)) {
            if (paired || !redirect_allowed(code, answer)) continue;
            if (redirecting) *redirecting = bit;
            return answer;
        }
        consumed = 1;
        if (!paired) break;
    }
    return consumed;
}

/* One code's step of a packet: 1 taken, 0 unchanged, or the redirect the
 * press took (a later phase follows the press's redirect). */
static int dispatch_key_lifetime(unsigned int code, unsigned int operation,
                                 unsigned int phase, unsigned int skip,
                                 unsigned int *redirecting)
{
    const struct FM_InputKeyFilterStore *store = key_filters();
    unsigned int mask = 0, redirect;
    int index, answer;
    /* Only a key of the body has a held lifetime. Stock's notifications and
     * the other one-shot messages, and the body's states, have no matching
     * release to retire a slot. */
    if (FM_Input_providerCodeKind(code) != FM_INPUT_CODE_KEY)
        return run_key_filters(code, operation, phase, 0, 0, 0, 0, 0);
    if (phase == FM_INPUT_KEY_PRESS) {
        index = key_filter_event_index(code);
        if (index < 0) index = key_filter_free_event_index();
        else store->events[index].active = 0;
        answer = run_key_filters(code, operation, phase, 0, 0, skip, &mask, redirecting);
        if (index >= 0) {
            store->events[index].code = code;
            store->events[index].filters = mask;
            store->events[index].redirect = FM_INPUT_KEY_IS_TO_STOCK(answer) ?
                FM_INPUT_KEY_TO_STOCK_CODE(answer) + 1u : 0u;
            __sync_synchronize();
            store->events[index].active = 1;
        }
        return answer;
    }
    index = key_filter_event_index(code);
    if (index < 0) return run_key_filters(code, operation, phase, 0, 0, 0, 0, 0);
    mask = store->events[index].filters;
    redirect = store->events[index].redirect;
    if (phase == FM_INPUT_KEY_RELEASE) store->events[index].active = 0;
    answer = run_key_filters(code, operation, phase, mask, 1, 0, 0, 0);
    /* A redirected press's later phases are the new key's: they follow it
     * whatever the original key's filters answer, or that key stays held. */
    return redirect ? FM_INPUT_KEY_TO_STOCK(redirect - 1u) : answer;
}

static void report_key_result(unsigned int code, unsigned int operation,
                              unsigned int phase, int consumed)
{
    const struct FM_InputKeyFilterStore *store = key_filters();
    unsigned int i, count = *store->result_count;
    for (i = 0; i < count && i < FM_INPUT_KEY_FILTER_LIMIT; ++i)
        store->results[i](code, operation, phase, consumed);
    if (FM_Input_keyFilterResultObserver)
        FM_Input_keyFilterResultObserver(code, operation, phase, consumed);
}

int FM_Input_keyFilterResultRegister(FM_InputKeyFilterResultFn observer)
{
    const struct FM_InputKeyFilterStore *store = key_filters();
    unsigned int i, count;
    if (!store || !observer) return -22;
    count = *store->result_count;
    for (i = 0; i < count && i < FM_INPUT_KEY_FILTER_LIMIT; ++i)
        if (store->results[i] == observer) return 0;
    if (count >= FM_INPUT_KEY_FILTER_LIMIT) return -28;
    store->results[count] = observer;
    __sync_synchronize();
    *store->result_count = count + 1;
    return 0;
}

/* Set for the steps of a dispatch after its first redirect. Filters run on
 * the UI task, one packet at a time. */
static int redirecting_dispatch;
int FM_Input_keyRedirected(void) { return redirecting_dispatch; }

int FM_Input_keyFilterDispatch(unsigned int code, unsigned int operation,
                               unsigned int phase)
{
    unsigned int skip = 0, steps;
    int answer = 0, redirected = 0, outer = redirecting_dispatch;
    if (!key_filters()) return 0;
    /* Each redirect adds its filter to skip, so a packet visits at most one
     * code per filter. */
    for (steps = 0; steps <= FM_INPUT_KEY_FILTER_LIMIT; ++steps) {
        unsigned int redirecting = 0;
        answer = dispatch_key_lifetime(code, operation, phase, skip, &redirecting);
        report_key_result(code, operation, phase, answer != 0);
        if (!FM_INPUT_KEY_IS_TO_STOCK(answer)) break;
        code = FM_INPUT_KEY_TO_STOCK_CODE(answer);
        skip |= redirecting;
        redirected = redirecting_dispatch = 1;
    }
    redirecting_dispatch = outer;
    if (FM_INPUT_KEY_IS_TO_STOCK(answer)) return answer;
    return answer ? 1 : redirected ? FM_INPUT_KEY_TO_STOCK(code) : 0;
}

int FM_Input_keyHeld(unsigned int code)
{
    if (FM_Input_providerCodeKind(code) != FM_INPUT_CODE_KEY) return 0;
    return key_filter_event_index(code) >= 0;
}

int FM_Input_touchDecide(unsigned int identity, int claimed)
{
    return FM_Input_providerTouchDecide(identity, claimed);
}
int FM_Input_touchPresent(void) { return FM_Input_providerTouchPresent(); }
int FM_Input_touchStockEnabled(void) { return FM_Input_providerTouchStockEnabled(); }
