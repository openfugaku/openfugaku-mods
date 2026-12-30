#include "x70mod.h"
#include "api.h"
#include "../../include/x70_record_metadata.h"

X70_SHARED static struct x70_record_metadata_observer *first,*last;
int x70_record_metadata_observe(struct x70_record_metadata_observer *observer)
{
    struct x70_record_metadata_observer *entry;
    if(!observer || !observer->completed)return -22;
    for(entry=first;entry;entry=entry->next)if(entry==observer)return 0;
    observer->next=0;
    __sync_synchronize();
    if(last)last->next=observer;else first=observer;
    __sync_synchronize();
    last=observer;
    return 0;
}
void x70_record_metadata_build(struct stage_state *stage,struct capture_metadata *primary,
    int auxiliary,struct capture_common_metadata *common,struct capture_metadata *vendor,
    struct capture_tag_payload *tags,int option)
{
    struct x70_record_metadata_observer *entry;
    const struct x70_record_metadata event={stage,primary,auxiliary,common,vendor,tags,option};
    capture_build_metadata_blocks(stage,primary,auxiliary,common,vendor,tags,option);
    for(entry=first;entry;entry=entry->next)entry->completed(&event);
}
FM_HOOK_CALL(record_prepare_capture_output,capture_build_metadata_blocks,1,x70_record_metadata_build);
