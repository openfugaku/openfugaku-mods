#include "x70_image_registration.h"

extern void record_background_build_planes32(void *,struct x70_registration_image_description *,
    const struct x70_registration_image_description *,const struct x70_registration_image_description *,unsigned char,int);
_Static_assert(sizeof(struct x70_registration_image_description)==28,"stock image descriptor");

static int allocation(const struct x70_registration_buffer *b)
{
    return b->address>=0x00100000u && b->address<0x20000000u && !(b->address&31) &&
        b->bytes && b->bytes<=0x20000000u-b->address;
}
static int overlap(const struct x70_registration_buffer *a,const struct x70_registration_buffer *b)
{ return a->address<b->address+b->bytes && b->address<a->address+a->bytes; }
static int raster(const struct x70_registration_raster *r)
{
    return allocation(&r->storage) && r->row_bytes>=4 && r->row_bytes<=0xffc0 && !(r->row_bytes&3) &&
        r->pitch>=r->row_bytes && r->pitch<=0xffe0 && !(r->pitch&31) &&
        r->rows>=4 && r->rows<=8192 &&
        r->storage.bytes>=(r->rows-1)*r->pitch+r->row_bytes;
}
static struct x70_registration_image_description description(const struct x70_registration_raster *r)
{
    struct x70_registration_image_description d={r->mode,r->storage.address,r->storage.bytes,
        r->pitch,r->row_bytes,r->rows,r->flags};
    return d;
}
static int owned(const struct x70_registration_image_description *d,const struct x70_registration_buffer *b)
{
    unsigned int offset;
    if(d->address<b->address || !d->row_bytes || d->row_bytes>d->pitch || !d->rows)return 0;
    offset=d->address-b->address;
    return offset<b->bytes && (d->rows-1)*d->pitch+d->row_bytes<=b->bytes-offset &&
        offset%d->pitch+d->row_bytes<=d->pitch;
}
/* Bounding intervals overlap for side-by-side views. Compare their actual
 * row intervals instead; this also catches a view crossing into the next row. */
static int rows_overlap(const struct x70_registration_image_description *a,
    const struct x70_registration_image_description *b)
{
    unsigned int ar=0,br=0;
    while(ar<a->rows && br<b->rows) {
        unsigned int x=a->address+ar*a->pitch,y=b->address+br*b->pitch;
        if(x<y+b->row_bytes && y<x+a->row_bytes)return 1;
        if(x+a->row_bytes<=y)++ar;else ++br;
    }
    return 0;
}
int x70_registration_prepare_pyramid_layout(const struct x70_registration_pyramid_request *r,
    struct x70_registration_pyramid_layout *out)
{
    struct x70_registration_pyramid_layout result={0};
    struct x70_registration_image_description first,second,seed;
    struct x70_registration_buffer request,output;
    unsigned int i,j;
    if(!r || !out)return X70_REGISTRATION_INVALID;
    request=(struct x70_registration_buffer){(unsigned int)r&0x3fffffffu,sizeof(*r)};
    output=(struct x70_registration_buffer){(unsigned int)out&0x3fffffffu,sizeof(*out)};
    if(overlap(&request,&output) || !raster(&r->reference) || !raster(&r->frame) ||
        !allocation(&r->reduced) || r->levels<2 || r->levels>7 ||
        r->reference.row_bytes!=r->frame.row_bytes || r->reference.rows!=r->frame.rows ||
        r->reference.pitch!=r->frame.pitch || r->reference.mode!=r->frame.mode ||
        r->reference.flags!=r->frame.flags ||
        overlap(&r->reference.storage,&r->reduced) || overlap(&r->frame.storage,&r->reduced) ||
        overlap(&output,&r->reference.storage) || overlap(&output,&r->frame.storage) ||
        overlap(&output,&r->reduced))return X70_REGISTRATION_INVALID;
    first=description(&r->reference);second=description(&r->frame);
    seed=(struct x70_registration_image_description){r->reduced_mode,r->reduced.address,
        r->reduced.bytes,r->reference.pitch,0,0,r->reduced_flags};
    /* This routine only copies/arithmetic-transforms descriptors; context is
     * unused. Both banks share one seed and pitch, as in stock stage 0x45. */
    record_background_build_planes32(0,result.reference,&first,&seed,r->levels,0);
    record_background_build_planes32(0,result.frame,&second,&seed,r->levels,1);
    for(i=1;i<r->levels;i++) {
        if(!owned(&result.reference[i],&r->reduced) || !owned(&result.frame[i],&r->reduced))
            return X70_REGISTRATION_INVALID;
        for(j=1;j<r->levels;j++) {
            if(rows_overlap(&result.reference[i],&result.frame[j]))return X70_REGISTRATION_INVALID;
            if(j<i && (rows_overlap(&result.reference[i],&result.reference[j]) ||
                rows_overlap(&result.frame[i],&result.frame[j])))return X70_REGISTRATION_INVALID;
        }
    }
    result.levels=r->levels;*out=result;
    return X70_REGISTRATION_OK;
}
