/* Native queue buffers carry identity; all selection metadata remains owned.
 * Copy hooks run before enqueue and before the received buffer is freed. */
/* Soft-float profiles (X-Processor 4) already keep VFP out; GCC 7.3.1 lacks the pragma. */
#ifndef __SOFTFP__
#pragma GCC target ("general-regs-only")
#endif
#include "fm_hook.h"
#include "fm_xpp_context.h"
#include "FM_queue_tags.h"
#include "x70_metering.h"
#include "FM_metering_xpp.h"
#include "FM_metering_xpp_layout.h"
#include <limits.h>

extern const volatile unsigned char ui_mode[];
extern const volatile unsigned char metering_face_priority_state[];
extern const volatile unsigned int metering_live_queue;
extern char metering_record_queue[], metering_capture_command[], metering_process_command[];
extern char metering_live_capture_command[], metering_live_process_command[];
extern char metering_queue_send[], metering_queue_receive[], metering_queue_poll[];
extern unsigned int app_copy_bytes(void *, const void *, unsigned int);

int FM_metering_xpp_policy_available(void)
{
    return ui_mode[0]==3 && (metering_face_priority_state[0]!=1 || metering_over_faces());
}

struct descriptor {
    unsigned short command;
    unsigned char source, queue;
    unsigned int bytes;
    const void *payload;
};
_Static_assert(sizeof(struct descriptor)==12,"native send descriptor");
static struct {
    volatile unsigned int active;
    struct FM_xpp_context owner;
    struct FM_queue_tag tag;
    uintptr_t packet;
    const void *source;
    unsigned int bytes;
} sends[8];
static struct {
    volatile unsigned int active, generation;
    unsigned int published;
    struct FM_xpp_context owner;
    const void *payload;
    struct FM_queue_tag tag;
} receives[2];
static struct FM_queue_tags queue_tags;
static volatile unsigned int sequence, minimum_sequence;
void FM_metering_xpp_requests_epoch(void)
{
    minimum_sequence=__sync_add_and_fetch(&sequence,1);
    __sync_synchronize();
    FM_queue_tags_clear(&queue_tags);
}
int FM_metering_xpp_request_current(const struct FM_queue_tag *tag)
{
    return ui_mode[0]==3 && FM_metering_xpp_observing() && tag &&
           (int)(tag->sequence-minimum_sequence)>=0;
}
volatile unsigned int FM_metering_xpp_tags_sent, FM_metering_xpp_tags_received;
volatile unsigned int FM_metering_xpp_tag_losses;
/* Relevant sends seen per core (MPIDR Aff0; index 4 counts any higher core), and those whose
 * context was unknown. Diagnostics only. */
volatile unsigned int FM_metering_xpp_send_cores[5], FM_metering_xpp_send_unknown;

static int channel(unsigned int queue)
{
    if(queue==(unsigned int)metering_record_queue) return 1;
    if(queue==metering_live_queue) return 0;
    return -1;
}
static int relevant(unsigned int queue, unsigned int command)
{
    int c=channel(queue);
    return c==1 ? command==(unsigned int)metering_capture_command ||
                  command==(unsigned int)metering_process_command :
           c==0 && (command==(unsigned int)metering_live_capture_command ||
                    command==(unsigned int)metering_live_process_command);
}
static int normal(void) { return ui_mode[0]>=3 && ui_mode[0]<=6; }

void FM_metering_xpp_send_stock(void);
int FM_metering_xpp_send(unsigned int *args)
{
    const struct descriptor *message=(const void *)args[1];
    struct FM_xpp_context owner;
    unsigned int i, result;
    if(ui_mode[0]!=3 || !FM_metering_xpp_observing() || channel(args[0])<0) return 0;
    if(!relevant(args[0],message->command)) return 0;
    {
        unsigned int core;
        __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(core));
        core&=255;
        __sync_fetch_and_add(&FM_metering_xpp_send_cores[core<4 ? core:4],1);
    }
    if(!FM_xpp_context_current(&owner)) {
        __sync_fetch_and_add(&FM_metering_xpp_send_unknown,1);
        __sync_fetch_and_add(&FM_metering_xpp_tag_losses,1);return 0;
    }
    for(i=0;i<8;++i) if(__sync_bool_compare_and_swap(&sends[i].active,0,2)) break;
    if(i==8) { __sync_fetch_and_add(&FM_metering_xpp_tag_losses,1);return 0; }
    sends[i].owner=owner;sends[i].packet=0;
    sends[i].source=message->payload;sends[i].bytes=message->bytes;
    sends[i].tag.command=message->command;sends[i].tag.queue=args[0];
    sends[i].tag.flags=FM_metering_xpp_policy_available() ? metering_selection_flags():0;
    sends[i].tag.sequence=__sync_add_and_fetch(&sequence,1);
    __sync_synchronize();sends[i].active=1;
    result=FM_ENTRY_ARGS_STOCK(FM_metering_xpp_send,unsigned int (unsigned int,const void *))(args[0],message);
    if(normal()) {
        if((int)result!=0 && sends[i].packet)
            FM_queue_tag_cancel(&queue_tags,sends[i].packet,sends[i].tag.sequence);
        __sync_synchronize();sends[i].active=0;
    }
    args[0]=result;
    return 1;
}
/* Queue traffic also runs on startup/setup tasks. Keep the C wrapper and its
 * extra stack entirely out of those paths, using stock's prologue footprint.
 */
