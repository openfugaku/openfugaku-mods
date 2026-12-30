/* OFR vocabulary with FujiMod extensions, strict JSON and generated codecs. */
#include <string.h>
#include "recipes.h"
#include "fm_recipe_document.h"
#include "upgrade.h"
#include "fm_owner.h"
#include "x70_json.h"
#include "x70_mod_settings.h"
#include "fm_custom_setting_fields.generated.h"

const char *const recipes_keys[RECIPE_KEYS] = {
    "film", "dr", "wb", "kelvin", "wb_shift", "wb_shift", "highlight", "shadow",
    "color", "sharpness", "nr", "iso", "auto_iso1_base", "auto_iso1_max",
    "auto_iso1_min_shutter", "auto_iso2_base", "auto_iso2_max", "auto_iso2_min_shutter",
    "auto_iso3_base", "auto_iso3_max", "auto_iso3_min_shutter", "ev"
};
const unsigned short recipes_kelvins[] = {2500,2550,2650,2700,2800,2850,2950,3000,3100,3200,
    3300,3400,3600,3700,3800,4000,4200,4300,4500,4800,5000,5300,5600,5900,
    6300,6700,7100,7700,8300,9100,10000};
const unsigned short recipes_isos[] = {64,80,100,160,200,250,320,400,500,640,800,1000,1250,
    1600,2000,2500,3200,4000,5000,6400,10000,12800,25600,51200};
const unsigned short recipes_shutters[] = {4,8,15,30,40,60,80,100,125,160,200,250,320,400,500};

void recipes_issue(struct recipes_report *r, int line, int kind, const char *key)
{
    int n;
    if (!r) return;
    r->total++;
    if (r->count >= RECIPES_ISSUES_MAX) return;
    n = r->count++;
    r->issues[n].line = line;
    r->issues[n].kind = kind;
    { int i = 0; while (i < 31 && key[i]) { r->issues[n].key[i] = key[i]; i++; } r->issues[n].key[i] = 0; }
}
/* The file a codec call works on, as version 2. The caller keeps the text the
 * SD card holds. */
static char document[RECIPES_TEXT_SIZE];
/* Every enrolled custom setting's values out of a parsed file. A setting
 * custom settings control whose mod is not installed cannot be honored: a
 * file asking for anything but its default is refused, never rounded. */
static int custom_values(struct recipe *r,const settings_recipe_t *v)
{
    unsigned int id,i;
    for(i=0;i<FM_CUSTOM_VALUES;++i)FM_CustomValues_set(&r->custom,i,fm_custom_value_read(v,i));
    for(id=0;id<FM_CUSTOM_SETTINGS;++id){
        const struct fm_custom_setting_format *format=&fm_custom_setting_formats[id];
        if(!FM_CustomValues_has(&r->custom,id))continue;
        int unavailable=!FM_CustomSetting_owner(id)&&!FM_CustomSetting_isGlobal(id);
        for(i=format->first;i<(unsigned int)format->first+format->count;++i){
            int stored=FM_CustomValues_get(&r->custom,i);
            if(!FM_CustomValue_valid(i,stored)||(unavailable&&stored!=fm_custom_value_formats[i].initial))return 0;
        }
    }
    return 1;
}
/* Exact tone values: HIGHLIGHT and SHADOW in half units, COLOR in whole units.
 * A value outside the stock range is a named extension in the snapshot with its
 * stock fallback in values[]; the file's number is its single source. */
