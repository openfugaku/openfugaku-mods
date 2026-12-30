/* Focal's topic-keyed shooting-display banner service. */
#include "focal_banners.h"

#include "fm_focal_host.h"
#include "focal_ui.h"
#include "x70_clay.h"
#include "x70mod.h"
#include "fm_elapsed.h"

#include <limits.h>
#include <string.h>

#define BANNER_SLOT_COUNT (FOCAL_BANNER_CAPACITY + 2u)
#define COLUMN_TOP 120.0f
#define COLUMN_BOTTOM_RESERVE 96.0f
#define COLUMN_GAP 8u
#define ALERT_GAP 12u

enum BannerState { BANNER_FREE, BANNER_ACTIVE, BANNER_RETIRED };

struct BannerEntry {
    struct Focal_Banner banner;
    unsigned int raised_at_ms;
    unsigned int order;
    enum Focal_BannerOutcome retired_outcome;
    unsigned char props[FOCAL_BANNER_PROPS_MAX];
    unsigned char state;
    unsigned char timing_pending;
};

struct BannerSnapshot {
    struct Focal_Banner banner;
    unsigned int order;
    unsigned char props[FOCAL_BANNER_PROPS_MAX];
};


struct BannerOutcomeCall {
    const char *topic;
    enum Focal_BannerOutcome outcome;
    void (*callback)(const char *, enum Focal_BannerOutcome, void *);
    void *context;
};

/* The table and the layout run only on the UI task. Any other task posts a
 * request through the lock-free ring below and never reads or writes the
 * table, so a caller that preempts the UI task cannot make it wait. */
#define BANNER_REQUEST_COUNT 8u
#define BANNER_REQUEST_DROPPED (-2)

enum BannerRequestKind { BANNER_REQUEST_RAISE, BANNER_REQUEST_DISMISS };

struct BannerRequest {
    struct Focal_Banner banner;
    enum BannerRequestKind kind;
    unsigned int published; /* ticket + 1, set after the payload */
    unsigned char props[FOCAL_BANNER_PROPS_MAX];
};

/* One shared section: producers claim a ticket, the UI task drains in order. */
static X70_SHARED struct {
    struct BannerRequest requests[BANNER_REQUEST_COUNT];
    volatile unsigned int write, read, pending;
    volatile unsigned int active;
    /* Active topics, published by the UI task so another task can tell
     * whether a dismissal names something. Entries are static strings. */
    const char *topics[BANNER_SLOT_COUNT];
} banners;
/* Nine active banners fit, plus a slot to retain a screen banner's outcome
 * while its replacement is installed. Retired callbacks keep their slots
 * until the UI task delivers them. */
static X70_SHARED struct BannerEntry entries[BANNER_SLOT_COUNT];
static X70_SHARED unsigned int order_clock;

/* A caller that preempts the UI task runs here, inside the pass, where a
 * held lock would spin forever. The host check defines it; the camera keeps
 * the weak no-op. */
__attribute__((weak)) void Focal_bannersPreemptProbe(void)
{
}

static void update_active(void)
{
    unsigned int i, count = 0;
    unsigned int active = 0;
    for (i = 0; i < BANNER_SLOT_COUNT; ++i) {
        if (entries[i].state != BANNER_FREE) active = 1;
        if (entries[i].state == BANNER_ACTIVE) banners.topics[count++] = entries[i].banner.topic;
    }
    while (count < BANNER_SLOT_COUNT) banners.topics[count++] = 0;
    banners.active = active;
}

static int same_topic(const char *left, const char *right)
{
    return left && right && strcmp(left, right) == 0;
}

/* Read-only, lock-free: a dismissal for a topic that is not active and has
 * no queued raise has nothing to retire, and posting it would keep the
 * shooting layer mounted for a pass with nothing to draw. */
static int topic_known(const char *topic)
{
    unsigned int i;
    unsigned int read = banners.read, write = banners.write;
    for (i = 0; i < BANNER_SLOT_COUNT; ++i)
        if (same_topic(banners.topics[i], topic)) return 1;
    for (i = read; i != write; ++i) {
        const struct BannerRequest *request = &banners.requests[i % BANNER_REQUEST_COUNT];
        if (request->published != i + 1) break;
        if (request->kind == BANNER_REQUEST_RAISE &&
            same_topic(request->banner.topic, topic)) return 1;
    }
    return 0;
}