FM_HOOK_ENTRY_ARGS_WHEN_BYTE(metering_queue_send,FM_metering_xpp_send,ui_mode,3);

unsigned int FM_metering_xpp_send_copy(void *destination,const void *source,
                                      unsigned int bytes,unsigned int queue)
{
    unsigned int result=app_copy_bytes(destination,source,bytes), i;
    struct FM_xpp_context owner;
    if(ui_mode[0]!=3 || !FM_metering_xpp_observing() ||
       !FM_xpp_context_current(&owner)) return result;
    unsigned int selected=8;
    for(i=0;i<8;++i) if(sends[i].active==1) {
        __sync_synchronize();
        if(sends[i].tag.queue!=queue || sends[i].source!=source || sends[i].bytes!=bytes ||
           sends[i].tag.command!=*(const unsigned short *)((const char *)destination-8) ||
           !FM_xpp_context_equal(&sends[i].owner,&owner)) continue;
        if(selected==8 || (int)(sends[i].tag.sequence-sends[selected].tag.sequence)>0) selected=i;
    }
    if(selected<8) {
        sends[selected].packet=(uintptr_t)destination-8;
        if(FM_queue_tag_put(&queue_tags,sends[selected].packet,&sends[selected].tag)) ++FM_metering_xpp_tags_sent;
        else __sync_fetch_and_add(&FM_metering_xpp_tag_losses,1);
    }
    return result;
}
FM_ALIGNED_CALLBACK(FM_metering_xpp_send_copy_aligned, FM_metering_xpp_send_copy)

__attribute__((naked)) void FM_metering_xpp_send_copy_entry(void)
{
    /* Outside REC, tail-call the original copy with its native LR. Calling
     * it from a mod C frame would retain an active mod caller in those modes. */
    __asm__ volatile("movw ip,:lower16:ui_mode\n movt ip,:upper16:ui_mode\n"
                     "ldrb ip,[ip]\n cmp ip,#3\n bne app_copy_bytes\n"
                     "mov r3," XPP_METERING_SEND_QUEUE_REG "\n b FM_metering_xpp_send_copy_aligned");
}
FM_HOOK_BL((unsigned int)metering_queue_send+XPP_METERING_SEND_COPY_CALL,FM_metering_xpp_send_copy_entry);

