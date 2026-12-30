#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target ("general-regs-only")
#endif
#include "FM_queue_tags.h"

static int acquire(struct FM_queue_tags *tags)
{
    unsigned int attempt;
    for(attempt=0;attempt<256;++attempt) if(__sync_bool_compare_and_swap(&tags->busy,0,1)) return 1;
    __sync_fetch_and_add(&tags->busy_refusals,1);
    return 0;
}
static void release(struct FM_queue_tags *tags) { __sync_lock_release(&tags->busy); }

int FM_queue_tag_put(struct FM_queue_tags *tags, uintptr_t key, const struct FM_queue_tag *tag)
{
    unsigned int i, free=FM_QUEUE_TAG_CAPACITY;
    if(!key || !tag || !acquire(tags)) return 0;
    for(i=0;i<FM_QUEUE_TAG_CAPACITY;++i) {
        if(tags->entries[i].key==key) { free=i;break; }
        if(!tags->entries[i].key && free==FM_QUEUE_TAG_CAPACITY) free=i;
    }
    if(free==FM_QUEUE_TAG_CAPACITY) { ++tags->full_refusals;release(tags);return 0; }
    tags->entries[free].tag=*tag;
    tags->entries[free].key=key;
    release(tags);
    return 1;
}
int FM_queue_tag_take(struct FM_queue_tags *tags, uintptr_t key, struct FM_queue_tag *tag)
{
    unsigned int i;
    if(!key || !tag || !acquire(tags)) return 0;
    for(i=0;i<FM_QUEUE_TAG_CAPACITY;++i) if(tags->entries[i].key==key) {
        *tag=tags->entries[i].tag;tags->entries[i].key=0;
        release(tags);return 1;
    }
    release(tags);return 0;
}
int FM_queue_tag_cancel(struct FM_queue_tags *tags, uintptr_t key, unsigned int sequence)
{
    unsigned int i;
    if(!key || !acquire(tags)) return 0;
    for(i=0;i<FM_QUEUE_TAG_CAPACITY;++i) if(tags->entries[i].key==key) {
        int match=tags->entries[i].tag.sequence==sequence;
        if(match) tags->entries[i].key=0;
        release(tags);return match;
    }
    release(tags);return 0;
}

int FM_queue_tags_clear(struct FM_queue_tags *tags)
{
    unsigned int i;
    if(!acquire(tags)) return 0;
    for(i=0;i<FM_QUEUE_TAG_CAPACITY;++i) tags->entries[i].key=0;
    release(tags);return 1;
}