static int find_active(const char *topic)
{
    unsigned int i;
    for (i = 0; i < BANNER_SLOT_COUNT; ++i)
        if (entries[i].state == BANNER_ACTIVE &&
            same_topic(entries[i].banner.topic, topic)) return (int)i;
    return -1;
}

static int find_screen(void)
{
    unsigned int i;
    for (i = 0; i < BANNER_SLOT_COUNT; ++i)
        if (entries[i].state == BANNER_ACTIVE &&
            entries[i].banner.placement == FOCAL_BANNER_SCREEN) return (int)i;
    return -1;
}

static unsigned int column_count(void)
{
    unsigned int i, count = 0;
    for (i = 0; i < BANNER_SLOT_COUNT; ++i)
        if (entries[i].state == BANNER_ACTIVE &&
            entries[i].banner.placement != FOCAL_BANNER_SCREEN) ++count;
    return count;
}

static int find_free(int except)
{
    unsigned int i;
    for (i = 0; i < BANNER_SLOT_COUNT; ++i)
        if ((int)i != except && entries[i].state == BANNER_FREE) return (int)i;
    return -1;
}

static void clear_entry(unsigned int index)
{
    memset(&entries[index], 0, sizeof entries[index]);
    update_active();
}

static void retire_entry(unsigned int index, enum Focal_BannerOutcome outcome)
{
    struct BannerEntry *entry = &entries[index];
    if (!entry->banner.outcome) {
        clear_entry(index);
        return;
    }
    entry->retired_outcome = outcome;
    entry->state = BANNER_RETIRED;
    entry->timing_pending = 0;
    entry->banner.component = 0;
    entry->banner.props = 0;
    entry->banner.props_bytes = 0;
    memset(entry->props, 0, sizeof entry->props);
    update_active();
}

static unsigned int next_order(void)
{
    ++order_clock;
    if (!order_clock) ++order_clock;
    return order_clock;
}

static void write_entry(unsigned int index, const struct Focal_Banner *banner,
                               const unsigned char *props, unsigned int order)
{
    struct BannerEntry *entry = &entries[index];
    entry->banner = *banner;
    memcpy(entry->props, props, sizeof entry->props);
    entry->banner.props = entry->props;
    entry->state = BANNER_ACTIVE;
    entry->timing_pending = 1;
    entry->raised_at_ms = 0;
    entry->retired_outcome = FOCAL_BANNER_TIMED_OUT;
    entry->order = order;
    update_active();
}

static int reserve_request(unsigned int *ticket)
{
    for (;;) {
        unsigned int write = banners.write;
        if (write - banners.read >= BANNER_REQUEST_COUNT) return -1;
        if (__sync_bool_compare_and_swap(&banners.write, write, write + 1)) {
            *ticket = write;
            return 0;
        }
    }
}

static int post_request(const struct Focal_Banner *banner, enum BannerRequestKind kind)
{
    struct BannerRequest *request;
    unsigned int ticket;
    if (reserve_request(&ticket)) return -1;
    request = &banners.requests[ticket % BANNER_REQUEST_COUNT];
    request->kind = kind;
    request->banner = *banner;
    request->banner.props = 0;
    memset(request->props, 0, sizeof request->props);
    if (banner->props_bytes) memcpy(request->props, banner->props, banner->props_bytes);
    /* Count a queued raise before it becomes drainable, so the UI task's
     * decrement can never run first. */
    if (kind == BANNER_REQUEST_RAISE) __sync_fetch_and_add(&banners.pending, 1);
    __sync_synchronize();
    request->published = ticket + 1;
    FM_FocalHost_changed();
    return 0;
}

/* UI task: place a queued raise in the table, keeping a same-topic banner's
 * identity and replacing the screen banner the way stock does. */