void FM_metering_xpp_receive_header(const void *packet,const struct descriptor *message,
                                    unsigned int queue)
{
    unsigned int generation, known;
    struct FM_queue_tag tag;
    struct FM_xpp_context owner;
    int c;
    if(ui_mode[0]!=3 || !FM_metering_xpp_observing() || (c=channel(queue))<0) return;
    generation=__sync_add_and_fetch(&receives[c].generation,1);
    if(!__sync_bool_compare_and_swap(&receives[c].active,0,2) &&
       !__sync_bool_compare_and_swap(&receives[c].active,1,2)) {
        __sync_fetch_and_add(&FM_metering_xpp_tag_losses,1);return;
    }
    known=FM_xpp_context_current(&owner) && FM_queue_tag_take(&queue_tags,(uintptr_t)packet,&tag);
    if(known && (tag.queue!=queue || tag.command!=*(const unsigned short *)packet ||
                 (int)(tag.sequence-minimum_sequence)<0)) known=0;
    if(known) {
        receives[c].owner=owner;receives[c].payload=message->payload;
        receives[c].tag=tag;receives[c].published=generation;
        ++FM_metering_xpp_tags_received;
    } else if(relevant(queue,*(const unsigned short *)packet))
        __sync_fetch_and_add(&FM_metering_xpp_tag_losses,1);
    __sync_synchronize();receives[c].active=known;
}
/* Both native receive variants preserve the same register/layout contract. */
#define RECEIVE_HEADER_HOOK(target,name) \
    __attribute__((naked)) void name(void) { \
        __asm__ volatile("push {r0-r4,ip,lr}\n mov r0,r1\n mov r1," XPP_METERING_RECEIVE_DESCRIPTOR_REG "\n mov r2,r6\n" \
                         FM_ARM32_ALIGN_SP_ "bl FM_metering_xpp_receive_header\n" \
                         FM_ARM32_RESTORE_SP_ "pop {r0-r4,ip,lr}\n" \
                         "ldr r2,[r1,#4]\n b " #target "+" FM_HOOK_STRINGIFY(XPP_METERING_RECEIVE_HEADER + 4)); \
    } \
    FM_HOOK_INSN((unsigned int)target+XPP_METERING_RECEIVE_HEADER,name,0xe5912004)
RECEIVE_HEADER_HOOK(metering_queue_receive,FM_metering_xpp_receive_header_entry);
RECEIVE_HEADER_HOOK(metering_queue_poll,FM_metering_xpp_poll_header_entry);

int FM_metering_xpp_take_request(const void *payload,struct FM_queue_tag *tag)
{
    struct FM_xpp_context owner;
    unsigned int i;
    if(ui_mode[0]!=3 || !tag || !FM_xpp_context_current(&owner)) return 0;
    for(i=0;i<2;++i) if(__sync_bool_compare_and_swap(&receives[i].active,1,2)) {
        if(receives[i].published!=receives[i].generation ||
           (int)(receives[i].tag.sequence-minimum_sequence)<0) { receives[i].active=0;continue; }
        if(receives[i].payload!=payload || !FM_xpp_context_equal(&receives[i].owner,&owner)) {
            __sync_synchronize();receives[i].active=1;continue;
        }
        *tag=receives[i].tag;
        __sync_synchronize();receives[i].active=0;
        return 1;
    }
    return 0;
}

extern char metering_process_history[];
extern unsigned char *metering_dispatch_storage(void);
static struct {
    volatile unsigned int active;
    struct FM_xpp_context owner;
    unsigned int known;
    struct FM_queue_tag tag;
    int preview_brightness;
} processing;
volatile unsigned int FM_metering_xpp_process_started, FM_metering_xpp_process_completed;
volatile unsigned int FM_metering_xpp_process_tagged, FM_metering_xpp_process_flags;

void FM_metering_xpp_process_stock(void);
int FM_metering_xpp_process(unsigned int *args)
{
    struct FM_xpp_context owner;
    unsigned int result;
    if(ui_mode[0]!=3 || !FM_metering_xpp_observing() || !FM_xpp_context_current(&owner) ||
       !__sync_bool_compare_and_swap(&processing.active,0,2)) return 0;
    processing.owner=owner;
    processing.preview_brightness=INT_MIN;
    processing.known=FM_metering_xpp_take_request(XPP_METERING_QUEUED_PAYLOAD(metering_dispatch_storage()),&processing.tag);
    if(processing.known && processing.tag.command!=(unsigned int)metering_process_command &&
       processing.tag.command!=(unsigned int)metering_live_process_command) processing.known=0;
    ++FM_metering_xpp_process_started;
    if(processing.known) ++FM_metering_xpp_process_tagged;
    FM_metering_xpp_process_flags=processing.known ? processing.tag.flags:0;
    __sync_synchronize();processing.active=1;
    result=FM_ENTRY_ARGS_STOCK(FM_metering_xpp_process,unsigned int (void))();
    if(normal()) {
        ++FM_metering_xpp_process_completed;
        __sync_synchronize();processing.active=0;
    }
    args[0]=result;
    return 1;
}
FM_HOOK_ENTRY_ARGS(metering_process_history,FM_metering_xpp_process);

int FM_metering_xpp_processing_request(struct FM_queue_tag *tag)
{
    struct FM_xpp_context owner;
    if(ui_mode[0]!=3 || !tag || processing.active!=1) return 0;
    __sync_synchronize();
    if(!processing.known || !FM_metering_xpp_request_current(&processing.tag) ||
       !FM_xpp_context_current(&owner) ||
       !FM_xpp_context_equal(&processing.owner,&owner)) return 0;
    *tag=processing.tag;
    return 1;
}

void FM_metering_xpp_set_preview_brightness(int brightness)
{
    struct FM_queue_tag tag;
    if (FM_metering_xpp_processing_request(&tag))
        processing.preview_brightness = brightness;
}

int FM_metering_xpp_preview_brightness(int *brightness)
{
    struct FM_queue_tag tag;
    if (!FM_metering_xpp_processing_request(&tag) ||
        processing.preview_brightness == INT_MIN ||
        (tag.flags & METERING_JOB_FLAGS) != metering_selection_flags())
        return 0;
    *brightness = processing.preview_brightness;
    return 1;
}