static int tone_setting(int key)
{
    unsigned int row;
    for(row=0;row<RECIPES_VALUE_ROWS;++row)if(recipes_fields[row].key==key)return recipes_fields[row].setting;
    return 0;
}
static int tone_value(struct recipe *r,int key,int units)
{
    unsigned int setting=(unsigned int)tone_setting(key);
    int whole=key==RECIPE_COLOR?units:units/2,fallback;
    if(key==RECIPE_COLOR?units< -4||units>4:units< -4||units>8)return 0;
    if(!setting)return 0;
    /* The numeric field is the only source: a file naming the extension too is ambiguous. */
    if(x70_stock_choice_snapshot_key(&r->stock_choices,setting)!=X70_MOD_VALUE_NONE)return 0;
    if(key==RECIPE_COLOR?(units>=-2&&units<=2):!(units&1)&&units<=4){r->values[key]=whole;return 1;}
    if(!tone_steps_recipe_set||!tone_steps_recipe_set(setting,units,&r->stock_choices,&fallback))return 0;
    r->values[key]=fallback;return 1;
}
static int tone_units(const struct recipe *r,int key)
{
    int units,setting=tone_setting(key);
    if(setting&&tone_steps_recipe_value&&tone_steps_recipe_value((unsigned int)setting,&r->stock_choices,&units))return units;
    return key==RECIPE_COLOR?r->values[key]:2*r->values[key];
}
static int parse(struct recipe *r,const char *text,int length,struct recipes_report *report)
{
    static settings_recipe_t v;static struct recipe candidate;int n,k,iso;static const int dr[]={1,2,3,0};
    if(!r||length<=0||length>=RECIPES_TEXT_SIZE)return -22;
    if(report)memset(report,0,sizeof *report);
    n=FM_RecipeUpgrade(text,length,document,sizeof document);
    if(n<0||FM_RecipeDocument_read(X70_SETTINGS_PROCESSOR, n?document:text,n?n:length,FM_RECIPE_KNOWN_FIELDS,&v)<0)goto invalid;
    /* X70 cannot express newer controls. HIGHLIGHT and SHADOW half steps and
     * past +2, and COLOR beyond 2, need the tone-steps mod; unsupported input is never rounded. */
    if(v.white_balance.mode>11||v.highlight>4||v.shadow>4||v.highlight< -2||v.shadow< -2||v.sharpness< -4||v.sharpness>2||v.noise_reduction< -4||v.noise_reduction>2)goto invalid;
    memset(&candidate,0,sizeof candidate);
    strcpy(candidate.name,v.name);strcpy(candidate.film,v.film_simulation);
    memcpy(&candidate.stock_choices,&v.stock_choices,sizeof candidate.stock_choices);
    if(x70_stock_choice_validate(&candidate.stock_choices,1)<0)goto invalid;
    if(!custom_values(&candidate,&v))goto invalid;
    candidate.protected=v.protected;
    iso=FM_RecipeIso_value(v.shooting.iso);
    candidate.values[RECIPE_DR]=dr[v.dynamic_range-1];candidate.values[RECIPE_WB]=v.white_balance.mode-1;
    candidate.values[RECIPE_KELVIN]=v.white_balance.kelvin;candidate.values[RECIPE_RED]=v.white_balance.shift_red;candidate.values[RECIPE_BLUE]=v.white_balance.shift_blue;
    if(!tone_value(&candidate,RECIPE_HIGHLIGHT,x70_json_to_int(v.highlight*2.0)))goto invalid;if(!tone_value(&candidate,RECIPE_SHADOW,x70_json_to_int(v.shadow*2.0)))goto invalid;if(!tone_value(&candidate,RECIPE_COLOR,v.color))goto invalid;candidate.values[RECIPE_SHARPNESS]=v.sharpness;candidate.values[RECIPE_NR]=v.noise_reduction;candidate.values[RECIPE_ISO]=iso;candidate.values[RECIPE_EV]=v.shooting.exposure_compensation;
#define AUTO(n) candidate.values[RECIPE_AUTO##n##_BASE]=v.shooting.auto_iso.preset_##n.base;candidate.values[RECIPE_AUTO##n##_MAX]=v.shooting.auto_iso.preset_##n.maximum;candidate.values[RECIPE_AUTO##n##_SHUTTER]=v.shooting.auto_iso.preset_##n.min_shutter_denominator;
    AUTO(1) AUTO(2) AUTO(3)
#undef AUTO
    for(k=0;k<RECIPE_KEYS;k++){
        /* Older saves wrote zero when live ISO was unavailable. */
        if(k==RECIPE_ISO && !iso)continue;
        if(!recipes_value_valid(k,candidate.values[k]))goto invalid;
        FM_BITS_SET(candidate.present,k);
    }
    *r=candidate;return 0;
invalid:
    recipes_issue(report,0,RECIPE_BAD_VALUE,"JSON/schema or unsupported value");return -22;
}
struct recipe_output {const settings_recipe_t *value,*base;};
static int emit_recipe(struct x70_json_writer *writer,void *context)
{const struct recipe_output *output=context;return json_emit_settings_recipe(output->value,output->base,writer);}
/* Capturing a live profile can leave a field unavailable in this mode.
 * Keep the source value, or the schema default for a new recipe. */