static void apply_raise(const struct Focal_Banner *banner, const unsigned char *props)
{
    int active, screen, destination;
    unsigned int order;
    active = find_active(banner->topic);
    screen = find_screen();
    if (active >= 0) {
        const int was_column = entries[active].banner.placement != FOCAL_BANNER_SCREEN;
        const int becomes_column = banner->placement != FOCAL_BANNER_SCREEN;
        if (was_column && !becomes_column) {
            /* The move frees one of the shared column/alert positions. */
        } else if (!was_column && becomes_column &&
                   column_count() >= FOCAL_BANNER_CAPACITY) {
            return;
        }
        if (banner->placement == FOCAL_BANNER_SCREEN && screen >= 0 && screen != active) {
            if (entries[screen].banner.outcome) {
                destination = find_free(active);
                if (destination < 0) return;
                retire_entry((unsigned int)screen, FOCAL_BANNER_REPLACED);
            } else {
                clear_entry((unsigned int)screen);
            }
        }
        order = entries[active].banner.placement == banner->placement ?
            entries[active].order : next_order();
        write_entry((unsigned int)active, banner, props, order);
    } else {
        if (banner->placement != FOCAL_BANNER_SCREEN &&
            column_count() >= FOCAL_BANNER_CAPACITY) return;
        if (banner->placement == FOCAL_BANNER_SCREEN && screen >= 0 &&
            !entries[screen].banner.outcome) {
            destination = screen;
            clear_entry((unsigned int)screen);
        } else {
            destination = find_free(-1);
            if (destination < 0) return;
            if (banner->placement == FOCAL_BANNER_SCREEN && screen >= 0)
                retire_entry((unsigned int)screen, FOCAL_BANNER_REPLACED);
        }
        write_entry((unsigned int)destination, banner, props, next_order());
    }
}

/* UI task: apply every request a producer has finished publishing, in the
 * order tickets were claimed. A producer still writing its payload is left
 * for the next pass; the UI task never waits for it. */
static void drain_requests_ui(void)
{
    for (;;) {
        unsigned int read = banners.read;
        struct BannerRequest *request;
        enum BannerRequestKind kind;
        if (read == banners.write) break;
        request = &banners.requests[read % BANNER_REQUEST_COUNT];
        if (request->published != read + 1) break;
        __sync_synchronize();
        /* The slot is released below and a producer may reuse it at once. */
        kind = request->kind;
        if (kind == BANNER_REQUEST_RAISE)
            apply_raise(&request->banner, request->props);
        else {
            int active = find_active(request->banner.topic);
            if (active >= 0) retire_entry((unsigned int)active, FOCAL_BANNER_DISMISSED);
        }
        request->published = 0;
        __sync_synchronize();
        banners.read = read + 1;
        if (kind == BANNER_REQUEST_RAISE) __sync_fetch_and_sub(&banners.pending, 1);
    }
}

int Focal_bannerRaise(const struct Focal_Banner *banner)
{
    if (!banner || !banner->topic || !banner->topic[0] || !banner->component ||
        banner->placement < FOCAL_BANNER_COLUMN || banner->placement > FOCAL_BANNER_SCREEN ||
        banner->props_bytes > FOCAL_BANNER_PROPS_MAX ||
        (banner->props_bytes && !banner->props) || banner->duration_ms > INT_MAX)
        return -1;
    return post_request(banner, BANNER_REQUEST_RAISE) ? BANNER_REQUEST_DROPPED : 0;
}

void Focal_bannerDismiss(const char *topic)
{
    struct Focal_Banner dismiss = {0};
    if (!topic || !topic[0] || !topic_known(topic)) return;
    dismiss.topic = topic;
    (void)post_request(&dismiss, BANNER_REQUEST_DISMISS);
}

static int has_active_timed(void)
{
    unsigned int i;
    for (i = 0; i < BANNER_SLOT_COUNT; ++i)
        if (entries[i].state == BANNER_ACTIVE && entries[i].banner.duration_ms)
            return 1;
    return 0;
}

static int expired(unsigned int now, const struct BannerEntry *entry)
{
    return FM_Elapsed_reached(now, FM_Elapsed_deadline(entry->raised_at_ms, entry->banner.duration_ms));
}

static int drain_outcomes_ui(void)
{
    int drained = 0;
    for (;;) {
        struct BannerOutcomeCall call = {0};
        unsigned int i;
        for (i = 0; i < BANNER_SLOT_COUNT; ++i) {
            if (entries[i].state != BANNER_RETIRED) continue;
            call.topic = entries[i].banner.topic;
            call.outcome = entries[i].retired_outcome;
            call.callback = entries[i].banner.outcome;
            call.context = entries[i].banner.context;
            clear_entry(i);
            break;
        }
        if (!call.callback) break;
        call.callback(call.topic, call.outcome, call.context);
        drained = 1;
    }
    return drained;
}

