#ifndef FILM_LIVE_OVERRIDE_H
#define FILM_LIVE_OVERRIDE_H

/* Early-registered policies for a processor adapter's live-image producer. Select the
 * highest-priority active policy once per native copy, before any word. Its
 * unowned fields retain the stock value; lower policies do not leak into them.
 * Word addresses belong to that adapter's register contract. The adapter must
 * exclude still processing, including registers shared by live and still jobs.
 * No policy changes the shadow or still banks. Word callbacks never block
 * or write RAM/MMIO. An optional observer records each final live word in RAM,
 * even while its policy is inactive. It must not modify processing state.
 * Priority values must be distinct; registration returns 0 or -16. */
typedef unsigned int (*film_live_word_fn)(unsigned int address, unsigned int stock);
struct film_live_override {
    unsigned int priority;
    int (*active)(void);
    film_live_word_fn word;
    void (*observe)(unsigned int address, unsigned int value);
    /* Return 1 with an effective live input, or 0 to decline. Independent of
     * the bank predicate, so a stock-curve probe can still fix input gain.
     * Highest accepting priority wins; no saved preference is changed. */
    int (*dynamic_range)(int requested, int *effective);
    /* Native centi-EV after dial conversion, with the queued snapshot's
     * record mode. Highest accepting priority wins; no preference write. */
    int (*exposure_compensation)(int record_mode, int requested, int *effective);
    /* XPP descriptor publisher only. Take a stable copy in provider-owned
     * storage indexed by publication slot. A null snapshot defers the copy
     * override. Both callbacks run inside the reserved publication scope. */
    const void *(*snapshot)(unsigned int slot);
    unsigned int (*snapshot_word)(const void *snapshot, unsigned int address, unsigned int stock);
    /* A completed full-mask XPP refresh with this exact snapshot. It
     * confirms descriptor writes. Return zero to retry the report. */
    int (*snapshot_published)(const void *snapshot);
};
struct film_live_override_state {
    const struct film_live_override *policy;
    struct film_live_override_state *next;
};
int film_register_live_override(const struct film_live_override *policy,
                                struct film_live_override_state *state);


/* Processor adapters share this registry; a producer chooses once per copy. */
const struct film_live_override *film_live_override_selected(void);
struct film_live_override_state *film_live_override_first(void);
int film_live_override_has_observers(void);

#endif
