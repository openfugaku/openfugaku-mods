/* EDIT/CHECK: choice popups over a saved recipe file, written in place.
 * The live settings, CURRENT included, are never read or written here. */
#include <string.h>
#include "x70mod.h"
#include "api.h"
#include "x70_menu.h"
#include "fm_films.h"
#include "film_sims.h"
#include "recipes.h"
#include "recipes_target.h"


/* One scratch recipe serves the open popup and the write payload; no struct
 * recipe on the 3,072-byte UI task stack. */
X70_SHARED static struct recipe candidate;
X70_SHARED static struct recipes_page_row shown;
X70_SHARED static int cached_key=-1,cached_count,open_index=-1;
X70_SHARED static unsigned int cached_film_generation;
X70_SHARED static unsigned char cached_raw[RECIPES_EDIT_CHOICES];

static const unsigned short auto_maximums[RECIPES_AUTO_MAX_CHOICES]={400,800,1600,3200,6400};
/* An edited stock value replaces the recipe's snapshot entry for its setting,
 * a named extension (NR OFF) or a stock fallback alike: the file then holds
 * one value for the setting, the one that is applied. */
static void forget_choice(x70_stock_choice_snapshot *snapshot,int key)
{
    unsigned int i;
    for(i=0;i<RECIPES_VALUE_ROWS;++i)
        if(recipes_fields[i].key==key&&recipes_fields[i].setting)
            x70_stock_choice_snapshot_forget(snapshot,(unsigned int)recipes_fields[i].setting,0);
}
static const struct recipe *open_recipe(void)
{
    const struct recipe *r=open_index>=0?recipes_recipe(open_index):0;
    if(!r)open_index=-1;
    return r;
}
const struct recipe *recipes_edit_open(int index)
{
    const struct recipe *r=recipes_recipe(index);
    if(!r)return 0;
    open_index=index;cached_key=-1;
    return r;
}

/* The recipe film vocabulary is the shown catalog: candidates and usability
 * both derive from this list, so hidden films are absent, not greyed. */
static const char *shown_film_name(int n)
{ return n<(int)film_catalog_count()?recipes_film_name(film_catalog_id(n)):0; }
static int film_shown(const char *name)
{ int id=FM_Films_lookup(name);return id>=0&&film_catalog_index(id)>=0; }

/* Raw candidate n of a key in the recipe vocabulary: 1 written into r,
 * 0 past the end. WB lists its presets, then every Kelvin value. */
static int raw_candidate(int key,int n,struct recipe *r)
{
    int value;
    if(n<0)return 0;
    if(key==RECIPE_FILM){
        const char *name=shown_film_name(n);
        if(n>=(int)film_catalog_count())return 0;
        if(!name||strlen(name)>RECIPES_NAME_MAX){r->film[0]=0;return 1;}
        strcpy(r->film,name);FM_BITS_SET(r->present,key);return 1;
    }
    if(key==RECIPE_WB){
        if(n>=RECIPES_WB_CHOICES)return 0;
        if(n<9){r->values[key]=n;}
        else{r->values[key]=10;r->values[RECIPE_KELVIN]=recipes_kelvins[n-9];FM_BITS_SET(r->present,RECIPE_KELVIN);}
        FM_BITS_SET(r->present,key);return 1;
    }
    if(key==RECIPE_ISO){
        if(n>=RECIPES_ISO_CHOICES)return 0;
        value=n<3?-(n+1):recipes_isos[n-3];
    }else if(key==RECIPE_DR){
        if(n>=RECIPES_DR_CHOICES)return 0;value=n;
    }else if(key==RECIPE_RED||key==RECIPE_BLUE){
        if(n>=RECIPES_SHIFT_CHOICES)return 0;value=9-n;
    }else if(key>=RECIPE_HIGHLIGHT&&key<=RECIPE_NR){
        if(n>=RECIPES_TONE_CHOICES){
            unsigned int row;
            for(row=0;row<RECIPES_VALUE_ROWS;++row)if(recipes_fields[row].key==key)break;
            if(row==RECIPES_VALUE_ROWS || !tone_steps_recipe_choice ||
               !tone_steps_recipe_choice(recipes_fields[row].setting,n-RECIPES_TONE_CHOICES,&r->stock_choices,&value))return 0;
        }else value=2-n;
    }else if(key>=RECIPE_AUTO1_BASE&&key<=RECIPE_AUTO3_SHUTTER){
        int part=(key-RECIPE_AUTO1_BASE)%3;
        if(part==0){if(n>=RECIPES_AUTO_BASE_CHOICES)return 0;value=recipes_isos[n];}
        else if(part==1){if(n>=RECIPES_AUTO_MAX_CHOICES)return 0;value=auto_maximums[n];}
        else{if(n>=RECIPES_AUTO_SHUTTER_CHOICES)return 0;value=recipes_shutters[n];}
    }else return 0;
    r->values[key]=value;FM_BITS_SET(r->present,key);return 1;
}
static int usable(int key,const struct recipe *r)
{
    if(key==RECIPE_FILM)return r->film[0]&&film_shown(r->film)&&recipes_film_code(r)>=0;
    if(!recipes_value_valid(key,r->values[key]))return 0;
    if(key==RECIPE_WB&&r->values[key]==10&&!recipes_value_valid(RECIPE_KELVIN,r->values[RECIPE_KELVIN]))return 0;
    if(key==RECIPE_RED||key==RECIPE_BLUE)return 1;
    if(recipes_value_stock_key(r,key)<0)return 0;
    /* A choice must have a stock value to show: no "--" choices. */
    {
        unsigned int row;
        for(row=0;row<RECIPES_VALUE_ROWS&&recipes_fields[row].key!=key;++row);
        recipes_recipe_row(r,row,&shown);
        return shown.value_resource||(shown.value[0]&&strcmp(shown.value,"--"));
    }
}
/* Usable raw candidates of the last key asked, so a popup's draws do not
 * repeat the stock lookups. Film publication invalidates the cached catalog order. */
