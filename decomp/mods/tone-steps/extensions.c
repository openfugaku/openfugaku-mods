/* X70-native tone extensions. Names are persistent; keys are menu-local.
 * Integer recipe fields remain stock fallbacks for older builds. */
#include "x70mod.h"
#include "fm_event.h"
#include "x70mod.h"
#include "fm_features.h"
#include "api.h"
#include "x70_menu.h"
#include "x70_lifetime.h"
#include "x70_bitmaps.h"
#include "x70_stock_choices.h"
#include "x70_walkthrough_native.h"
#include "tone_extensions.generated.h"
#include "tone_steps.h"
#include "x70_level_labels.h"
#include "x70_makernote.h"
#include "native_state_target.h"
#include "fm_raw_conversion.h"

extern void x70_settings_apply_stock(unsigned int, unsigned int);
extern unsigned int x70_settings_current_stock(unsigned int);
extern struct x70_menu_node ui_shooting_menu_node, ui_raw_conversion_node;
struct tone_owner { unsigned int setting; int value; unsigned int key; const unsigned int *keys; };
static const unsigned int highlight_keys[] = TONE_HIGHLIGHT_MENU_KEYS;
static const unsigned int shadow_keys[] = TONE_SHADOW_MENU_KEYS;
static const unsigned int color_keys[] = TONE_COLOR_MENU_KEYS;
static const unsigned int raw_highlight_keys[] = TONE_HIGHLIGHT_RAW_KEYS;
static const unsigned int raw_shadow_keys[] = TONE_SHADOW_RAW_KEYS;
static const unsigned int raw_color_keys[] = TONE_COLOR_RAW_KEYS;
X70_SHARED unsigned int tone_steps_live_keys[3];
/* The shooting settings, then RAW CONVERSION's (no input field: stock's
 * current key is read through x70_settings_current_stock). */
/* Read by core 1 (x70_stock_override_current, a still stage) and written by CPU0: uncached. */
X70_SHARED static struct tone_owner owners[] = {
    {TONE_HIGHLIGHT_SETTING, 0, 2, highlight_keys},
    {TONE_SHADOW_SETTING, 0, 2, shadow_keys},
    {TONE_COLOR_SETTING, 0, 2, color_keys},
    {TONE_HIGHLIGHT_RAW_SETTING, 0, 2, raw_highlight_keys},
    {TONE_SHADOW_RAW_SETTING, 0, 2, raw_shadow_keys},
    {TONE_COLOR_RAW_SETTING, 0, 2, raw_color_keys},
};
#define SHOOTING_MODE 3
static int playback(void) { return FUJIMOD_NATIVE_MODE() != SHOOTING_MODE; }
/* HIGHLIGHT and SHADOW add half steps within +-2 and the X100VI's +2.5 .. +4
 * (lib/films hs_scale.c); COLOR adds +-3 and +-4. Added choice n is key 6 + n. */
