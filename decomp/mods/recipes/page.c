/* The recipe field list shared by read-only rows and edited comparison. */
#include <string.h>
#include "api.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_resources.h"
#include "recipes.h"
#include "x70_mod_settings.h"
#include "x70_stock_choices.h"
#include "recipes_target.h"

/* Every stock caption resource opens with the row's icon glyph. Reading that
 * glyph needs overlay48, which is not resident when the boot-time menu build
 * calls recipes_recipe_rows, so the stock glyphs stay constants here. */
const struct recipes_field recipes_fields[RECIPES_VALUE_ROWS]={
    {RECIPE_ISO,RECIPES_UI_SETP_ISO,RECIPES_CAPTION_ISO,0xf03d,"ISO"},
    {RECIPE_DR,RECIPES_UI_SETP_DRANGE,RECIPES_CAPTION_DR,0xf064,"DYNAMIC RANGE"},
    {RECIPE_FILM,RECIPES_UI_SETP_FILM_SIM,RECIPES_CAPTION_FILM,0xf069,"FILM SIMULATION"},
    {RECIPE_WB,RECIPES_UI_SETP_WB,RECIPES_CAPTION_WB,0xf076,"WHITE BALANCE"},
    {RECIPE_RED,0,RECIPES_CAPTION_WB,0xf076,"WB SHIFT R"},
    {RECIPE_BLUE,0,RECIPES_CAPTION_WB,0xf076,"WB SHIFT B"},
    {RECIPE_COLOR,RECIPES_UI_SETP_STILLCOLOR,RECIPES_CAPTION_COLOR,0xf082,"COLOR"},
    {RECIPE_SHARPNESS,RECIPES_UI_SETP_SHARPNESS,RECIPES_CAPTION_SHARPNESS,0xf217,"SHARPNESS"},
    {RECIPE_HIGHLIGHT,RECIPES_UI_SETP_HIGHLIGHT,RECIPES_CAPTION_HIGHLIGHT,0xf230,"HIGHLIGHT TONE"},
    {RECIPE_SHADOW,RECIPES_UI_SETP_SHADOW,RECIPES_CAPTION_SHADOW,0xf231,"SHADOW TONE"},
    {RECIPE_NR,RECIPES_UI_SETP_NR,RECIPES_CAPTION_NR,0xf207,"NOISE REDUCTION"},
#define AUTO(n) \
    {RECIPE_AUTO##n##_BASE,0,RECIPES_CAPTION_ISO,0xf03d,"AUTO ISO " #n " BASE"}, \
    {RECIPE_AUTO##n##_MAX,0,RECIPES_CAPTION_ISO,0xf03d,"AUTO ISO " #n " MAX"}, \
    {RECIPE_AUTO##n##_SHUTTER,0,RECIPES_CAPTION_ISO,0xf03d,"AUTO ISO " #n " MIN. SHUTTER"}
    AUTO(1), AUTO(2), AUTO(3)
#undef AUTO
};
int recipes_carries_setting(unsigned int setting)
{
    unsigned int i;
    if(!setting)return 0;
    for(i=0;i<RECIPES_VALUE_ROWS;++i)if((unsigned int)recipes_fields[i].setting==setting)return 1;
    return 0;
}
static void row_keys(int key, uint32_t *set)
{
    fm_bits_set(set,(unsigned int)key);
    if(key==RECIPE_WB)fm_bits_set(set,RECIPE_KELVIN);
}
void recipes_field_keys(struct recipe_keys *out)
{
    int i;
    FM_BITS_ZERO(*out);
    for(i=0;i<RECIPES_VALUE_ROWS;++i)row_keys(recipes_fields[i].key,out->word);
}
void recipes_row_fields(int row, struct recipe_fields *out)
{
    FM_BITS_ZERO(*out);
    row_keys(row>=0&&row<RECIPES_VALUE_ROWS?recipes_fields[row].key:RECIPE_FILM,out->word);
}
static char *integer(char *out,int value,int sign)
{
    char digits[12]; int n=0;
    if (value<0) { *out++='-'; value=-value; } else if (sign && value>0) *out++='+';
    do { digits[n++]='0'+value%10; value/=10; } while (value);
    while (n) *out++=digits[--n]; *out=0; return out;
}
extern struct x70_menu_node *recipes_stock_roots[] __asm__("menu_tree_roots");
static unsigned int tree_resource(unsigned int tree,int setting,int choice)
{
    const struct x70_menu_node *root=recipes_stock_roots[tree];
    unsigned int i,j;
    if (!root || !root->children_18) return 0;
    for (i=0;i<32 && root->children_18[i].key!=X70_MENU_CHILD_END_KEY;i++) {
        const struct x70_menu_node *node=root->children_18[i].node;
        if (!node || node->id_8!=setting || !node->children_18) continue;
        for (j=0;j<64 && node->children_18[j].key!=X70_MENU_CHILD_END_KEY;j++)
            if (node->children_18[j].key==choice)
                return ui_menu_read_child_record_word(tree,setting,choice,0);
    }
    return 0;
}
unsigned int tone_steps_recipe_resource(unsigned int,unsigned int) __attribute__((weak));
static unsigned int value_resource(int setting,int choice)
{
    /* Custom-profile rows first; a named extension's row (NOISE REDUCTION's
     * NR OFF) lives in the SHOOTING MENU tree. The stock getter falls back to
     * option zero for absent choices: never display that unrelated value for
     * an unsupported recipe ISO or film. */
    unsigned int resource=tone_steps_recipe_resource?tone_steps_recipe_resource(setting,choice):0;
    if(resource)return resource;
    resource=tree_resource(RECIPES_CUSTOM_TREE,setting,choice);
    return resource ? resource : tree_resource(1,setting,choice);
}
static void stock_text(char *out,unsigned int resource)
{
    const unsigned short *text;
    if (resource>=0xff000000u) { out[0]=0; return; } /* bitmap, not UTF-16 */
    text=ov48b_resource_text(resource,0);
    int n=0,i;
    /* Native digit/sign glyphs have the private ASCII offset. Preserve a
     * graphic's resource instead of inventing text for DR/film/WB icons. */
    if (text) for (i=0;i<64 && text[i] && n<63;i++) {
        unsigned int c=text[i];
        if (c>=0xe120 && c<=0xe17e) c-=0xe100;
        if (c>=32 && c<=126) out[n++]=c;
    }
    out[n]=0;
}
void recipes_signed_text(char *out,int value)
{ integer(out,value,1); }

/* The NR row names whatever its SHOOTING MENU row names. A linked mod may
 * rename that stock row, so read the bound row instead of a fixed caption. */
extern struct x70_menu_node ui_shooting_menu_node;
static char nr_label_text[64];
static unsigned int shooting_nr_label_resource(void)
{
    struct x70_menu_node *root=&ui_shooting_menu_node;
    unsigned int i;
    if(!root->children_18||!root->records_1c)return 0;
    for(i=0;i<128&&root->children_18[i].key!=X70_MENU_CHILD_END_KEY;++i){
        const struct x70_menu_node *node=root->children_18[i].node;
        if(node&&node->id_8==RECIPES_UI_SETP_NR)return (unsigned int)root->records_1c[i].word[0];
    }
    return 0;
}
void recipes_recipe_row(const struct recipe *r,int i,struct recipes_page_row *row)
{
    {
        const struct recipes_field *f=&recipes_fields[i];
        int choice;
        memset(row,0,sizeof *row);
        row->label=f->label;row->label_resource=f->caption;row->icon_glyph=f->icon;
        row->action=-1;row->stock_setting=f->setting;
        if(f->key==RECIPE_NR){
            unsigned int resource=shooting_nr_label_resource();
            if(resource){
                const char *text=x70_resource_caption(resource,1);
                unsigned int n=0;
                row->label_resource=resource;
                while(text&&text[n]&&n+1<sizeof nr_label_text){nr_label_text[n]=text[n];++n;}
                nr_label_text[n]=0;
                if(nr_label_text[0])row->label=nr_label_text;
            }
        }
        if(f->key>=RECIPE_AUTO1_BASE){
            char *p=row->value;
            if(!r||!FM_BITS_TEST(r->present,f->key))strcpy(p,"--");
            else {
                if((f->key-RECIPE_AUTO1_BASE)%3==2){strcpy(p,"1/");p+=2;}
                integer(p,r->values[f->key],0);
            }
            return;
        }
        if (f->key==RECIPE_RED||f->key==RECIPE_BLUE) {
            int axis=f->key==RECIPE_BLUE;
            if(!r||!FM_BITS_TEST(r->present,f->key))strcpy(row->value,"--");
            else {
                char *p=row->value;
                *p++=axis?'B':'R';*p++=':';
                integer(p,r->values[f->key],1);
            }
            return;
        }
        choice=recipes_value_stock_key(r,f->key);
        if (r && choice>=0) {
            /* A named extension (NOISE REDUCTION's NR OFF) shows its own row. */
            unsigned int key=x70_stock_choice_snapshot_key(&r->stock_choices,f->setting);
            if (key!=X70_MOD_VALUE_NONE) choice=(int)key;
        }
        if (choice<0) strcpy(row->value,"--");
        else {
            row->value_resource=value_resource(f->setting,choice);
            if (row->value_resource) stock_text(row->value,row->value_resource);
            else strcpy(row->value,"--");
        }
        if (f->key==RECIPE_WB && r && r->values[RECIPE_WB]==10 && FM_BITS_TEST(r->present,RECIPE_KELVIN)) {
            char *p=integer(row->value,r->values[RECIPE_KELVIN],0);*p++='K';*p=0;
            row->value_resource=0;
        }
    }
}
int recipes_recipe_rows(const struct recipe *r,struct recipes_page_row *out,int capacity)
{
    int i;
    if (!out || capacity<RECIPES_VALUE_ROWS) return -2;
    for (i=0;i<RECIPES_VALUE_ROWS;i++) recipes_recipe_row(r,i,&out[i]);
    return RECIPES_VALUE_ROWS;
}
