#include "gr_policy.h"
#include "meter.h"

int highlight_gr_policy_active(unsigned int mode)
{
    return !!(mode&METERING_HIGHLIGHT_JOB_FLAG);
}
int highlight_gr_policy_replace(const struct metering_sample *sample,
                                struct metering_result *result)
{
    struct highlight_gr_result gr;
    if(!sample || !sample->luma || !result || !highlight_gr_policy_active(sample->mode)) return 0;
    result->value=highlight_gr_meter(sample->luma,sample->baseline,sample->origin,&gr);
    result->detail[0]=gr.mean;
    result->detail[1]=gr.reference;
    result->detail[2]=gr.peaks[0];
    result->detail[3]=gr.peaks[1];
    result->detail[4]=gr.peaks[2];
    result->detail[5]=gr.tail;
    result->detail[6]=gr.floor;
    result->detail[7]=gr.brightness;
    return 1;
}
