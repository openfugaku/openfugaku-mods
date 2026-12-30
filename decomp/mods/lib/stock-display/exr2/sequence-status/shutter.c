#include "x70mod.h"
#include "x70_menu.h"
#include "ui/record/ui_input_settings.h"
#include "internal.h"

/* Keep stock axis policy, replacing a visible invalid shutter with red. */
int FM_StockDisplay_sequenceShutterColor(int original,unsigned int event)
{
    return event==13 && original!=5 && FM_StockDisplay_sequenceShown() && FM_StockDisplay_sequenceRefused() ? 2 : original;
}

extern void overlay_exposure_duration_label(char *);
extern char *overlay_dispatch_value_label(unsigned int);
extern int conversion_decode_numeric_value(int,int,unsigned int,int);
extern void overlay_format_number_with_zero(unsigned char *,int,int,int);
extern char *string_append(char *,const char *);
extern int string_length(const char *);
void FM_StockDisplay_sequenceShutterLabel(char *destination)
{
    int value,fraction,length,step=READ(ui_input_settings.field_00b0);
    if(!FM_StockDisplay_sequenceVisible() || step<13 || step>74) {
        overlay_exposure_duration_label(destination);return;
    }
    /* Use stock's nominal shutter vocabulary, while REC retains its shorter
     * constituent exposure. Do not modify the shared overlay snapshot. */
    value=conversion_decode_numeric_value(step,0,0,0);
    if(value<0)value=-value;
    overlay_format_number_with_zero((unsigned char *)destination,value/100,10,4);
    fraction=value%100/10;
    if(fraction) {
        string_append(destination,".");length=string_length(destination);
        overlay_format_number_with_zero((unsigned char *)destination+length,fraction,10,4);
    }
    if(conversion_decode_numeric_value(step,0,0,0)<1)string_append(destination,"\"");
}
FM_HOOK_CALL(overlay_dispatch_value_label,overlay_exposure_duration_label,1,FM_StockDisplay_sequenceShutterLabel);
