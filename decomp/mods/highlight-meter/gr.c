#include "meter.h"
/* GR III 2.10 5347b5f0, in EV. reference is mean-scene Bv + 5,
 * not the camera's sensor white. See the port mapping in the research note. */
static float gr_floor(float reference)
{
    if(reference>16.0f) return -0.5f;
    if(reference>12.0f) return (reference-12.0f)*-0.5f*0.25f;
    if(reference>5.0f) return 0.0f;
    if(reference>2.0f) return ((5.0f-reference)*1.5f)/3.0f;
    return 1.5f;
}
/* Compare means in the source's integer centi-EV coordinates. Translating
 * every float cell by baseline before summation can move an exactly equal
 * cell across a strict threshold. The resulting tail membership change can
 * be several EV even when only baseline changes by one centi-EV.
 * Each sum and cross product fits s32: 256 signed-halfword cells at most.
 */
static float gr_tail(const short *luma,int baseline,int total)
{
    int threshold_sum=total;
    unsigned int threshold_count=256,pass,i;
    for(pass=0;pass<2;++pass) {
        int sum=0;
        unsigned int count=0;
        for(i=0;i<256;++i)
            if((int)luma[i]*(int)threshold_count>threshold_sum) {
                sum+=luma[i];++count;
            }
        if(!count) break;
        threshold_sum=sum;threshold_count=count;
    }
    return (float)(((double)threshold_sum/threshold_count-baseline)/100.0);
}
/* The brightest cell of the centered square, in EV, or the mean. The square is
 * searched in the integer coordinates: the meter runs inside stock AE frames on
 * the AE calculation task, whose stack size is unknown, so it keeps no EV grid. */
static float gr_peak(const short *luma,int baseline,float mean,int width)
{
    int brightest=-32768;
    float peak;
    int x,y,start=(16-width)/2;
    /* GR symmetric endpoints: an odd requested extent rounds up. */
    for(y=start;y<16-start;++y) for(x=start;x<16-start;++x)
        if(luma[y*16+x]>brightest) brightest=luma[y*16+x];
    peak=(brightest-baseline)/100.0f;
    return peak>mean?peak:mean;
}
int highlight_gr_meter(const short *luma,int baseline,int origin,struct highlight_gr_result *out)
{
    float mean;
    int total=0;
    unsigned int i;
    for(i=0;i<256;++i) total+=luma[i];
    mean=(float)(((double)total/256.0-baseline)/100.0);
    out->mean=mean;
    out->reference=(float)(((double)total/256.0-origin)/100.0+5.0);
    out->peaks[0]=gr_peak(luma,baseline,mean,16);
    out->peaks[1]=gr_peak(luma,baseline,mean,(int)(16*0.8));
    out->peaks[2]=gr_peak(luma,baseline,mean,(int)(16*0.5));
    float peaks=(out->peaks[0]+out->peaks[1]+out->peaks[2])/3.0f;
    out->tail=gr_tail(luma,baseline,total);
    out->floor=mean+gr_floor(out->reference);
    /* LOW is the GR III placement: the bright tail 1 EV and the peaks 2 EV above the target.
     * HIGH drops both offsets, so the brightest region lands at middle gray (about 1.7 EV
     * darker), as a spot meter on it would. */
    out->brightness=highlight_gr_level==HIGHLIGHT_GR_LEVEL_HIGH ?
        (float)((double)out->tail*0.3+(double)peaks*0.7) :
        (float)(((double)out->tail-1.0)*0.3+((double)peaks-2.0)*0.7);
    if(out->brightness<out->floor) out->brightness=out->floor;
    float value=baseline+out->brightness*100.0f;
    /* The target report is s16; this is representation saturation, not a
     * policy limit on darkening. Round only the final EV result to centi-EV. */
    if(value>=32767.0f) return 32767;
    if(value<=-32768.0f) return -32768;
    return (int)(value+(value<0.0f?-0.5f:0.5f));
}
