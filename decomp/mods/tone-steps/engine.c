/* Preserve stock family/DR selection and interpolate the 22 gain controls,
 * never selector IDs. */
#include "api.h"
#include "x70mod.h"
#include "tone_steps.h"

#include "fm_film_contribution.h"
#include "fm_film_still_exr2.h"
#include "connectivity/ptp/vendor/imaging_config/scan_option_layout.h"

void scan_set_checked_kind(struct scan_options *,int,int,int);
/* Stock names whose generated API prototypes do not match these call sites. */
void scan_set_shadow_kind(struct scan_options *,int,int,int) __asm__("scan_request_translate_checked_kind_100");
void scan_set_option_110(struct scan_options *,int,int,int);
void scan_compute_color_gain(unsigned char *, const struct scan_options *) __asm__("scan_caller_010984b8_helper_4");
X70_SHARED int tone_steps_pass[3];
/* The live selection (tone_steps_current, 0 for stock) each axis had at its
 * last import. Extension values are never 0. */
X70_SHARED int tone_steps_latched[3];
/* The stock H/S option under a value in half units: nearest zero, +2 past it. */
static int stock_option(int half){return half>4?0:2-half/2;}
static void latch(struct scan_options *o,int value,int first,int second,unsigned int axis)
{
    int selected=tone_steps_current(axis,axis==2?0:2*(2-value));
    int fallback=axis==2?(selected>0?0:4):stock_option(selected);
    int actual=axis==0?o->option_0fc:axis==1?o->option_100:o->option_110;
    tone_steps_latched[axis]=tone_steps_current(axis,0);
    tone_steps_pass[axis]=ui_query_configuration_either_nonzero(first,second) && actual==fallback ? selected : axis==2?0:2*(2-actual);
}
static void highlight(struct scan_options *o,int v,int a,int b)
{scan_set_checked_kind(o,v,a,b);latch(o,v,a,b,0);}
static void shadow(struct scan_options *o,int v,int a,int b)
{scan_set_shadow_kind(o,v,a,b);latch(o,v,a,b,1);}
static void color(struct scan_options *o,int v,int a,int b)
{scan_set_option_110(o,v,a,b);latch(o,v,a,b,2);}
/* The dcfu imports call scan_set_option_110 with the record's geometry kind,
 * not COLOR: the record has no COLOR field. Latching that value clears COLOR
 * on every still pass, so these imports carry HIGHLIGHT and SHADOW only and
 * COLOR stays at the value the live import latched. */
#define IMPORT_LEVELS(caller) \
 FM_HOOK_CALL(caller,scan_set_checked_kind,1,highlight); \
 FM_HOOK_CALL(caller,scan_set_shadow_kind,1,shadow)
#define IMPORT(caller) \
 IMPORT_LEVELS(caller); \
 FM_HOOK_CALL(caller,scan_set_option_110,1,color)
IMPORT(scan_import_configuration);
IMPORT_LEVELS(dcfu_import_scan_configuration);
IMPORT_LEVELS(dcfu_import_scan_record);
/* X70's RAW processing request calls the same three setters and latches all
 * three axes itself, so it cannot inherit a preceding live pass. On x100t the
 * function is folded (its twin 01208e54 is a return-0 stub with no target
 * body), so no hook site exists there. Drop the three records at SOURCE level
 * via the per-firmware compile-time gate (FM_TONE_STEPS_DROP_FOLDED_PROCESSING_REQUEST_HOOK,
 * set by fujimod.json firmware_options for x100t-111). */
#if !FM_TONE_STEPS_DROP_FOLDED_PROCESSING_REQUEST_HOOK
FM_HOOK_CALL(s53c_apply_processing_request,scan_set_checked_kind,1,highlight);
FM_HOOK_CALL(s53c_apply_processing_request,scan_set_shadow_kind,1,shadow);
FM_HOOK_CALL(s53c_apply_processing_request,scan_set_option_110,1,color);
#endif

/* Nonzero while the live selection differs from the one the last import
 * latched: a half step or COLOR extreme whose stock value underneath did not
 * change. Clears itself at the next import. */
int tone_steps_stale(unsigned int axis)
{ return axis<3 && tone_steps_current(axis,0)!=tone_steps_latched[axis]; }

/* HIGHLIGHT (axis 0) or SHADOW (1) of this pass in half steps. A different
 * pass-local stock option must never inherit an extension. */
int tone_steps_half(const void *dev,unsigned int axis)
{
    const struct scan_options *o=dev;
    int stock=axis?o->option_100:o->option_0fc,v=tone_steps_pass[axis!=0];
    return stock_option(v)==stock?v:2*(2-stock);
}
void tone_steps_export(void *dev,unsigned short *out)
{
    struct scan_options *o=dev;
    int saved_h=o->option_0fc,saved_s=o->option_100;
    int full_h=tone_steps_half(dev,0),full_s=tone_steps_half(dev,1);
    int h=full_h>4?4:full_h,s=full_s>4?4:full_s,hs[2],ss[2],nh,ns,a,b;
    unsigned int sum[22]={0},i;
    if(!(h%2) && !(s%2))scan_compute_export_value(dev,out);
    else{
    hs[0]=h/2;hs[1]=hs[0]+(h>0?1:-1);nh=h%2?2:1;
    ss[0]=s/2;ss[1]=ss[0]+(s>0?1:-1);ns=s%2?2:1;
    for(a=0;a<nh;a++)for(b=0;b<ns;b++){
        unsigned short corner[22];o->option_0fc=2-hs[a];o->option_100=2-ss[b];
        scan_compute_export_value(dev,corner);
        for(i=0;i<22;i++)sum[i]+=corner[i];
    }
    o->option_0fc=saved_h;o->option_100=saved_s;
    for(i=0;i<22;i++)out[i]=(unsigned short)((sum[i]+nh*ns/2)/(nh*ns));
    }
    /* Past +2 a stock film follows its X100VI row from the +2 controls (lib/film-engine/exr2). */
    if(full_h>4||full_s>4)
        FM_FilmExr2_extendTone(dev,out,full_h,full_s);
}
static void color_gain(unsigned char *out,const struct scan_options *o)
{
    int c=tone_steps_pass[2];
    scan_compute_color_gain(out,o);
    if(o->option_110!=(c>0?0:4))return;
    switch(c){case -4:*out=102;break;case -3:*out=109;break;case 3:*out=147;break;case 4:*out=154;break;}
}
FM_HOOK_CALL(scan_compute_base_coefficients,scan_compute_color_gain,1,color_gain);
FM_HOOK_CALL(scan_compute_signed_coefficients,scan_compute_color_gain,1,color_gain);

/* What the film stage is built from, and its gain table, at the half steps and COLOR extremes. */
static void edit_levels(const FM_FilmStageEdit *edit)
{
    unsigned char level;
    color_gain(&level,edit->development);
    edit->levels->color=level;
    edit->levels->highlight=tone_steps_half(edit->development,0);
    edit->levels->shadow=tone_steps_half(edit->development,1);
}
FM_FILM_CONTRIBUTION(tone_levels, FM_FILM_STAGE_LEVELS, FM_FILM_ORDER_TONE, edit_levels);
static void edit_gain(const FM_FilmStageEdit *edit)
{
    tone_steps_export(edit->development,edit->gain);
}
FM_FILM_CONTRIBUTION(tone_gain, FM_FILM_STAGE_GAIN, FM_FILM_ORDER_TONE, edit_gain);