static const int halves[] = {3,1,-1,-3,5,6,7,8};
static const int extremes[] = {4,3,-3,-4};
static const char *const half_names[] = {"+1.5", "+0.5", "-0.5", "-1.5", "+2.5", "+3", "+3.5", "+4"};
static const char *const color_names[] = {"+4", "+3", "-3", "-4"};
#define ADDED(axis) ((axis)==2 ? 4u : 8u)
#define ADDED_KEY(axis,key) ((key)>=6 && (key)<6+ADDED(axis))
static int index_of(struct tone_owner *o) { return (int)(o-owners); }
static int axis_of_owner(struct tone_owner *o) { return index_of(o)%3; }
/* The stock whole step under half units: nearest zero, +2 past it. */
static int stock_whole(int units) { return units>4 ? 2 : units/2; }
static int fallback(struct tone_owner *o) { return axis_of_owner(o)==2 ? (o->value>0?2:-2) : stock_whole(o->value); }
/* The extension key, hidden or not: a hidden feature keeps it for SHOW. */
static unsigned int remembered(void *context)
{
    struct tone_owner *o=context;
    int i=axis_of_owner(o), f=fallback(o);
    if(!ADDED_KEY(i,o->key))return X70_MOD_VALUE_NONE;
    /* The stock value underneath the extension is read through the stock
     * getter, which returns the stock choice key (0..4 = +2 .. -2) for both
     * shooting and RAW CONVERSION. ui_input_settings' X70 field offsets differ
     * on other bodies, so the field is not read directly. */
    return x70_settings_current_stock(o->setting)==o->keys[2-f] ? o->key : X70_MOD_VALUE_NONE;
}
static unsigned int current(void *context)
{ return FM_FEATURE_HIDDEN() ? X70_MOD_VALUE_NONE : remembered(context); }
static void set_live(struct tone_owner *o, unsigned int key)
{ unsigned int i=index_of(o); if(i<3)tone_steps_live_keys[i]=key; }
extern int ui_apply_record_params_after_avout(void);
/* A menu choice runs on the UI task (1), which publishes the record parameters after it. A restore from
 * SETTINGS.JSN (power-on, an SD card change) runs on the settings task: publish them on the UI task, or
 * stills develop with the stock values the power-on published. One post covers every axis restored. */
X70_SHARED static volatile int publish_pending;
static void publish(void)
{
    publish_pending=0;
    (void)ui_apply_record_params_after_avout();
    x70_callback_returned();
}
static void publish_off_ui(void)
{
    if ((dispatch_current_task()&0xffff)==1 || publish_pending) return;
    publish_pending=1;
    x70_callback_issued();
    if (x70_menu_post(publish)) { publish_pending=0; x70_callback_returned(); }
}
static void apply(void *context, unsigned int key)
{
    struct tone_owner *o=context;
    if(!ADDED_KEY(axis_of_owner(o),key))return;
    o->value=(axis_of_owner(o)==2?extremes:halves)[key-6];
    /* Stock must see the fallback while applying it, including callbacks
     * that reconcile availability and read the profile preference. */
    o->key=X70_MOD_VALUE_NONE;
    x70_settings_apply_stock(o->setting,o->keys[2-fallback(o)]);
    o->key=key;
    set_live(o,key);
    publish_off_ui();
}
static void clear(void *context, unsigned int key)
{ struct tone_owner *o=context;o->key=key;set_live(o,key); }
/* The stock profile already holds the fallback, so the preference getter must
 * not report the extension key as the profile value. */
static unsigned int profile_value(void *context, unsigned int key)
{ (void)context;(void)key;return X70_MOD_VALUE_NONE; }
static int status(void *context, unsigned int key)
{ struct tone_owner *o=context;(void)key;return ui_setting_availability(o->setting,0); }
X70_STOCK_CHOICE(tone_highlight,TONE_HIGHLIGHT_SETTING,6,"highlight",half_names,
    .context=&owners[0],.current=current,.apply=apply,.clear=clear,.status=status,.profile_value=profile_value,.remembered=remembered);
X70_STOCK_CHOICE(tone_shadow,TONE_SHADOW_SETTING,6,"shadow",half_names,
    .context=&owners[1],.current=current,.apply=apply,.clear=clear,.status=status,.profile_value=profile_value,.remembered=remembered);
X70_STOCK_CHOICE(tone_color,TONE_COLOR_SETTING,6,"color",color_names,
    .context=&owners[2],.current=current,.apply=apply,.clear=clear,.status=status,.profile_value=profile_value,.remembered=remembered);
X70_STOCK_CHOICE(tone_raw_highlight,TONE_HIGHLIGHT_RAW_SETTING,6,"raw_highlight",half_names,
    .context=&owners[3],.current=current,.apply=apply,.clear=clear,.status=status,.profile_value=profile_value,.remembered=remembered);
X70_STOCK_CHOICE(tone_raw_shadow,TONE_SHADOW_RAW_SETTING,6,"raw_shadow",half_names,
    .context=&owners[4],.current=current,.apply=apply,.clear=clear,.status=status,.profile_value=profile_value,.remembered=remembered);
