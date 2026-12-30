#include "x70mod.h"
#include "x70_image_registration.h"
#include "owner.h"

extern int image_crop_initialize(void),image_crop_wait(void),image_crop_release(void);
extern void image_crop_submit(const struct x70_registration_reduction_packet *),image_crop_begin(void);
extern volatile unsigned int registration_crop_state[];
extern int dispatch_enter_nested_critical(void);
extern void dispatch_leave_nested_critical(int);
_Static_assert(sizeof(struct x70_registration_reduction_packet)==92,"stock crop packet");
X70_SHARED static struct {
    volatile unsigned int active,completed;
    unsigned int task,core,callback_core,generation;
    int prepare_status,release_status;
} reduction;

static int overlap(const struct x70_registration_buffer *a,const struct x70_registration_buffer *b)
{ return a->address<b->address+b->bytes && b->address<a->address+a->bytes; }
static struct x70_registration_buffer record(const void *p,unsigned int bytes)
{ struct x70_registration_buffer b={(unsigned int)p&0x3fffffffu,bytes};return b; }
static int allocation(const struct x70_registration_buffer *b)
{
    return b->address>=0x00100000u && b->address<0x20000000u && !(b->address&15) &&
        b->bytes && b->bytes<=0x20000000u-b->address;
}
static int view(const struct x70_registration_image_description *v,
    const struct x70_registration_buffer *b,unsigned int width)
{
    unsigned int offset;
    if(!allocation(b) || v->address<b->address || (v->address&15) ||
        !width || width>v->pitch || (v->pitch&31) || v->pitch>32752 ||
        !v->rows || v->rows>8190)return 0;
    offset=v->address-b->address;
    return offset<b->bytes &&
        (v->rows-1)*v->pitch+width<=b->bytes-offset;
}
static int row_overlap(const struct x70_registration_image_description *a,
    const struct x70_registration_image_description *b,unsigned int output_width)
{
    unsigned int i=0,j=0;
    while(i<a->rows && j<b->rows) {
        unsigned int x=a->address+i*a->pitch,y=b->address+j*b->pitch;
        if(x<y+output_width && y<x+a->row_bytes)return 1;
        if(x+a->row_bytes<=y)++i;else ++j;
    }
    return 0;
}
int x70_registration_prepare_reduction(const struct x70_registration_reduction_request *r,
    struct x70_registration_reduction_packet *out)
{
    struct x70_registration_reduction_packet packet={{0}};
    struct x70_registration_buffer destination,request;
    unsigned int source_mode,width,padded,i,*p=packet.words;
    const struct x70_registration_reduction_options *o;
    if(!r || !out || !r->generation)return X70_REGISTRATION_INVALID;
    source_mode=r->source.flags==X70_REGISTRATION_PACKED_YYCBCR?0:1;
    if((r->source.flags!=X70_REGISTRATION_PACKED_YYCBCR && r->source.flags!=X70_REGISTRATION_REDUCED_LUMA) ||
        r->output.flags!=X70_REGISTRATION_REDUCED_LUMA || !r->output.row_bytes ||
        r->output.row_bytes>4095 || (r->output.row_bytes&15) || (r->source.rows&1) ||
        r->source.rows!=2*r->output.rows)return X70_REGISTRATION_INVALID;
    width=r->output.row_bytes;padded=(width+31)&~31u;
    if(r->source.row_bytes!=width*(source_mode?2:4) ||
        !view(&r->source,&r->source_allocation,r->source.row_bytes) ||
        !view(&r->output,&r->output_allocation,padded) || row_overlap(&r->source,&r->output,padded))
        return X70_REGISTRATION_INVALID;
    destination=record(out,sizeof(*out));request=record(r,sizeof(*r));
    if(overlap(&destination,&request) || overlap(&destination,&r->source_allocation) ||
        overlap(&destination,&r->output_allocation) || overlap(&request,&r->output_allocation))
        return X70_REGISTRATION_INVALID;
    o=&r->options;
    if(o->option>1 || o->limit>1023 || o->flags>1)return X70_REGISTRATION_INVALID;
    for(i=0;i<3;i++)if(o->weights[i]>127)return X70_REGISTRATION_INVALID;
    for(i=0;i<4;i++)if(o->coefficients[i]>255)return X70_REGISTRATION_INVALID;
    if((o->flags && o->weights[0]+2*(o->weights[1]+o->weights[2])!=128) ||
        o->coefficients[0]+2*(o->coefficients[1]+o->coefficients[2]+o->coefficients[3])!=256)
        return X70_REGISTRATION_INVALID;
    p[0]=source_mode;p[1]=1;p[3]=r->source.address;p[4]=r->source.pitch;
    p[5]=r->source.row_bytes;p[6]=r->source.rows;
    p[7]=r->output.address;p[8]=r->output.pitch;p[9]=padded;
    p[10]=width;p[11]=r->output.rows;
    p[12]=o->option;p[13]=o->limit;p[14]=o->flags;
    for(i=0;i<3;i++)p[15+i]=o->weights[i];
    for(i=0;i<4;i++)p[18+i]=o->coefficients[i];
    *out=packet;return X70_REGISTRATION_OK;
}
static void completed(void)
{
    reduction.callback_core=x70_registration_core();
    __asm__ volatile("dsb sy":::"memory");reduction.completed=1;
}
int x70_registration_start_reduction(const struct x70_registration_reduction_request *r)
{
    struct x70_registration_reduction_packet packet;
    int result=x70_registration_prepare_reduction(r,&packet);
    if(result)return result;
    if(!x70_registration_task_context())return X70_REGISTRATION_OWNER;
    if(!__sync_bool_compare_and_swap(&reduction.active,0,1))return X70_REGISTRATION_BUSY;
    reduction.completed=reduction.callback_core=0;
    reduction.generation=r->generation;reduction.task=dispatch_current_task();
    reduction.core=x70_registration_core();reduction.prepare_status=reduction.release_status=0;
    image_crop_initialize();packet.words[22]=(unsigned int)completed;
    image_crop_submit(&packet);
    /* The original submit returns void on subscription failure. Initialization
     * cleared this stock active word; inspect it while we own the engine. */
    if(!registration_crop_state[1]) {
        reduction.prepare_status=X70_REGISTRATION_IO;return X70_REGISTRATION_IO;
    }
    __asm__ volatile("dsb sy":::"memory");image_crop_begin();return X70_REGISTRATION_OK;
}
static int release(unsigned int generation,int cancel)
{
    int saved;
    if(!x70_registration_task_context() || reduction.core!=x70_registration_core() ||
        reduction.task!=dispatch_current_task())return X70_REGISTRATION_OWNER;
    if(!reduction.active || generation!=reduction.generation)return X70_REGISTRATION_INVALID;
    if(!cancel && !reduction.completed)return X70_REGISTRATION_PENDING;
    if(!cancel && reduction.callback_core!=reduction.core)return X70_REGISTRATION_IO;
    saved=dispatch_enter_nested_critical();
    registration_crop_state[24]=0; /* state +8, configuration callback +88 */
    dispatch_leave_nested_critical(saved);
    reduction.release_status=image_crop_wait();
    if(reduction.release_status)return X70_REGISTRATION_IO;
    reduction.release_status=image_crop_release();
    if(reduction.release_status)return X70_REGISTRATION_IO;
    __asm__ volatile("dsb sy":::"memory");reduction.active=0;return X70_REGISTRATION_OK;
}
int x70_registration_poll_reduction(unsigned int generation){return release(generation,0);}
int x70_registration_cancel_reduction(unsigned int generation){return release(generation,1);}
void x70_registration_report_reduction(struct x70_registration_report *r)
{
    if(!r)return;
    r->generation=reduction.generation;r->operation=3;r->count=1;
    r->completed=reduction.completed;r->active=reduction.active;
    r->owner_core=reduction.core;r->callback_core=reduction.callback_core;
    r->prepare_status=reduction.prepare_status;r->release_status=reduction.release_status;
}