/* Runs only from the UI component pass or its UI-task work callback. */
static int settle_ui(unsigned int now)
{
    unsigned int i;
    int changed = 0;
    Focal_bannersPreemptProbe();
    for (i = 0; i < BANNER_SLOT_COUNT; ++i) {
        struct BannerEntry *entry = &entries[i];
        if (entry->state != BANNER_ACTIVE) continue;
        if (entry->timing_pending) {
            entry->raised_at_ms = now;
            entry->timing_pending = 0;
        }
        if (entry->banner.duration_ms && expired(now, entry)) {
            retire_entry(i, FOCAL_BANNER_TIMED_OUT);
            changed = 1;
        }
    }
    if (drain_outcomes_ui()) changed = 1;
    if (changed) FM_FocalHost_changed();
    i = has_active_timed();
    return (int)i;
}

/* The earliest time an active timed banner runs out, once it is shown. */
static int next_deadline(unsigned int *at)
{
    unsigned int i;
    int found = 0;
    for (i = 0; i < BANNER_SLOT_COUNT; ++i) {
        const struct BannerEntry *entry = &entries[i];
        if (entry->state != BANNER_ACTIVE || !entry->banner.duration_ms ||
            entry->timing_pending) continue;
        const unsigned int deadline = entry->raised_at_ms + entry->banner.duration_ms;
        if (!found || (int)(deadline - *at) < 0) *at = deadline;
        found = 1;
    }
    return found;
}

/* A timed banner asks for one frame, at its deadline: none runs between. */
static void wait_for_deadline(uint16_t layer)
{
    unsigned int at;
    if (next_deadline(&at)) Focal_startMotionAt(layer, (double)at);
}

static int deadline_move(void *state, uint16_t layer, double now_ms)
{
    (void)state;
    (void)settle_ui((unsigned int)now_ms);
    wait_for_deadline(layer);
    return 0;
}

static int deadline_place(void *state, uint16_t layer, double now_ms)
{
    (void)state;
    (void)now_ms;
    wait_for_deadline(layer);
    return 0;
}

int Focal_BannersShown(void)
{
    return banners.active != 0 || banners.pending != 0;
}

int Focal_bannersShownBesides(const char *topic)
{
    unsigned int i, read = banners.read, write = banners.write;
    for (i = 0; i < BANNER_SLOT_COUNT; ++i)
        if (entries[i].state == BANNER_ACTIVE && !same_topic(entries[i].banner.topic, topic))
            return 1;
    for (i = read; i != write; ++i) {
        const struct BannerRequest *request = &banners.requests[i % BANNER_REQUEST_COUNT];
        if (request->published != i + 1) return 1;
        if (request->kind == BANNER_REQUEST_RAISE && !same_topic(request->banner.topic, topic))
            return 1;
    }
    return 0;
}

int Focal_bannersCoverAnyScreen(void)
{
    unsigned int i, read = banners.read, write = banners.write;
    for (i = 0; i < BANNER_SLOT_COUNT; ++i)
        if (entries[i].state == BANNER_ACTIVE && entries[i].banner.any_screen) return 1;
    for (i = read; i != write; ++i) {
        const struct BannerRequest *request = &banners.requests[i % BANNER_REQUEST_COUNT];
        if (request->published != i + 1) break;
        if (request->kind == BANNER_REQUEST_RAISE && request->banner.any_screen) return 1;
    }
    return 0;
}

static unsigned int snapshot_entries(struct BannerSnapshot *snapshot)
{
    unsigned int i, count = 0, j;
    for (i = 0; i < BANNER_SLOT_COUNT; ++i) {
        if (entries[i].state != BANNER_ACTIVE) continue;
        snapshot[count].banner = entries[i].banner;
        snapshot[count].order = entries[i].order;
        memcpy(snapshot[count].props, entries[i].props, sizeof snapshot[count].props);
        snapshot[count].banner.props = snapshot[count].props;
        ++count;
    }
    for (i = 1; i < count; ++i) {
        struct BannerSnapshot moving = snapshot[i];
        j = i;
        while (j && snapshot[j - 1].order > moving.order) {
            snapshot[j] = snapshot[j - 1];
            --j;
        }
        snapshot[j] = moving;
    }
    /* Insertion sort copies props inline; restore pointers after each move. */
    for (i = 0; i < count; ++i) snapshot[i].banner.props = snapshot[i].props;
    return count;
}

