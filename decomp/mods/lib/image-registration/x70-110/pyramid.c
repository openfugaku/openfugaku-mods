#include "x70mod.h"
#include "x70_image_registration.h"
#include "owner.h"

X70_SHARED static struct {
    volatile unsigned int active;
    unsigned int task,core,generation,level,levels;
    struct x70_registration_reduction_request steps[6];
    struct x70_registration_image_description views[7];
    int status;
} pyramid;

static int owner(unsigned int generation)
{
    if(!pyramid.active || generation!=pyramid.generation)return X70_REGISTRATION_INVALID;
    if(!x70_registration_task_context() || pyramid.task!=dispatch_current_task() ||
        pyramid.core!=x70_registration_core())return X70_REGISTRATION_OWNER;
    return X70_REGISTRATION_OK;
}
static int start_step(void)
{
    pyramid.status=x70_registration_start_reduction(&pyramid.steps[pyramid.level-1]);
    /* IO is returned only after this operation acquires the stock driver.
     * Busy/invalid/owner refusals never adopt a competing reduction. */
    if(pyramid.status && pyramid.status!=X70_REGISTRATION_IO)pyramid.active=0;
    return pyramid.status;
}
int x70_registration_start_pyramid(const struct x70_registration_pyramid_generation *r)
{
    struct x70_registration_pyramid_layout layout;
    struct x70_registration_reduction_request steps[6]={0};
    struct x70_registration_reduction_packet packet;
    struct x70_registration_image_description *views;
    unsigned int i;int status;
    if(!r || !r->generation || r->bank>1 ||
        r->images.reference.flags!=X70_REGISTRATION_PACKED_YYCBCR ||
        r->images.reduced_flags!=X70_REGISTRATION_REDUCED_LUMA)return X70_REGISTRATION_INVALID;
    status=x70_registration_prepare_pyramid_layout(&r->images,&layout);
    if(status)return status;
    views=r->bank?layout.frame:layout.reference;
    for(i=1;i<layout.levels;i++) {
        struct x70_registration_reduction_request *step=&steps[i-1];
        step->generation=r->generation;step->source=views[i-1];step->output=views[i];
        step->source_allocation=i>1?r->images.reduced:
            (r->bank?r->images.frame.storage:r->images.reference.storage);
        step->output_allocation=r->images.reduced;
        step->output.row_bytes=step->source.row_bytes/(i==1?4:2);
        step->output.rows=step->source.rows/2;
        step->options=i==1?r->first:r->later;
        if(step->output.row_bytes>views[i].row_bytes || step->output.rows>views[i].rows ||
            (views[i].rows-step->output.rows)>1)return X70_REGISTRATION_INVALID;
        status=x70_registration_prepare_reduction(step,&packet);
        if(status)return status;
    }
    if(!x70_registration_task_context())return X70_REGISTRATION_OWNER;
    /* Do not adopt an unrelated direct-reduction operation, including one
     * using the same generation. It must finish before a pyramid starts. */
    {
        struct x70_registration_report report;
        x70_registration_report_reduction(&report);
        if(report.active)return X70_REGISTRATION_BUSY;
    }
    if(!__sync_bool_compare_and_swap(&pyramid.active,0,1))return X70_REGISTRATION_BUSY;
    pyramid.generation=r->generation;pyramid.task=dispatch_current_task();
    pyramid.core=x70_registration_core();pyramid.level=1;pyramid.levels=layout.levels;
    for(i=0;i<6;i++)pyramid.steps[i]=steps[i];
    for(i=0;i<layout.levels;i++)pyramid.views[i]=views[i];
    return start_step();
}
static void extend_output(void)
{
    const struct x70_registration_image_description *view=&pyramid.views[pyramid.level];
    const struct x70_registration_image_description *written=&pyramid.steps[pyramid.level-1].output;
    unsigned int row,column;
    unsigned char *base=(unsigned char *)(view->address|0x40000000u);
    for(row=0;row<written->rows;row++) {
        unsigned char *p=base+row*view->pitch;
        for(column=written->row_bytes;column<view->row_bytes;column++)p[column]=p[written->row_bytes-1];
    }
    for(row=written->rows;row<view->rows;row++) {
        unsigned char *p=base+row*view->pitch;
        const unsigned char *last=base+(written->rows-1)*view->pitch;
        for(column=0;column<view->row_bytes;column++)p[column]=last[column];
    }
    __asm__ volatile("dsb sy":::"memory");
}
int x70_registration_poll_pyramid(unsigned int generation)
{
    int status=owner(generation);
    if(status)return status;
    status=x70_registration_poll_reduction(generation);
    if(status)return status;
    extend_output();
    if(++pyramid.level==pyramid.levels){pyramid.active=0;return X70_REGISTRATION_OK;}
    status=start_step();return status?status:X70_REGISTRATION_PENDING;
}
int x70_registration_cancel_pyramid(unsigned int generation)
{
    int status=owner(generation);
    if(status)return status;
    status=x70_registration_cancel_reduction(generation);
    if(!status)pyramid.active=0;
    return status;
}
void x70_registration_report_pyramid(struct x70_registration_report *r)
{
    if(!r)return;
    x70_registration_report_reduction(r);
    r->generation=pyramid.generation;r->operation=4;r->count=pyramid.levels;
    r->active=pyramid.active;r->completed=pyramid.levels && pyramid.level==pyramid.levels;
    r->owner_core=pyramid.core;r->prepare_status=pyramid.status;
}
