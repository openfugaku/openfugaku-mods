/* The recipes bundle's blocks of stock's heap (settings_bundle_heap.h). */
#ifdef XPP_SETTINGS_BUNDLE_HEAP
#include "../include/target/fm_settings_platform.h"
#include "../include/target/fm_settings_bundle_heap.h"
#include "x70mod.h"
#include "fm_cardio.h"
#include "fm_cardio_shot.h"

extern void *malloc(unsigned int bytes);    /* 0xdcf7cc: dlmalloc, task context */
extern void free(void *block);              /* 0xdcf7ec */
/* The recipes bundle's owner supplies the ui task's queue; until it has, a post is refused. */
int (*FM_settingsBundlePost)(void (*callback)(void));
struct bundle_slot bundle_text_slot,bundle_output_slot;
static void *volatile retired[BUNDLE_RETIRED];
volatile unsigned int bundle_heap_posted;
int bundle_heap_backoff,bundle_heap_wait,bundle_heap_post_age;
/* Debug/tests: [0] blocks held now (taken, not given back), [1] heap refusals, [2] retirements that found
 * no free slot (the block is kept: never happens while the ui task runs), [3] blocks taken in all. */
X70_SHARED volatile int x70_settings_heap[4];
char *bundle_heap_aligned(void *block){return (char *)(((unsigned int)block+BUNDLE_LINE-1u)&~(BUNDLE_LINE-1u));}
/* The ui task (task context): give back the retired blocks, then take the asked ones. */
static void bundle_heap_ui(void)
{
    struct bundle_slot *slots[2]={&bundle_text_slot,&bundle_output_slot};int i;
    bundle_heap_posted=0;__sync_synchronize();
    if(FM_Cardio_shotWindow())return;    /* never during a shot: the timer asks again afterwards */
    for(i=0;i<BUNDLE_RETIRED;i++){void *b=retired[i];if(b){retired[i]=0;free(b);__sync_fetch_and_sub(&x70_settings_heap[0],1);}}
    for(i=0;i<2;i++){
        unsigned int want=slots[i]->want;void *b;
        if(!want||slots[i]->fresh)continue;
        b=malloc(want+BUNDLE_LINE-1u);
        if(!b){slots[i]->refused=1;continue;}
        __sync_fetch_and_add(&x70_settings_heap[0],1);x70_settings_heap[3]++;
        slots[i]->fresh_size=want;__sync_synchronize();slots[i]->fresh=b;
    }
}
void bundle_heap_post(void){if(__sync_bool_compare_and_swap(&bundle_heap_posted,0,1)){bundle_heap_post_age=0;if(!FM_settingsBundlePost||FM_settingsBundlePost(bundle_heap_ui))bundle_heap_posted=0;}}
void bundle_heap_retire(void *block)
{
    int i;
    if(!block)return;
    for(i=0;i<BUNDLE_RETIRED;i++)if(!retired[i]){retired[i]=block;bundle_heap_post();return;}
    x70_settings_heap[2]++;                 /* kept: a few KB on the heap rather than a fault */
}
/* A block of at least `bytes` for slot s (its old block retired), else 0 and asked for. */
char *bundle_heap_take(struct bundle_slot *s,unsigned int bytes)
{
    void *b=s->fresh;
    if(b&&s->fresh_size>=bytes){
        s->want=0;__sync_synchronize();s->fresh=0;
        bundle_heap_retire(s->block);s->block=b;s->capacity=(int)bytes;bundle_heap_wait=0;return bundle_heap_aligned(b);
    }
    if(b){s->fresh=0;bundle_heap_retire(b);}
    bundle_heap_wait=1;
    if(s->refused){s->refused=0;s->want=0;bundle_heap_backoff=BUNDLE_HEAP_BACKOFF;x70_settings_heap[1]++;return 0;}
    if(bundle_heap_backoff)return 0;
    s->want=bytes;bundle_heap_post();return 0;
}
void bundle_heap_drop(struct bundle_slot *s)
{
    void *b=s->fresh;
    s->want=0;__sync_synchronize();
    if(b){s->fresh=0;bundle_heap_retire(b);}
    bundle_heap_retire(s->block);s->block=0;s->capacity=0;
}
#endif