void Focal_Banners(void)
{
    FOCAL_COMPONENT(Focal_Banners) {
        struct BannerSnapshot snapshot[BANNER_SLOT_COUNT];
        unsigned int count, i, alerts = 0;
        Clay_Dimensions size;
        const int shown_before = Focal_BannersShown();
        drain_requests_ui();
        const int timed = settle_ui((unsigned int)Focal_nowMs());

        count = snapshot_entries(snapshot);
        if (!count) {
            if (shown_before) FM_FocalHost_changed();
            return;
        }
        if (timed) {
            const Clay_ElementId deadline = FOCAL_ID("banner-deadline");
            FOCAL_LAYER(deadline, .floating = {.attachTo = CLAY_ATTACH_TO_PARENT}) {}
            Focal_own(deadline.id, 0, deadline_move, deadline_place, 0);
            const uint16_t layer = Focal_Layer_index(deadline.id);
            if (layer != FOCAL_LAYER_NONE) wait_for_deadline(layer);
        }
        size = Focal_screenSize();
        for (i = 0; i < count; ++i)
            if (snapshot[i].banner.placement == FOCAL_BANNER_ALERTS) ++alerts;

        for (i = 0; i < count; ++i) {
            if (snapshot[i].banner.placement != FOCAL_BANNER_SCREEN) continue;
            CLAY(FOCAL_ID("banner-screen"), {
                .layout = {
                    .sizing = {CLAY_SIZING_FIXED(size.width), CLAY_SIZING_FIXED(size.height)},
                    .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER},
                },
                .floating = {
                    .attachTo = CLAY_ATTACH_TO_PARENT,
                    .attachPoints = {CLAY_ATTACH_POINT_CENTER_CENTER,
                                     CLAY_ATTACH_POINT_CENTER_CENTER},
                    .zIndex = FOCAL_BANNER_Z + 1,
                },
            }) {
                FOCAL_KEYED(snapshot[i].banner.topic) {
                    snapshot[i].banner.component(snapshot[i].banner.props);
                }
            }
            return;
        }

        {
            float column_height = size.height - COLUMN_TOP - COLUMN_BOTTOM_RESERVE;
            if (column_height < 0) column_height = 0;
            CLAY(FOCAL_ID("banner-column"), {
                .layout = {
                    .sizing = {CLAY_SIZING_FIXED(size.width),
                               CLAY_SIZING_FIXED(column_height)},
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .childAlignment = {.x = CLAY_ALIGN_X_CENTER},
                    .childGap = COLUMN_GAP,
                },
                .floating = {
                    .attachTo = CLAY_ATTACH_TO_PARENT,
                    .attachPoints = {CLAY_ATTACH_POINT_CENTER_TOP,
                                     CLAY_ATTACH_POINT_CENTER_TOP},
                    .offset = {0, COLUMN_TOP},
                    .clipTo = CLAY_CLIP_TO_ATTACHED_PARENT,
                    .zIndex = FOCAL_BANNER_Z,
                },
                .clip = {.vertical = true},
            }) {
                if (alerts) {
                    CLAY(FOCAL_ID("banner-alert-row"), {
                        .layout = {
                            .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                            .layoutDirection = CLAY_LEFT_TO_RIGHT,
                            .childAlignment = {.x = CLAY_ALIGN_X_CENTER},
                            .childGap = ALERT_GAP,
                        },
                    }) {
                        for (i = 0; i < count; ++i) {
                            if (snapshot[i].banner.placement != FOCAL_BANNER_ALERTS) continue;
                            FOCAL_KEYED(snapshot[i].banner.topic) {
                                snapshot[i].banner.component(snapshot[i].banner.props);
                            }
                        }
                    }
                }
                for (i = 0; i < count; ++i) {
                    if (snapshot[i].banner.placement != FOCAL_BANNER_COLUMN) continue;
                    FOCAL_KEYED(snapshot[i].banner.topic) {
                        snapshot[i].banner.component(snapshot[i].banner.props);
                    }
                }
            }
        }
    }
}