static void cache(int key,const struct recipe *base,struct recipe *out)
{
    int n;
    if(cached_key==key && (key!=RECIPE_FILM || cached_film_generation==film_users.generation))return;
    cached_film_generation=film_users.generation;
    cached_count=0;
    for(n=0;cached_count<RECIPES_EDIT_CHOICES;++n){
        *out=*base;
        if(!raw_candidate(key,n,out))break;
        if(n<5 || key<RECIPE_HIGHLIGHT || key>RECIPE_COLOR)forget_choice(&out->stock_choices,key);
        if(usable(key,out))cached_raw[cached_count++]=(unsigned char)n;
    }
    cached_key=key;
}
/* Choice index of key, applied to a copy of base. Returns the raw candidate
 * number, or -1 past the end. */
static int nth(int key,int index,const struct recipe *base,struct recipe *out)
{
    cache(key,base,out);
    if(index<0||index>=cached_count)return -1;
    *out=*base;raw_candidate(key,cached_raw[index],out);
    /* A chosen stock value replaces the setting's named extension. */
    if(cached_raw[index]<5 || key<RECIPE_HIGHLIGHT || key>RECIPE_COLOR)forget_choice(&out->stock_choices,key);
    return cached_raw[index];
}
/* A custom setting value: a candidate is its stored form from the schema's
 * minimum up, in the owner's one form for the setting's values. */
static int custom_key(int key){return key>=RECIPE_KEYS&&key<RECIPES_EDIT_KEYS;}
static int custom_count(int key)
{
    int count=FM_CustomValue_count((unsigned int)(key-RECIPE_KEYS));
    return count<RECIPES_EDIT_CHOICES?count:RECIPES_EDIT_CHOICES;
}
static int custom_candidate(int key,int index,const struct recipe *base,struct recipe *out)
{
    unsigned int value=(unsigned int)(key-RECIPE_KEYS),id=fm_custom_value_formats[value].setting,i;
    const struct fm_custom_setting_format *format=&fm_custom_setting_formats[id];
    const struct FM_CustomSetting *owner=FM_CustomSetting_owner(id);
    int values[FM_CUSTOM_SETTING_VALUES_MAX];
    if(index<0||index>=custom_count(key))return -1;
    *out=*base;
    if(FM_CustomValues_has(&base->custom,id)){
        for(i=0;i<format->count;++i)values[i]=FM_CustomValues_get(&base->custom,format->first+i);
    }else if(!FM_CustomSetting_current(id,values)){
        for(i=0;i<format->count;++i)values[i]=fm_custom_value_formats[format->first+i].initial;
    }
    values[value-format->first]=FM_CustomValue_option(value,index);
    if(owner&&owner->canonical)owner->canonical(values);
    for(i=0;i<format->count;++i)FM_CustomValues_set(&out->custom,format->first+i,values[i]);
    return index;
}
/* The adjustment column uses the same native keys as the camera actions.
 * The file still holds recipe vocabulary and named stock extensions. */
static unsigned int field_setting(int key)
{
    unsigned int i;
    for (i = 0; i < RECIPES_VALUE_ROWS; ++i)
        if (recipes_fields[i].key == key)
            return (unsigned int)recipes_fields[i].setting;
    return 0;
}

unsigned int recipes_edit_key(const struct recipe *r, int key)
{
    if (key == RECIPE_FILM) {
        const int film = FM_BITS_TEST(r->present,key) ? FM_Films_lookup(r->film) : -1;
        return film < 0 ? X70_MOD_VALUE_NONE : (unsigned int)film;
    }
    const unsigned int setting = field_setting(key);
    const unsigned int extension = setting ?
        x70_stock_choice_snapshot_key(&r->stock_choices, setting) : X70_MOD_VALUE_NONE;
    if (extension != X70_MOD_VALUE_NONE) return extension;
    const int choice = recipes_value_stock_key(r, key);
    return choice < 0 ? X70_MOD_VALUE_NONE : (unsigned int)choice;
}