X70_STOCK_CHOICE(tone_raw_color,TONE_COLOR_RAW_SETTING,6,"raw_color",color_names,
    .context=&owners[5],.current=current,.apply=apply,.clear=clear,.status=status,.profile_value=profile_value,.remembered=remembered);

/* Outside shooting only RAW conversions develop, with RAW CONVERSION's values. */
int tone_steps_current(unsigned int axis, int fallback_value)
{
    struct tone_owner *o;
    if(axis>=3 || FM_FEATURE_HIDDEN())return fallback_value;
    o=&owners[axis+(playback()?3:0)];
    return current(o)!=X70_MOD_VALUE_NONE ? o->value : fallback_value;
}
unsigned int tone_steps_key(unsigned int axis, int value)
{
    unsigned int i;const int *values=axis==2?extremes:halves;
    for(i=0;i<ADDED(axis);i++)if(value==values[i])return 6+i;
    return owners[axis].keys[2-(axis==2?value:stock_whole(value))];
}
/* The card screen previews only volatile state; ui_apply_setting owns persistence. */
void tone_steps_preview(unsigned int axis, int value)
{
    struct tone_owner *o=&owners[axis];unsigned int key=tone_steps_key(axis,value);
    o->key=key;o->value=value;tone_steps_live_keys[axis]=key;
}
/* Recipes use these optional providers only when this mod is built. HIGHLIGHT
 * and SHADOW values are signed half units; COLOR is whole units. */
static int axis_of(unsigned int setting)
{
    int axis;
    for(axis=0;axis<3;axis++)if(owners[axis].setting==setting)return axis;
    return -1;
}
static const char *const axis_names[]={"highlight","shadow","color"};
static int index_of_units(int axis,int units)
{
    const int *values=axis==2?extremes:halves;
    int n;
    for(n=0;n<(int)ADDED(axis);n++)if(values[n]==units)return n;
    return -1;
}
/* Record `units` as a named extension of `setting` in the snapshot and report
 * the stock value that stays underneath it. Zero when `units` is a stock value
 * or the snapshot is full. */
int tone_steps_recipe_set(unsigned int setting,int units,x70_stock_choice_snapshot *snapshot,int *fallback_value)
{
    int axis=axis_of(setting),n=axis<0?-1:index_of_units(axis,units);
    settings_stock_choices_values_item_t *item;
    if(n<0)return 0;
    x70_stock_choice_snapshot_forget(snapshot,setting,0);
    if(snapshot->values.n>=X70_STOCK_CHOICE_CAPACITY)return 0;
    item=&snapshot->values.items[snapshot->values.n++];
    __builtin_memset(item,0,sizeof *item);
    __builtin_strcpy(item->setting,axis_names[axis]);
    __builtin_strcpy(item->value,(axis==2?color_names:half_names)[n]);
    *fallback_value=axis==2?(units>0?2:-2):stock_whole(units);
    return 1;
}
/* The named extension the snapshot holds for `setting`, as units. */
int tone_steps_recipe_value(unsigned int setting,const x70_stock_choice_snapshot *snapshot,int *units)
{
    int axis=axis_of(setting),n;
    unsigned int i;
    if(axis<0)return 0;
    for(i=0;i<snapshot->values.n && i<X70_STOCK_CHOICE_CAPACITY;i++){
        const settings_stock_choices_values_item_t *item=&snapshot->values.items[i];
        if(__builtin_strcmp(item->setting,axis_names[axis]))continue;
        for(n=0;n<(int)ADDED(axis);n++)if(!__builtin_strcmp(item->value,(axis==2?color_names:half_names)[n])){
            *units=(axis==2?extremes:halves)[n];return 1;
        }
    }
    return 0;
}
/* Recipe editor: the n-th extension choice of `setting`. */
int tone_steps_recipe_choice(unsigned int setting,int n,x70_stock_choice_snapshot *snapshot,int *value)
{
    int axis=axis_of(setting);
    if(axis<0 || n<0 || n>=(int)ADDED(axis))return 0;
    return tone_steps_recipe_set(setting,(axis==2?extremes:halves)[n],snapshot,value);
}

