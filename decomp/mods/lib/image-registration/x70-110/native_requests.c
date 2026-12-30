#include "x70_image_registration.h"

int x70_registration_matching_area_valid(const struct x70_registration_matching_options *,unsigned int,unsigned int);
static int overlap(const struct x70_registration_buffer *a,const struct x70_registration_buffer *b)
{ return a->address<b->address+b->bytes && b->address<a->address+a->bytes; }
static struct x70_registration_buffer record(const void *address,unsigned int bytes)
{ struct x70_registration_buffer b={(unsigned int)address&0x3fffffffu,bytes};return b; }
static int buffer(const struct x70_registration_buffer *b,unsigned int bytes)
{
    return b->address>=0x00100000u && b->address<0x20000000u && !(b->address&7) &&
        b->bytes>=bytes && b->bytes<=0x20000000u-b->address;
}
static int native_raster(const struct x70_registration_raster *r)
{
    return r->flags==X70_REGISTRATION_PACKED_YYCBCR && r->pitch>=r->row_bytes && !(r->pitch&31) &&
        r->pitch<=16384 && r->row_bytes>=8 && !(r->row_bytes&7) &&
        r->rows>=4 && r->rows<=8192 && buffer(&r->storage,r->pitch*r->rows);
}
int x70_registration_prepare_native_detection(const struct x70_registration_native_detect_request *r,
    struct x70_registration_detect_packet *out)
{
    struct x70_registration_detect_request tight;
    struct x70_registration_buffer packet,request;
    if(!r || !out || !native_raster(&r->source))return X70_REGISTRATION_INVALID;
    packet=record(out,sizeof(*out));request=record(r,sizeof(*r));
    if(overlap(&packet,&request) || overlap(&packet,&r->source.storage) ||
        overlap(&packet,&r->output))return X70_REGISTRATION_INVALID;
    /* Packet width is pitch/2; the stock DMA command separately retains the
     * active pixel width. Never let detector windows extend into row padding. */
    if(r->options.origin_x+r->options.window_width>r->source.row_bytes/2 ||
        r->options.columns>64 || r->options.step_x>4096 ||
        r->options.origin_x+(r->options.columns?r->options.columns-1:0)*r->options.step_x+
            r->options.window_width>r->source.row_bytes/2)return X70_REGISTRATION_INVALID;
    tight.generation=r->generation;
    tight.source.storage=r->source.storage;tight.source.width=r->source.pitch/2;
    tight.source.height=r->source.rows;tight.output=r->output;tight.options=r->options;
    return x70_registration_prepare_detection(&tight,out);
}
int x70_registration_prepare_native_matching(const struct x70_registration_native_match_request *r,
    struct x70_registration_match_packet *out)
{
    struct x70_registration_pyramid_layout layout;
    struct x70_registration_match_packet result={{0}};
    const struct x70_registration_matching_options *o;
    const struct x70_registration_buffer *allocations[3];
    struct x70_registration_buffer packet,request;
    unsigned int i,levels,*w=result.words;
    if(!r || !out || !r->generation || !r->count || r->count>512 ||
        !native_raster(&r->images.reference) || !native_raster(&r->images.frame) ||
        r->images.reduced_flags!=X70_REGISTRATION_REDUCED_LUMA || !buffer(&r->points,r->count*8) ||
        !buffer(&r->output,r->count*8) || overlap(&r->points,&r->output) ||
        !x70_registration_matching_area_valid(&r->options,r->images.reference.row_bytes/2,
            r->images.reference.rows))return X70_REGISTRATION_INVALID;
    o=&r->options;levels=o->controls[0]+1;
    packet=record(out,sizeof(*out));request=record(r,sizeof(*r));
    if(overlap(&packet,&request) || overlap(&packet,&r->points) || overlap(&packet,&r->output))
        return X70_REGISTRATION_INVALID;
    if(r->images.levels!=(levels<2?2:levels) ||
        x70_registration_prepare_pyramid_layout(&r->images,&layout))return X70_REGISTRATION_INVALID;
    allocations[0]=&r->images.reference.storage;allocations[1]=&r->images.frame.storage;allocations[2]=&r->images.reduced;
    for(i=0;i<3;i++)if(overlap(allocations[i],&r->points) || overlap(allocations[i],&r->output) ||
        overlap(allocations[i],&packet))
        return X70_REGISTRATION_INVALID;
    for(i=0;i<levels;i++) {
        w[2+i]=layout.reference[i].address;
        /* Identity may share every immutable image view, including reduced
         * levels. Output and point banks remain separately owned. */
        w[9+i]=r->images.reference.storage.address==r->images.frame.storage.address?
            layout.reference[i].address:layout.frame[i].address;
    }
    w[0]=r->images.reference.pitch/2;w[1]=r->images.reference.rows;
    w[16]=r->points.address;w[17]=r->output.address;w[18]=o->selection;
    w[19]=(o->flags&1)|((o->flags&2)<<7)|((o->flags&4)<<14)|((o->flags&8)<<21);
    w[20]=o->gain_x;w[21]=o->gain_y;
    for(i=0;i<3;i++)w[23+i]=o->thresholds[i];
    for(i=0;i<16;i++)w[26+i]=o->controls[i];
    w[42]=r->count;*out=result;return X70_REGISTRATION_OK;
}
