#include "x70_image_registration.h"

extern int image_estimate_affine_transform(unsigned int, const void *, int, int,
    int *, void *, const struct x70_registration_affine_options *);
extern void record_copy_shifted_word_pairs(const unsigned int (*)[2],unsigned int *,unsigned int,unsigned int,int);
extern int record_geometry_inverse(const void *,const int *,int *);
typedef char affine_options_size[sizeof(struct x70_registration_affine_options)==48?1:-1];

static int buffer(const struct x70_registration_buffer *b, unsigned int bytes)
{
    return b->address>=0x00100000u && b->address<0x20000000u && !(b->address&3) &&
        b->bytes>=bytes && b->bytes<=0x20000000u-b->address;
}
static int overlap(const struct x70_registration_buffer *a,const struct x70_registration_buffer *b)
{ return a->address<b->address+b->bytes && b->address<a->address+a->bytes; }
int x70_registration_compact_points(const struct x70_registration_buffer *raw,
    const struct x70_registration_buffer *compact,unsigned int count,unsigned int shift)
{
    const unsigned int (*source)[2];unsigned int *target,i;
    if(!raw || !compact || !count || count>512 || shift>6 ||
        !buffer(raw,count*8) || !buffer(compact,count*4) || overlap(raw,compact))return X70_REGISTRATION_INVALID;
    source=(const unsigned int (*)[2])(raw->address|0x40000000u);
    target=(unsigned int *)(compact->address|0x40000000u);
    for(i=0;i<count;i++)if(source[i][0]!=0xffffffffu &&
        ((source[i][0]>>16)>(0xfffeu>>shift) || (source[i][0]&0xffff)>(0xfffeu>>shift)))
        return X70_REGISTRATION_INVALID;
    record_copy_shifted_word_pairs(source,target,count,shift,shift==0);
    return X70_REGISTRATION_OK;
}
static int options_valid(const struct x70_registration_affine_options *o)
{
    unsigned int count=(unsigned int)o->rows*o->columns;
    if (!count || count>512 || o->minimum_pairs<3 || o->minimum_pairs>count ||
        !o->selected_rows || !o->selected_columns || o->selected_rows>o->rows ||
        o->selected_columns>o->columns || o->rows%o->selected_rows || o->columns%o->selected_columns ||
        o->neighborhood_enabled>1 || o->consensus_enabled>1 || o->validation_enabled>1 ||
        o->neighborhood_radius>=o->rows || o->neighborhood_radius>=o->columns ||
        !o->refinements || o->refinements>8 || !o->determinant_floor ||
        o->validation_flag_bit>2 || o->stationary_percent>100 ||
        o->neighborhood_percent>100 || o->neighborhood_retained_percent>100 ||
        o->consensus_retained_percent>100 || o->refinement_retained_percent>100 ||
        o->validation_close_percent>100 || o->validation_broad_percent>100) return 0;
    if (o->neighborhood_minimum>count || o->consensus_minimum>=count || o->refinement_minimum>=count)
        return 0;
    return 1;
}
void x70_registration_affine_stock_options(struct x70_registration_affine_options *out)
{
    static const struct x70_registration_affine_options stock={
        .rows=16,.columns=16,.minimum_pairs=32,.selected_rows=4,.selected_columns=4,
        .stationary_distance_q3=0,.stationary_percent=100,
        .neighborhood_enabled=1,.neighborhood_radius=2,.neighborhood_distance_q3=40,
        .neighborhood_percent=30,.neighborhood_minimum=10,.neighborhood_retained_percent=30,
        .consensus_enabled=1,.consensus_distance_px=3,.consensus_minimum=10,
        .consensus_retained_percent=15,.refinements=1,.refinement_distance_px=3,
        .refinement_minimum=10,.refinement_retained_percent=10,.determinant_floor=10,
        .validation_enabled=1,.validation_flag_bit=1,.validation_close_px=1,
        .validation_broad_px=3,.validation_close_percent=30,.validation_broad_percent=85
    };
    if(out)*out=stock;
}
int x70_registration_fit_affine(const struct x70_registration_affine_request *request,
    struct x70_registration_affine_result *out)
{
    struct x70_registration_affine_result result={.status=X70_REGISTRATION_INVALID};
    struct x70_registration_buffer output,description;
    const unsigned int *reference,*frame;
    unsigned int i,count;
    int matrix[6];
    if(!out)return X70_REGISTRATION_INVALID;
    if(!request){*out=result;return result.status;}
    output.address=(unsigned int)out&0x3fffffffu;output.bytes=sizeof(*out);
    description.address=(unsigned int)request&0x3fffffffu;description.bytes=sizeof(*request);
    /* Refuse before touching output when it aliases any retained input. */
    if(overlap(&output,&description) || overlap(&output,&request->reference) ||
        overlap(&output,&request->frame) || overlap(&output,&request->workspace))return result.status;
    if(!options_valid(&request->options))goto done;
    count=(unsigned int)request->options.rows*request->options.columns;
    if(!buffer(&request->reference,count*4) || !buffer(&request->frame,count*4) ||
        !buffer(&request->workspace,X70_REGISTRATION_AFFINE_WORKSPACE_BYTES) ||
        overlap(&request->workspace,&request->reference) || overlap(&request->workspace,&request->frame) ||
        overlap(&request->workspace,&description))goto done;
    reference=(const unsigned int *)(request->reference.address|0x40000000u);
    frame=(const unsigned int *)(request->frame.address|0x40000000u);
    for(i=0;i<count;i++) {
        /* Stock tests only x for invalidity. Refuse a malformed y sentinel
         * instead of interpreting it as a real observation at 8191.875. */
        if((reference[i]>>16)!=0xffff && (reference[i]&0xffff)==0xffff)goto done;
        if((frame[i]>>16)!=0xffff && (frame[i]&0xffff)==0xffff)goto done;
    }
    result.stock_status=image_estimate_affine_transform((unsigned int)reference,
        frame,0,0,matrix,(void *)(request->workspace.address|0x40000000u),&request->options);
    result.status=result.stock_status==1?X70_REGISTRATION_OK:X70_REGISTRATION_REJECTED;
    if(result.status==X70_REGISTRATION_OK)for(i=0;i<6;i++)result.matrix[i]=matrix[i];
 done:
    *out=result;
    return result.status;
}
int x70_registration_affine_to_retouch(const struct x70_registration_affine_result *fit,int words[14])
{
    unsigned int i;int candidate[14],status=X70_REGISTRATION_REJECTED;
    if(!words)return X70_REGISTRATION_INVALID;
    if(fit && fit->status==X70_REGISTRATION_OK && fit->stock_status==1 && fit->matrix[3] &&
        (long long)fit->matrix[0]*fit->matrix[3]>(long long)fit->matrix[1]*fit->matrix[2] &&
        record_geometry_inverse(0,fit->matrix,candidate)==1)status=X70_REGISTRATION_OK;
    for(i=0;i<14;i++)words[i]=status==X70_REGISTRATION_OK?candidate[i]:0;
    return status;
}
