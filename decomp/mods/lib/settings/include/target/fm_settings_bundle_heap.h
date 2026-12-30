#ifndef FM_SETTINGS_BUNDLE_HEAP_H
#define FM_SETTINGS_BUNDLE_HEAP_H

/* RECIPES.JSN's 64 KB text and 64 KB write buffer are blocks of stock's heap (malloc 0xdcf7cc), held
 * only while needed: the text from the read until the card leaves (after the load and after each save
 * it is moved into a block of its own size), the write buffer while a save uses it.
 * This timer never calls the heap: it asks (a block's size in a slot) and posts bundle_heap_ui to the
 * `ui` task, which takes the block (never during a shot) and gives back the blocks the timer retired.
 * The timer uses a block from the next tick on; until then the read or the save waits (a refusal waits
 * BUNDLE_HEAP_BACKOFF ticks before it asks again: nothing is dropped, a save is retried, as a busy card is).
 * Same buffers' bytes as the static ones were: output unchanged. */
#define BUNDLE_LINE 64u
#define BUNDLE_HEAP_BACKOFF 10
#define BUNDLE_RETIRED 16
struct bundle_slot {
    void *volatile fresh;                   /* a block the ui task took for `want`, not used yet */
    volatile unsigned int want,fresh_size,refused;
    void *block;int capacity;               /* the block in use (timer only) */
};
extern struct bundle_slot bundle_text_slot, bundle_output_slot;
extern int bundle_heap_backoff, bundle_heap_wait, bundle_heap_post_age;
extern volatile unsigned int bundle_heap_posted;
/* Debug/tests: [0] blocks held now (taken, not given back), [1] heap refusals, [2] retirements that found
 * no free slot (the block is kept: never happens while the ui task runs), [3] blocks taken in all. */
extern volatile int x70_settings_heap[4];

/* The first whole cache line inside a block. */
char *bundle_heap_aligned(void *block);
/* Ask the ui task for the blocks the slots want and give back the retired ones. */
void bundle_heap_post(void);
void bundle_heap_retire(void *block);
/* A block of at least `bytes` for a slot (its old block retired), else 0 and asked for. */
char *bundle_heap_take(struct bundle_slot *slot, unsigned int bytes);
void bundle_heap_drop(struct bundle_slot *slot);

#endif
