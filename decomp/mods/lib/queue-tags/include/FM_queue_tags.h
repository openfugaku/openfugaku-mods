#ifndef FM_QUEUE_TAGS_H
#define FM_QUEUE_TAGS_H
#include <stdint.h>
#define FM_QUEUE_TAG_CAPACITY 128U
struct FM_queue_tag {
    unsigned int command, queue, flags, sequence;
};
/* The caller owns one zeroed table per set of queues and shares it between its producers and consumers. */
struct FM_queue_tags {
    struct {
        uintptr_t key;
        struct FM_queue_tag tag;
    } entries[FM_QUEUE_TAG_CAPACITY];
    volatile unsigned int busy;
    volatile unsigned int busy_refusals, full_refusals;
};
/* Keys identify live allocated messages, never a mutable current-mode value.
 * Sequence is unique while any cancellation for an older allocation can run.
 * Metadata stays in the table; no native message or payload is changed.
 * These operations attempt the lock at most256 times and return0 on contention or missing/full
 * entries. A miss never changes output. Consumers must decline their policy
 * when metadata is unavailable, and report that loss rather than guess flags.
 */
int FM_queue_tag_put(struct FM_queue_tags *tags, uintptr_t key, const struct FM_queue_tag *tag);
int FM_queue_tag_take(struct FM_queue_tags *tags, uintptr_t key, struct FM_queue_tag *tag);
int FM_queue_tag_cancel(struct FM_queue_tags *tags, uintptr_t key, unsigned int sequence);
/* Lifecycle boundary; caller must also reject older producers still in flight. */
int FM_queue_tags_clear(struct FM_queue_tags *tags);
#endif