static int captured(const struct recipe *r, int key)
{
    return FM_BITS_TEST(r->present, key) != 0;
}
static int format(const struct recipe *r,const char *source,const char *based_on,char *out,int capacity)
{
    static settings_recipe_t v,base;int code,envelope=0;
    if(!r||!out)return -22;
    json_defaults_settings_recipe(&v);
    settings_recipe_shooting_iso_t default_iso=v.shooting.iso;
    if(source&&source[0]){
        int n,length=(int)strlen(source);
        envelope=FM_RecipeDocument_check(source,length,&v);if(envelope<0)return envelope;
        n=FM_RecipeDocument_resolve(X70_SETTINGS_PROCESSOR, source,length);
        if(n<0||FM_RecipeDocument_decode(n,FM_RECIPE_KNOWN_FIELDS,&v))return -22;
        if(v.shooting.iso==SETTINGS_RECIPE_SHOOTING_ISO_UNSET)v.shooting.iso=default_iso;
    }
    if(based_on){
        /* A copy of a credited original names it; a copy of a copy keeps its
         * original. The owner who saved it is its remixer. */
        if(v.source_url[0]&&!v.based_on[0]){if(strlen(based_on)>=sizeof v.based_on)return -22;strcpy(v.based_on,based_on);}
        if(FM_ownerName()[0]){strcpy(v.remixed_by,FM_ownerName());strcpy(v.remixed_by_url,FM_ownerUrl());}
    }else if(!source||!source[0]){
        /* A file made on this camera is its owner's. */
        if(FM_ownerName()[0]){strcpy(v.author,FM_ownerName());strcpy(v.author_url,FM_ownerUrl());}
    }
    code=r->values[RECIPE_DR];
    strcpy(v.name,r->name);
    if(captured(r, RECIPE_FILM))strcpy(v.film_simulation,r->film);
    if(x70_stock_choice_validate(&r->stock_choices,1)<0)return -22;
    memcpy(&v.stock_choices,&r->stock_choices,sizeof r->stock_choices);
    /* The numeric fields carry these extensions. */
    x70_stock_choice_snapshot_forget(&v.stock_choices,(unsigned int)tone_setting(RECIPE_HIGHLIGHT),0);
    x70_stock_choice_snapshot_forget(&v.stock_choices,(unsigned int)tone_setting(RECIPE_SHADOW),0);
    x70_stock_choice_snapshot_forget(&v.stock_choices,(unsigned int)tone_setting(RECIPE_COLOR),0);
    if(captured(r, RECIPE_DR)) v.dynamic_range=code==1?1:code==2?2:code==3?3:4;
    if(captured(r, RECIPE_WB)) v.white_balance.mode=r->values[RECIPE_WB]+1;
    if(captured(r, RECIPE_KELVIN)) v.white_balance.kelvin=r->values[RECIPE_KELVIN];
    if(captured(r, RECIPE_RED)) v.white_balance.shift_red=r->values[RECIPE_RED];
    if(captured(r, RECIPE_BLUE)) v.white_balance.shift_blue=r->values[RECIPE_BLUE];
    if(captured(r, RECIPE_HIGHLIGHT)) v.highlight=x70_json_from_int(tone_units(r,RECIPE_HIGHLIGHT))*0.5;
    if(captured(r, RECIPE_SHADOW)) v.shadow=x70_json_from_int(tone_units(r,RECIPE_SHADOW))*0.5;
    if(captured(r, RECIPE_COLOR)) v.color=tone_units(r,RECIPE_COLOR);
    if(captured(r, RECIPE_SHARPNESS)) v.sharpness=r->values[RECIPE_SHARPNESS];
    if(captured(r, RECIPE_NR)) v.noise_reduction=r->values[RECIPE_NR];
    if(captured(r, RECIPE_ISO)) v.shooting.iso=FM_RecipeIso_choice(r->values[RECIPE_ISO]);
    if(captured(r, RECIPE_EV)) v.shooting.exposure_compensation=r->values[RECIPE_EV];
    /* A setting custom settings do not control keeps what the file says. */
    {
        unsigned int id,i;
        for(id=0;id<FM_CUSTOM_SETTINGS;++id){
            const struct fm_custom_setting_format *format=&fm_custom_setting_formats[id];
            if(!FM_CustomSetting_controlled(id)||!FM_CustomValues_has(&r->custom,id))continue;
            for(i=format->first;i<(unsigned int)format->first+format->count;++i){
                int stored=FM_CustomValues_get(&r->custom,i);
                if(!FM_CustomValue_valid(i,stored))return -22;
                fm_custom_value_write(&v,i,stored);
            }
        }
    }
    v.protected=r->protected?true:false;
#define AUTO_FIELD(n, member, key) \
    if(captured(r, RECIPE_AUTO##n##_##key)) v.shooting.auto_iso.preset_##n.member=r->values[RECIPE_AUTO##n##_##key];
#define AUTO(n) AUTO_FIELD(n, base, BASE) AUTO_FIELD(n, maximum, MAX) AUTO_FIELD(n, min_shutter_denominator, SHUTTER)
    AUTO(1) AUTO(2) AUTO(3)
#undef AUTO
#undef AUTO_FIELD
    if(!envelope)return json_write_settings_recipe(&v,out,capacity);
    {
        int n=FM_RecipeDocument_inherited(X70_SETTINGS_PROCESSOR, source,(int)strlen(source));
        struct recipe_output output={&v,&base};
        if(n<0||FM_RecipeDocument_decode(n,FM_RECIPE_KNOWN_FIELDS,&base))return -22;
        return x70_json_edit(source,X70_SETTINGS_PROCESSOR,emit_recipe,&output,out,capacity);
    }
}
/* Parse and capture share a bounded workspace; never borrow it concurrently. */
static volatile int codec_locked;
int recipes_parse(struct recipe *r,const char *text,int length,struct recipes_report *report)
{
    int result;if(!x70_json_lock(&codec_locked))return -16;
    result=parse(r,text,length,report);
    x70_json_unlock(&codec_locked);return result;
}
/* What the catalog lists of a file, without its values. */
int recipes_summary(const char *text,int length,struct FM_RecipeSummary *out)
{
    int result;if(!x70_json_lock(&codec_locked))return -16;
    result=FM_RecipeDocument_summary(X70_SETTINGS_PROCESSOR, text,length,out);
    x70_json_unlock(&codec_locked);return result;
}
int recipes_format(const struct recipe *r,char *out,int capacity)
{
    int result;if(!x70_json_lock(&codec_locked))return -16;
    result=format(r,0,0,out,capacity);x70_json_unlock(&codec_locked);return result;
}
/* The card job may reuse its input buffer for output. Keep one source copy
 * for the duration of the save, protected by the same codec lock. */
static int format_from(const struct recipe *r,const char *source,const char *based_on,char *out,int capacity)
{
    int result;
    if(!x70_json_lock(&codec_locked))return -16;
    if(!source||strlen(source)>=sizeof document){x70_json_unlock(&codec_locked);return -22;}
    strcpy(document,source);
    result=source[0]?FM_RecipeUpgrade(document,(int)strlen(document),document,sizeof document):0;
    if(result>=0)result=format(r,document,based_on,out,capacity);
    x70_json_unlock(&codec_locked);return result;
}
int recipes_format_file(const struct recipe *r,const char *source,char *out,int capacity)
{ return format_from(r,source,0,out,capacity); }
int recipes_format_copy(const struct recipe *r,const char *source,const char *original,char *out,int capacity)
{ return format_from(r,source,original,out,capacity); }
void recipes_remix_name(char *out,const char *name)
{
    static const char suffix[]=" REMIX";
    unsigned int n=(unsigned int)strlen(name),s=sizeof suffix-1;
    if(n>RECIPES_NAME_MAX)n=RECIPES_NAME_MAX;
    memcpy(out,name,n);out[n]=0;
    if(n>=s&&!strcmp(out+n-s,suffix))return;
    if(n>RECIPES_NAME_MAX-s)n=RECIPES_NAME_MAX-s;
    while(n&&out[n-1]==' ')--n;
    strcpy(out+n,suffix);
}
int recipes_rename_file(const char *source,const char *name,char *out,int capacity)
{
    char checked[RECIPES_NAME_MAX+1];
    if (!name || !FM_RecipeName_copy(checked,name,sizeof checked)) return -22;
    return FM_RecipeDocument_setName(X70_SETTINGS_PROCESSOR, source,checked,out,capacity);
}
int recipes_filename(const char *name,int serial,char out[13])
{
    int n=0,i=0;if(serial<0||serial>255)return -22;
    while(name[i]&&n<5){char c=name[i++];if(c>='a'&&c<='z')c-=32;if((c>='A'&&c<='Z')||(c>='0'&&c<='9'))out[n++]=c;}
    if(!n){strcpy(out,"RECIP");n=5;}out[n++]='0'+serial/100;out[n++]='0'+(serial/10)%10;out[n++]='0'+serial%10;strcpy(out+n,".JSN");return 0;
}