/* Tables retain stock records and add four (COLOR) or eight new records. New
 * Q artwork uses the same stock frame as the associated numeric fallback. */
#define ROWS(owner) (5+ADDED((owner)%3))
#define TABLE(name, PREFIX, setting, owner, order, parent, rowkey) \
    static const struct x70_menu_record name##_stock[]=PREFIX##_DATA; \
    static const unsigned int name##_keys[]=PREFIX##_KEYS; \
    static struct x70_menu_child name##_children[]=PREFIX##_ORDER; \
    static struct x70_menu_record name##_records[ROWS(owner)]; \
    X70_MENU_NODE_WORD(PREFIX##_NODE,0x18,name##_children,PREFIX##_CHILDREN, FM_PHASE_STARTUP); \
    X70_MENU_NODE_WORD(PREFIX##_NODE,0x1c,name##_records,PREFIX##_RECORDS, FM_PHASE_MAIN); \
    NATIVE_SETTING(name,name,(unsigned int)&PREFIX##_NODE,setting, \
        (const unsigned int *)name##_children,0,ROWS(owner),0,0,0,(unsigned int)&owners[owner].key,order,parent,rowkey)
NATIVE_LAYOUT;

#define SHOOTING (unsigned int)&ui_shooting_menu_node
#define RAW (unsigned int)&ui_raw_conversion_node
TABLE(highlight_menu,TONE_HIGHLIGHT_MENU,TONE_HIGHLIGHT_SETTING,0,1,SHOOTING,0x1d);
TABLE(highlight_quick,TONE_HIGHLIGHT_QUICK,TONE_HIGHLIGHT_SETTING,0,2,0,0);
TABLE(shadow_menu,TONE_SHADOW_MENU,TONE_SHADOW_SETTING,1,1,SHOOTING,0x1e);
TABLE(shadow_quick,TONE_SHADOW_QUICK,TONE_SHADOW_SETTING,1,2,0,0);
TABLE(color_menu,TONE_COLOR_MENU,TONE_COLOR_SETTING,2,1,SHOOTING,3);
TABLE(color_quick,TONE_COLOR_QUICK,TONE_COLOR_SETTING,2,2,0,0);
TABLE(highlight_raw,TONE_HIGHLIGHT_RAW,TONE_HIGHLIGHT_RAW_SETTING,3,1,RAW,8);
TABLE(shadow_raw,TONE_SHADOW_RAW,TONE_SHADOW_RAW_SETTING,4,1,RAW,9);
TABLE(color_raw,TONE_COLOR_RAW,TONE_COLOR_RAW_SETTING,5,1,RAW,5);
extern const struct x70_bitmap_resource tone_q_0,tone_q_1,tone_q_2,tone_q_3,tone_q_4,tone_q_5,tone_q_6,tone_q_7,
    tone_q_8,tone_q_9;
/* Q artwork of added choice n: H/S 0..7, then COLOR 0..3 (+4 and +3 shared). */
static const struct x70_bitmap_resource *const artwork[]={&tone_q_0,&tone_q_1,&tone_q_2,&tone_q_3,
    &tone_q_8,&tone_q_5,&tone_q_9,&tone_q_4, &tone_q_4,&tone_q_5,&tone_q_6,&tone_q_7};
/* Label of added choice n: COLOR +4, +3, -3, -4; H/S the half steps, +2.5,
 * +3, +3.5, +4. */
static unsigned int label_id(int color,int n)
{
    if(color)return X70_LEVEL_LABEL(n<2?4-n:-1-n);
    return n<4||n==4||n==6 ? X70_HALF_LABEL(n<4?n:n==4?4:5) : X70_LEVEL_LABEL(n==5?3:4);
}
static void table(struct x70_menu_record *records,
                  const struct x70_menu_record *stock,const unsigned int *keys,int color,int quick,int raw)
{
    static const int tone_order[]=TONE_HS_ORDER;
    static const int color_order[]=TONE_COLOR_ORDER;
    unsigned int i;
    for(i=0;i<(color?9u:13u);i++){
        int k=(color?color_order:tone_order)[i], added=k>=6, index=added?0:k;
        (void)keys;
        records[i]=stock[index];
        /* Word 1 names the choice in the popup ("(+2) HIGH"); word 0 is the
         * row value, already a number. Number both, as the X100VI does.
         * RAW CONVERSION's rows show no value (stock word 0 is 0 there). */
        if(!quick&&!added)records[i].word[1]=X70_LEVEL_LABEL(2-index);
        if(added){unsigned int label=(color?8:0)+k-6;
            if(!quick&&!raw)records[i].word[0]=label_id(color,k-6);
            records[i].word[1]=quick?X70_RESOURCE_ID(*artwork[label]):label_id(color,k-6);
        }
    }

}
/* The shown row orders (generate.py ORDERS): HIGHLIGHT and SHADOW put +4 .. +2.5
 * first and interleave the half steps; COLOR puts +4/+3 first and -3/-4 last. */
static const struct x70_menu_child shown_order[2][14]={TONE_HIGHLIGHT_MENU_ORDER,TONE_COLOR_MENU_ORDER};
/* Hidden, the rows are stock's: the five stock children and records. */
static void show(struct x70_menu_child *children,const struct x70_menu_child *order,struct x70_menu_record *records,
                 const struct x70_menu_record *stock,const unsigned int *keys,int color,int quick,int raw)
{
    unsigned int i;
    if(FM_FEATURE_HIDDEN()){
        for(i=0;i<5;i++){children[i].key=(int)i;children[i].node=0;records[i]=stock[i];}
        children[5].key=X70_MENU_CHILD_END_KEY;children[5].node=0;
    } else {
        for(i=0;i<(color?10u:14u);i++)children[i]=order[i];
        table(records,stock,keys,color,quick,raw);
    }
}
/* SHARPNESS has no extension: its stock choices only take X100VI numbers. */
static const struct x70_menu_record sharpness_stock[]=TONE_SHARPNESS_MENU_DATA;
static struct x70_menu_record sharpness_records[5];
X70_MENU_NODE_WORD(TONE_SHARPNESS_MENU_NODE,0x1c,sharpness_records,TONE_SHARPNESS_MENU_RECORDS, FM_PHASE_MAIN);
#define BUILD(name,color,quick,raw) show(name##_children,shown_order[color],name##_records,name##_stock,name##_keys,color,quick,raw)
static void show_sharpness(void)
{
    unsigned int i;
    for(i=0;i<5;i++){
        sharpness_records[i]=sharpness_stock[i];
        if(!FM_FEATURE_HIDDEN())sharpness_records[i].word[1]=X70_LEVEL_LABEL(2-(int)i);
    }
}
unsigned int tone_steps_recipe_resource(unsigned int setting,unsigned int key)
{
    unsigned int axis;
    for(axis=0;axis<3;axis++)if(owners[axis].setting==setting)
        return ADDED_KEY(axis,key) ? label_id(axis==2,(int)key-6) : 0;
    return 0;
}
static void show_all(void)
{
    BUILD(highlight_menu,0,0,0);BUILD(highlight_quick,0,1,0);
    BUILD(shadow_menu,0,0,0);BUILD(shadow_quick,0,1,0);
    BUILD(color_menu,1,0,0);BUILD(color_quick,1,1,0);
    BUILD(highlight_raw,0,0,1);BUILD(shadow_raw,0,0,1);BUILD(color_raw,1,0,1);
    show_sharpness();
}
void tone_steps_init(void)
{
    tone_highlight_register();tone_shadow_register();tone_color_register();
    tone_raw_highlight_register();tone_raw_shadow_register();tone_raw_color_register();
    show_all();
}
FM_ON(FM_BootScreenOn, tone_steps_init);
FM_ON(FM_FeaturesChanged, show_all);

/* MakerNote: the values the still developed with (tone_steps_pass), each
 * plus 4 in a nibble: HIGHLIGHT and SHADOW half units (-4 .. 8), COLOR units. */
#define MAKER_TONES 0x1f04
#define MAKER_ENTRIES_MAX 512
extern int tone_steps_pass[3];
static unsigned int shot_tones(void)
{
    unsigned int axis, packed=0;
    for(axis=0;axis<3;axis++){
        int units=tone_steps_pass[axis];
        packed|=(unsigned int)(units>=-4 && units<=8 ? units+4 : 4)<<(4*axis);
    }
    return packed;
}
X70_SHARED static struct x70_makernote_tag maker_tag = {0, MAKER_TONES, X70_MAKERNOTE_SHORT, shot_tones};

/* The tones of the last image playback parsed, or -1: RAW CONVERSION opens
 * on the RAF whose header it parsed last. */
static int parsed_tones = -1;
static void read_tones(unsigned char *directory, unsigned char *tiff, struct exif_parser *parser, int result)
{
    unsigned int count = (unsigned int)directory[0] | (unsigned int)directory[1] << 8, index;
    (void)tiff;(void)parser;
    parsed_tones = -1;
    if (count > ((unsigned int)result - 2) / 12 || count > MAKER_ENTRIES_MAX)
        return;
    for (index = 0; index < count; ++index) {
        const unsigned char *entry = directory + 2 + index * 12;
        if (((unsigned int)entry[0] | (unsigned int)entry[1] << 8) == MAKER_TONES &&
            ((unsigned int)entry[2] | (unsigned int)entry[3] << 8) == X70_MAKERNOTE_SHORT) {
            parsed_tones = (int)((unsigned int)entry[8] | (unsigned int)entry[9] << 8);
            return;
        }
    }
}
X70_SHARED static struct x70_makernote_reader maker_reader = {0, read_tones};
static void register_makernote(void)
{
    (void)x70_makernote_add(&maker_tag);
    (void)x70_makernote_read(&maker_reader);
}
FM_ON(FM_BootSettings, register_makernote);

/* RAW CONVERSION commits through ui_update_raw_conversion_setting
 * (lib/films/raw-conversion's gate), not ui_apply_setting: an added key
 * commits the stock value under it, a stock key clears the extension. */
void film_raw_update_stock(int setting, int key);
int tone_steps_raw_update(int setting, int key)
{
    unsigned int i;
    for(i=3;i<6;i++){
        struct tone_owner *o=&owners[i];
        if(o->setting!=(unsigned int)setting)continue;
        if(!ADDED_KEY(i%3,(unsigned int)key)){o->key=(unsigned int)key;return 0;}
        o->value=(i==5?extremes:halves)[key-6];
        film_raw_update_stock(setting,(int)o->keys[2-fallback(o)]);
        o->key=(unsigned int)key;
        return 1;
    }
    return 0;
}

/* Stock opens each RAW CONVERSION row on the RAF's stock value, the one
 * under an extension; the extension itself comes from the MakerNote. */
static void raw_open(const struct FM_RawConversionOpened *event)
{
    unsigned int axis;
    (void)event;
    for(axis=0;axis<3;axis++){
        struct tone_owner *o=&owners[axis+3];
        int units=parsed_tones<0 ? 0 : (parsed_tones>>(4*axis)&15)-4, n=-1, k;
        const int *values=axis==2?extremes:halves;
        for(k=0;k<(int)ADDED(axis);k++)if(values[k]==units)n=k;
        o->key=n<0 ? X70_MOD_VALUE_NONE : 6+(unsigned int)n;
        o->value=n<0 ? 0 : units;
    }
}
FM_ON(FM_RawConversionOpened, raw_open);
FM_FEATURE("TONE STEPS");
