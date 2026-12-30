#include "x70mod.h"
#include "x70_image_registration.h"
#include "owner.h"
extern int image_scale_initialize(void),image_scale_configure(const void *);
extern void image_scale_start(void);
extern int image_scale_cancel(void),image_scale_release(void);
X70_SHARED static struct {
    volatile unsigned int active,completed;
    unsigned int task,core,callback_core,generation;
    int prepare_status,release_status;
    struct x70_registration_warp_packet packet;
} warp;
static int overlap(const struct x70_registration_buffer *a,const struct x70_registration_buffer *b)
{return a->address<b->address+b->bytes && b->address<a->address+a->bytes;}
static int raster(const struct x70_registration_raster *r)
{
    const struct x70_registration_buffer *b=&r->storage;
    return r->flags==X70_REGISTRATION_PACKED_YYCBCR && b->address>=0x00100000u &&
        b->address<0x20000000u && !(b->address&15) && b->bytes && b->bytes<=0x20000000u-b->address &&
        r->row_bytes>=16 && r->row_bytes<=16368 && !(r->row_bytes&15) &&
        r->pitch>=r->row_bytes && r->pitch<=65520 && !(r->pitch&15) &&
        r->rows && r->rows<=8191 && (r->rows-1)*r->pitch+r->row_bytes<=b->bytes;
}
static int signed_range(int value,int bits)
{return value>=-(1<<(bits-1)) && value<(1<<(bits-1));}
int x70_registration_prepare_warp(const struct x70_registration_warp_request *r,
    struct x70_registration_warp_packet *out)
{
    struct x70_registration_warp_packet p={{0},{0}};
    struct x70_registration_buffer request,output;
    unsigned int *w=p.words,i;int status;
    if(!r || !out || !r->generation || (r->burst!=16 && r->burst!=32 && r->burst!=64) ||
        !raster(&r->source) || !raster(&r->output) || overlap(&r->source.storage,&r->output.storage))
        return X70_REGISTRATION_INVALID;
    request=(struct x70_registration_buffer){(unsigned int)r&0x3fffffffu,sizeof(*r)};
    output=(struct x70_registration_buffer){(unsigned int)out&0x3fffffffu,sizeof(*out)};
    if(overlap(&request,&output) || overlap(&output,&r->source.storage) ||
        overlap(&output,&r->output.storage))return X70_REGISTRATION_INVALID;
    status=x70_registration_affine_to_retouch(&r->fit,p.transform);
    if(status)return status;
    /* Refuse before original packers can enter their out-of-range spins. */
    for(i=0;i<2;i++) {
        int *t=p.transform+i*5;
        if(!signed_range(t[0],18) || !signed_range(t[1],18) || !signed_range(t[2],10) ||
            t[3]<0 || t[3]>15 || !signed_range(t[4],30))return X70_REGISTRATION_INVALID;
    }
    for(i=10;i<14;i++)if(p.transform[i]<0 || p.transform[i]>8191)return X70_REGISTRATION_INVALID;
    w[0]=1;w[1]=r->source.storage.address;w[2]=r->source.pitch/2;
    w[3]=r->source.row_bytes/2;w[4]=r->source.rows;
    w[5]=r->output.storage.address;w[6]=r->output.pitch/2;
    w[7]=r->output.row_bytes/2;w[8]=r->output.rows;w[11]=r->burst;
    *out=p;return X70_REGISTRATION_OK;
}
static void completed(void)
{
    warp.callback_core=x70_registration_core();
    __asm__ volatile("dsb sy":::"memory");warp.completed=1;
}
int x70_registration_start_warp(const struct x70_registration_warp_request *r)
{
    struct x70_registration_warp_packet packet;
    int status=x70_registration_prepare_warp(r,&packet);
    if(status)return status;
    if(!x70_registration_task_context())return X70_REGISTRATION_OWNER;
    if(!__sync_bool_compare_and_swap(&warp.active,0,1))return X70_REGISTRATION_BUSY;
    warp.completed=warp.callback_core=0;warp.generation=r->generation;
    warp.task=dispatch_current_task();warp.core=x70_registration_core();
    warp.prepare_status=warp.release_status=0;warp.packet=packet;
    warp.packet.words[12]=(unsigned int)warp.packet.transform;
    warp.packet.words[14]=(unsigned int)completed;
    image_scale_initialize();warp.prepare_status=image_scale_configure(warp.packet.words);
    if(warp.prepare_status)return X70_REGISTRATION_IO;
    __asm__ volatile("dsb sy":::"memory");image_scale_start();return X70_REGISTRATION_OK;
}
static int release(unsigned int generation,int cancel)
{
    if(!x70_registration_task_context() || warp.core!=x70_registration_core() ||
        warp.task!=dispatch_current_task())return X70_REGISTRATION_OWNER;
    if(!warp.active || generation!=warp.generation)return X70_REGISTRATION_INVALID;
    if(!cancel && !warp.completed)return X70_REGISTRATION_PENDING;
    if(!cancel && warp.callback_core!=warp.core)return X70_REGISTRATION_IO;
    warp.release_status=image_scale_cancel();
    if(warp.release_status)return X70_REGISTRATION_IO;
    warp.release_status=image_scale_release();
    if(warp.release_status)return X70_REGISTRATION_IO;
    __asm__ volatile("dsb sy":::"memory");warp.active=0;return X70_REGISTRATION_OK;
}
int x70_registration_poll_warp(unsigned int generation){return release(generation,0);}
int x70_registration_cancel_warp(unsigned int generation){return release(generation,1);}
void x70_registration_report_warp(struct x70_registration_report *r)
{
    if(!r)return;
    r->generation=warp.generation;r->operation=5;r->count=1;r->active=warp.active;
    r->completed=warp.completed;r->owner_core=warp.core;r->callback_core=warp.callback_core;
    r->prepare_status=warp.prepare_status;r->release_status=warp.release_status;
}