int recipes_edit_choose_key(struct recipe *r, int key, unsigned int choice)
{
    if (key == RECIPE_FILM) {
        const char *name = recipes_film_name((int)choice);
        if (!name || strlen(name) > RECIPES_NAME_MAX) return 0;
        strcpy(r->film, name);
        FM_BITS_SET(r->present,key);
        return 1;
    }
    const unsigned int setting = field_setting(key);
    /* Explicit stock options replace any named extension the file held. */
    int i;
    for (i = 0; i < RECIPES_EDIT_CHOICES; ++i) {
        candidate = *r;
        forget_choice(&candidate.stock_choices, key);
        if (!raw_candidate(key, i, &candidate)) break;
        if (recipes_edit_key(&candidate, key) != choice || !usable(key, &candidate)) continue;
        if (key == RECIPE_WB && candidate.values[RECIPE_WB] == 10 &&
            FM_BITS_TEST(r->present,RECIPE_KELVIN))
            candidate.values[RECIPE_KELVIN] = r->values[RECIPE_KELVIN];
        *r = candidate;
        return 1;
    }
    /* An extension whose persistent profile value is its option key, such
     * as NR OFF, needs the named choice and a stock fallback. */
    candidate = *r;
    forget_choice(&candidate.stock_choices, key);
    if (setting && x70_stock_choice_snapshot_add_profile_value(&candidate.stock_choices, setting, choice) == 1) {
        if (!FM_BITS_TEST(candidate.present,key)) candidate.values[key] = 0;
        FM_BITS_SET(candidate.present,key);
        *r = candidate;
        return 1;
    }
    return 0;
}

int recipes_edit_store_custom(struct recipe *r, unsigned int value, unsigned int position)
{
    if (custom_candidate(RECIPES_EDIT_CUSTOM(value), position, r, &candidate) < 0) return 0;
    *r = candidate;
    return 1;
}

int recipes_edit_count(int key)
{
    const struct recipe *base=open_recipe();
    if(!base)return 0;
    if(custom_key(key))return custom_count(key);
    cache(key,base,&candidate);
    return cached_count;
}
const struct recipe *recipes_edit_candidate(int key,int index)
{
    const struct recipe *base=open_recipe();
    if(base&&custom_key(key))return custom_candidate(key,index,base,&candidate)>=0?&candidate:0;
    return base&&index>=0&&nth(key,index,base,&candidate)>=0?&candidate:0;
}
int recipes_edit_current(int key)
{
    const struct recipe *base=open_recipe();int index;
    if(base&&custom_key(key)){
        unsigned int value=(unsigned int)(key-RECIPE_KEYS);
        if(!FM_CustomValues_has(&base->custom,fm_custom_value_formats[value].setting))return -1;
        index=FM_CustomValue_position(value,FM_CustomValues_get(&base->custom,value));
        return index>=0&&index<custom_count(key)?index:-1;
    }
    if(!base||!FM_BITS_TEST(base->present,key))return -1;
    for(index=0;index<RECIPES_EDIT_CHOICES&&nth(key,index,base,&candidate)>=0;++index){
        if(key>=RECIPE_HIGHLIGHT && key<=RECIPE_COLOR){
            unsigned int row;
            for(row=0;row<RECIPES_VALUE_ROWS;++row)if(recipes_fields[row].key==key)break;
            if(row<RECIPES_VALUE_ROWS &&
               x70_stock_choice_snapshot_key(&candidate.stock_choices,recipes_fields[row].setting)!=
               x70_stock_choice_snapshot_key(&base->stock_choices,recipes_fields[row].setting))continue;
        }
        if(key==RECIPE_FILM?FM_RecipeName_equal(candidate.film,base->film):candidate.values[key]==recipes_applied_value(key,base->values[key])&&
           (key!=RECIPE_WB||base->values[key]!=10||candidate.values[RECIPE_KELVIN]==base->values[RECIPE_KELVIN]))return index;
    }
    return -1;
}

/* EDIT/CHECK: write one choice into the file itself. A file that is not
 * resident is requested and reports busy (-1); retry once it has loaded. */
int recipes_edit_value(int index,int key,int choice)
{
    const struct recipe *base;
    if(index<0||index>=recipes_status.count)return -4;
    base=recipes_recipe(index);
    if(!base){
        int rc=recipes_load(index);
        return rc<0?rc:-1;
    }
    if(base->protected)return -13;
    if(custom_key(key)?custom_candidate(key,choice,base,&candidate)<0:
       nth(key,choice,base,&candidate)<0)return -2;
    return recipes_write(index,&candidate);
}

/* Tests call the popup and write entries by symbol. */
X70_TOOL_ENTRY(recipes_edit_open);
X70_TOOL_ENTRY(recipes_edit_count);
X70_TOOL_ENTRY(recipes_edit_candidate);
X70_TOOL_ENTRY(recipes_edit_current);
X70_TOOL_ENTRY(recipes_edit_value);
