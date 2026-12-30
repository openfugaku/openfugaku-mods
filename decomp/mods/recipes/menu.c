/* Custom settings v3: EDIT/SAVE list, setting pages and Q/Fn recall.
 *
 * The stock SELECT CUSTOM SETTING row is hidden; EDIT/SAVE CUSTOM SETTING
 * opens the v3 root page. C1..C7 are the seven favorites, CURRENT is the
 * loaded file, and LIBRARY is every other file. All card I/O and CURRENT
 * state live in card.c, marks.c, preview.c and edit.c; this file owns the
 * rows, pages, labels and native input routing.
 */
#include "x70mod.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_work.h"
#include <string.h>
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "fm_menu_declarations.h"
#include "fm_menu_events.h"
#include "api.h"
#include "x70_menu.h"
#include "x70_screen_overlay.h"
#include "x70_text.h"
#include "native_state_target.h"
#include "x70_menu_walkthrough.h"
#include "x70_dialog.h"
#include "x70_settings.h"
#include "fm_cardio.h"
#include "fm_text_entry.h"
#include "x70_qfn_native.h"
#include "x70_bitmaps.h"
#include "x70_resources.h"
#include "x70_action_resources.h"
#include "recipes.h"
#include "fm_owner.h"
#include "film_sims.h"
#include "fm_films.h"
#include "film_sims.h"
#include "recipes_target.h"

/* Stock menu-row glyphs (FONT_ICON code points). */
#define RECIPES_ICON_SAVE 0xf137        /* SAVE DATA */
#define RECIPES_ICON_AUTO_SAVE 0xf242   /* SAVE DATA SET-UP */
#define RECIPES_ICON_NONE 0xf2b4        /* NONE */
#define RECIPES_ICON_FILM 0xf069        /* FILM SIMULATION */
#define RECIPES_ICON_COLOR 0xf082       /* COLOR */
#define RECIPES_ICON_MONOCHROME 0xf06d  /* MONOCHROMATIC COLOR */
#define RECIPES_ICON_ERASE 0xf0a6       /* ERASE */
#define RECIPES_ICON_SELECT 0xf191      /* SELECT CUSTOM SETTING */
#define RECIPES_ICON_FAVORITE 0xf112    /* star */
#define RECIPES_ICON_EDIT 0xf0cf        /* SCREEN SET-UP */
#define RECIPES_ICON_RESET 0xf0cd       /* RESET */
#define RECIPES_ICON_COMPARE 0xf134     /* AE BKT */
#define RECIPES_ICON_COPY 0xf1a1        /* LONG EXPOSURE NR */
#define RECIPES_ICON_PROTECT 0xf0b1     /* key */
extern const struct x70_bitmap_resource recipes_key_icon,recipes_dot_icon;

extern struct x70_menu_node ui_shooting_menu_node;
extern int recipes_edit_state;

X70_SHARED int recipes_menu_result,recipes_menu_load_requests,recipes_menu_parent_activations;
X70_SHARED int recipes_recall_value=7,recipes_recall_preview=7;
/* `waiting`: the page's request, or a choice in Q or Fn, which has no page for a dialog. */
enum { WAITING_PAGE = 1, WAITING_RECALL };
X70_SHARED static int observed_generation=-1,observed_busy=-1,waiting,pending_error;
X70_SHARED static int menu_setting_index=-1;
X70_SHARED static int menu_list_view,menu_list_offset,menu_list_count;
X70_SHARED static short menu_list_indices[RECIPES_FILES_MAX];
X70_SHARED static int menu_picker_action,menu_picker_index;
/* The destination is picked on recipes_edit_page, which a finished COPY or
 * MOVE leaves; a declared choice closes its own list. */
X70_SHARED static int menu_picker_page;
X70_SHARED static int menu_confirm_kind,menu_confirm_index,menu_confirm_slot;
static void confirmed(int ok);
/* A COPY or MOVE picker returns to the setting page once its file operation
 * succeeds. */
X70_SHARED static int menu_after_action;
X70_SHARED static char menu_text[RECIPES_NAME_MAX+16];

/* Root page rows. Headings are lib/menu heading items: stock's disabled
 * style and cursor skip. Favorites keep one row per Cn. */
enum {
    ROOT_CURRENT_HEADING, ROOT_CURRENT, ROOT_SAVE_NEW, ROOT_AUTO, ROOT_UNSELECT,
    ROOT_FAVORITES_HEADING, ROOT_FAVORITE_1, ROOT_FAVORITE_2, ROOT_FAVORITE_3,
    ROOT_FAVORITE_4, ROOT_FAVORITE_5, ROOT_FAVORITE_6, ROOT_FAVORITE_7,
    /* Consumer rows own 13..23 while a consumer presents the page. */
    ROOT_LIBRARY_HEADING=200, ROOT_MINE, ROOT_BY_NAME, ROOT_BY_FILM, ROOT_BY_AUTHOR, ROOT_ANY_COLOR,
    ROOT_ANY_MONO, ROOT_USES_CUSTOM, ROOT_HIDDEN, ROOT_ERASE_HIDDEN, ROOT_CONTROL, ROOT_OWNER, ROOT_COUNT
};
#define ROOT_FAVORITE_SLOT(key) ((key)-ROOT_FAVORITE_1+1)

/* Setting page rows. */
enum {
    SETTING_AUTHOR, SETTING_CHOOSER, SETTING_ACTION_0, SETTING_ACTION_1, SETTING_ACTION_2, SETTING_ACTION_3,
    SETTING_SELECT, SETTING_MOVE_A, SETTING_MOVE_B, SETTING_GAP_CONTENTS, SETTING_EDIT,
    SETTING_SAVE_CHANGES, SETTING_RESET_CHANGES, SETTING_SAVE_FROM,
    SETTING_COPY, SETTING_GAP_FILE, SETTING_PROTECT, SETTING_ERASE, SETTING_RENAME, SETTING_COUNT
};

enum { PICKER_SAVE_NEW, PICKER_COPY, PICKER_MOVE };
enum { CONFIRM_SAVE_NEW, CONFIRM_ERASE, CONFIRM_ERASE_HIDDEN, CONFIRM_COPY, CONFIRM_MOVE };

#define LIST_ROWS 16

static void page_event_common(void);
static int page_event(const struct x70_menu_item *,int);
static int page_input(const struct x70_menu_item *,unsigned int,unsigned int);
static int dialog_input(const struct x70_menu_item *,unsigned int,unsigned int);
/* menu_list_view: a recipes_view_count view, one group's files
 * (LIST_FILM_GROUP or LIST_AUTHOR_GROUP plus the group), a group list or
 * the hidden files. */
#define LIST_FILM_GROUP 0x100
#define LIST_AUTHOR_GROUP 0x200
#define LIST_FILMS 0x300
#define LIST_AUTHORS 0x301
#define LIST_HIDDEN 0x302
static int list_of_groups(void){return menu_list_view==LIST_FILMS||menu_list_view==LIST_AUTHORS;}
static int film_group_view(void){return menu_list_view>=LIST_FILM_GROUP&&menu_list_view<LIST_AUTHOR_GROUP;}
static int author_group_view(void){return menu_list_view>=LIST_AUTHOR_GROUP&&menu_list_view<LIST_FILMS;}
static void open_files(int view);
static void open_films(void);
static void open_authors(void);
static void open_films(void);
static int setting_index(void);
static const struct recipes_file *setting_file(void);
static const struct recipe *setting_recipe(void);
extern const struct x70_menu_item recipes_root,recipes_edit_save;
extern const struct x70_menu_item recipes_setting_page,recipes_files_page;
extern const struct x70_menu_item recipes_edit_page,recipes_setting_edit,recipes_setting_compare;

static char *text_copy(char *out,const char *text,unsigned int capacity)
{
    unsigned int n=0;
    if(!out||!capacity)return out;
    if(text)while(text[n]&&n+1<capacity){out[n]=text[n];++n;}
    out[n]=0;
    return out;
}
static char *text_append(char *out,const char *text,unsigned int capacity)
{
    unsigned int n=strlen(out),m=0;
    while(text&&text[m]&&n+1<capacity)out[n++]=text[m++];
    out[n]=0;
    return out;
}
static int valid_name(const char *text)
{
    char checked[RECIPES_NAME_MAX+1];
    return FM_RecipeName_copy(checked,text,RECIPES_NAME_MAX+1);
}
/* A setting saved while a file is CURRENT starts as that file's remix. */
static const char *new_name(void)
{
    static char name[RECIPES_NAME_MAX+1];
    const struct recipes_file *current=recipes_catalog_file(recipes_current());
    if(!current||!current->name[0])return "CUSTOM SETTING";
    recipes_remix_name(name,current->name);
    return name;
}
static const char *count_text(char *out,int count)
{
    char digits[8];int n=0;
    if(count<0)count=0;
    do{digits[n++]=(char)('0'+count%10);count/=10;}while(count&&n<8);
    while(n)*out++=digits[--n];
    *out=0;return out;
}
static const char *film_name(int film)
{
    const struct film_user *card=film<0?0:film_user_find((unsigned int)film);
    if(card&&card->name)return card->name;
    if(film<0)return "OTHER";
    return recipes_film_name(film);
}
static unsigned int film_icon(int film)
{
    unsigned int resource=film>=0?film_identity_icon(film):0;
    return resource?resource:film_identity_icon(0);
}
static int protected_file(int index)
{
    const struct recipes_file *file=recipes_catalog_file(index);
    return file&&file->protected;
}
static unsigned int key_value(const struct x70_menu_item *item)
{
    (void)item;
    return X70_RESOURCE_ID(recipes_key_icon);
}
static unsigned int dot_value(const struct x70_menu_item *item)
{
    (void)item;
    return X70_RESOURCE_ID(recipes_dot_icon);
}
static const char *refusal(int result)
{
    switch(result){
    case -1:return "PLEASE WAIT";
    case -3:return "NO CARD";
    case -5:return "FULL";
    case -13:return "PROTECTED";
    default:return "FILE ERROR";
    }
}
static void show_error(int result)
{
    pending_error=result;
    if(x70_dialog_message(refusal(result)))pending_error=0;
}
/* What the rows show changed: stock's menu and the menu tree read it again. */
static void menu_changed(void)
{
    x70_menu_redraw();
    FM_MenuChanged_emit();
}
static int request(int result)
{
    recipes_menu_result=result;
    if(!result)waiting=WAITING_PAGE;
    else menu_after_action=0;
    if(result< -1)show_error(result);
    menu_changed();
    return 1;
}
static void ascend(void)
{
    if(x70_menu_page_opener()){
        ui_send_event(9,0);
        ui_send_event(9|X70_MENU_KEY_RELEASE,0);
    }
}

/* ---- root page --------------------------------------------------------- */

static const struct recipes_file *current_file(void)
{
    int index=recipes_current();
    return index>=0?recipes_catalog_file(index):0;
}
static const char *current_label(const struct x70_menu_item *item)
{
    const struct recipes_file *file=current_file();
    (void)item;
    return file?file->name:"NONE";
}
static unsigned int current_icon(const struct x70_menu_item *item)
{
    const struct recipes_file *file=current_file();
    (void)item;
    return file?film_icon(file->film):RECIPES_ICON_NONE;
}
static int current_disabled(const struct x70_menu_item *item)
{
    (void)item;
    return recipes_current()<0;
}
/* The setting whose page opens next: 0, or -1 when there is none to open. */
static int open_setting(int index)
{
    menu_setting_index=index;
    if(index<0)return -1;
    if(recipes_request(index)<0){request(-4);return -1;}
    return 0;
}
static int current_activate(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    return open_setting(recipes_current())?1:-1;
}
static const char *auto_value(const struct x70_menu_item *item)
{
    (void)item;
    return recipes_auto_update?"ON":"OFF";
}
/* AUTO-UPDATE lives in the "recipes" settings section (card.c), which
 * recipes_set_auto_update saves; the marks section does not carry it. */
static void set_auto_update(int on)
{
    (void)recipes_set_auto_update(on);
    x70_menu_redraw();
}
static int auto_activate(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    set_auto_update(!recipes_auto_update);
    return 1;
}
static void unselect(void)
{
    recipes_unselect();
    menu_changed();
}
static int unselect_activate(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    unselect();
    return 1;
}
static int unselect_disabled(const struct x70_menu_item *item)
{
    (void)item;
    return recipes_current()<0;
}
static const char *favorite_label(const struct x70_menu_item *item)
{
    int index=recipes_slot_file(ROOT_FAVORITE_SLOT(item->key));
    const struct recipes_file *file=index>=0?recipes_catalog_file(index):0;
    const char *name=FM_Recipes_favoriteName(ROOT_FAVORITE_SLOT(item->key));
    return name?name:file?file->name:"CREATE NEW";
}
static unsigned int favorite_icon(const struct x70_menu_item *item)
{
    int slot=ROOT_FAVORITE_SLOT(item->key);
    return slot>=1&&slot<=7?X70_MENU_BITMAP(RECIPES_BITMAP_PIN_C1+slot-1):0;
}
static const char *favorite_value(const struct x70_menu_item *item)
{
    int index=recipes_slot_file(ROOT_FAVORITE_SLOT(item->key));
    return index>=0&&index==recipes_current()?"CURRENT":"";
}
static void new_named(const char *text)
{
    if(text)request(recipes_create(text,0,menu_confirm_slot));
}
/* CREATE NEW: current settings into this empty slot, after a name. */
static void create_in_slot(int slot)
{
    menu_confirm_slot=slot;
    FM_TextEntry_open(&(struct FM_TextEntryRequest){.title="NEW CUSTOM SETTING",.initial=new_name(),.maximum=RECIPES_NAME_MAX,.validate=valid_name,.done=new_named});
}
static int favorite_activate(const struct x70_menu_item *item,int event)
{
    int slot=ROOT_FAVORITE_SLOT(item->key);
    int index=recipes_slot_file(slot);
    (void)event;
    if(index>=0)return open_setting(index)?1:-1;
    create_in_slot(slot);
    return 1;
}
/* The library view a root row lists. */
static int root_view(int key)
{
    switch(key){
    case ROOT_MINE:return 4;
    case ROOT_ANY_COLOR:return 1;
    case ROOT_ANY_MONO:return 2;
    case ROOT_USES_CUSTOM:return 3;
    case ROOT_HIDDEN:return LIST_HIDDEN;
    default:return 0;
    }
}
static const char *count_value(const struct x70_menu_item *item)
{
    count_text(menu_text,recipes_view_count(root_view(item->key)));
    return menu_text;
}
static int open_files_activate(const struct x70_menu_item *item,int event)
{
    (void)event;
    open_files(root_view(item->key));
    return -1;
}
static int open_films_activate(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    open_films();
    return -1;
}
static int open_authors_activate(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    open_authors();
    return -1;
}
static int hidden_count(void)
{
    int i,count=0;
    for(i=0;i<recipes_catalog_count();++i)if(recipes_is_hidden(i))++count;
    return count;
}
static const char *hidden_count_value(const struct x70_menu_item *item)
{
    (void)item;
    count_text(menu_text,hidden_count());
    return menu_text;
}
static void erase_hidden(void)
{
    menu_confirm_kind=CONFIRM_ERASE_HIDDEN;
    menu_confirm_index=-1;menu_confirm_slot=0;
    x70_dialog_confirm2("CUSTOM SETTINGS","ERASE HIDDEN?",0,confirmed);
}
static int erase_hidden_activate(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    erase_hidden();
    return 1;
}
/* A consumer that opens the tree with a row of its own owns the root page:
 * its own rows replace these, and a chooser session brings the favorites and
 * library rows back for the pick. */
static int consumer_mode(void)
{
    const struct x70_menu_item *opener=x70_menu_page_opener();
    /* The menu shells present this page through a row of their own, so the
     * opener alone does not name a consumer. A consumer is the mod that
     * began a chooser session. */
    return recipes_chooser()!=0&&opener&&opener!=&recipes_edit_save&&opener->open_page==&recipes_root;
}
static int root_row(const struct x70_menu_item *item)
{
    if(!consumer_mode())return 1;
    if(!recipes_chooser())return 0;
    switch(item->key){
    case ROOT_CURRENT_HEADING:case ROOT_CURRENT:case ROOT_SAVE_NEW:
    case ROOT_AUTO:case ROOT_UNSELECT:case ROOT_CONTROL:case ROOT_OWNER:return 0;
    default:return 1;
    }
}
static const char *root_title(const struct x70_menu_item *item)
{
    const struct x70_menu_item *opener=x70_menu_page_opener();
    (void)item;
    return consumer_mode()&&opener?opener->label:"EDIT/SAVE CUSTOM SETTING";
}
static int root_initial_key(const struct x70_menu_item *item)
{
    (void)item;
    if(consumer_mode())return recipes_chooser()?ROOT_FAVORITES_HEADING:RECIPES_ROOT_CONSUMER_KEY;
    return ROOT_CURRENT;
}
static const struct x70_menu_page recipes_root_page={
    .title="EDIT/SAVE CUSTOM SETTING",.title_text=root_title,.initial_key=root_initial_key
};

/* One tree root, opened by the shooting menu row and by consumers that add a
 * chooser session. A stock-replacing row cannot be an open_page target, so
 * the page itself is the parentless declaration. */
X70_MENU_ITEM(recipes_root, PAGE)={.label="EDIT/SAVE CUSTOM SETTING",.page=&recipes_root_page,
    .input=page_input,.event=page_event};
X70_MENU_ITEM(recipes_edit_save, PAGE)={.parent=&ui_shooting_menu_node,.key=RECIPES_CUSTOM_SAVE_KEY,
    .label="EDIT/SAVE CUSTOM SETTING",.replace_stock=1,.open_page=&recipes_root,
    .icon_resource=RECIPES_CAPTION_SAVE,.tree_node=FM_MENU_recipes};
static int hidden_row(const struct x70_menu_item *item){(void)item;return 0;}
X70_MENU_ITEM(recipes_select_hidden, VALUE)={.parent=&ui_shooting_menu_node,.key=RECIPES_CUSTOM_CALL_KEY,
    .label="SELECT CUSTOM SETTING",.replace_stock=1,.visible=hidden_row};

X70_MENU_ITEM(recipes_root_current_heading, GROUP)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_CURRENT_HEADING,
    .label="CURRENT",.heading=1,.tree_node=FM_MENU_recipes__current};
X70_MENU_ITEM(recipes_root_current, PAGE)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_CURRENT,
    .label="NONE",.label_text=current_label,.icon_resource_fn=current_icon,
    .activate=current_activate,.disabled=current_disabled,.open_page=&recipes_setting_page};
/* What the next destination pick is for, and whether recipes_edit_page
 * shows it. */
static void pick_destination(int action,int index,int page)
{
    menu_picker_action=action;menu_picker_index=index;menu_picker_page=page;
}
static int save_new_activate(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    pick_destination(PICKER_SAVE_NEW,-1,1);
    return -1;
}
X70_MENU_ITEM(recipes_root_save_new, VALUE)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_SAVE_NEW,
    .label="SAVE CURRENT AS NEW",.icon_resource=RECIPES_ICON_SAVE,.activate=save_new_activate,
    .open_page=&recipes_edit_page,.tree_node=FM_MENU_recipes__current__recipes_save_new};
X70_MENU_ITEM(recipes_root_auto, VALUE)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_AUTO,
    .label="AUTO-UPDATE CURRENT",.value_text=auto_value,.icon_resource=RECIPES_ICON_AUTO_SAVE,
    .activate=auto_activate,.tree_node=FM_MENU_recipes__current__recipes_auto_update};
X70_MENU_ITEM(recipes_root_unselect, COMMAND)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_UNSELECT,
    .label="UNSELECT",.icon_resource=RECIPES_ICON_NONE,.activate=unselect_activate,
    .disabled=unselect_disabled,.tree_node=FM_MENU_recipes__current__recipes_unselect};
X70_MENU_ITEM(recipes_root_favorites_heading, GROUP)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_FAVORITES_HEADING,
    .label="FAVORITES",.heading=1,.tree_node=FM_MENU_recipes__favorites};
#define FAVORITE_ROW(slot) X70_MENU_ITEM(recipes_root_c##slot, PAGE)={.parent_item=&recipes_root,.visible=root_row, \
    .key=ROOT_FAVORITE_##slot,.label="CREATE NEW",.label_text=favorite_label,.value_text=favorite_value, \
    .icon_resource_fn=favorite_icon,.activate=favorite_activate,.open_page=&recipes_setting_page}
FAVORITE_ROW(1);FAVORITE_ROW(2);FAVORITE_ROW(3);FAVORITE_ROW(4);
FAVORITE_ROW(5);FAVORITE_ROW(6);FAVORITE_ROW(7);
#undef FAVORITE_ROW
X70_MENU_ITEM(recipes_root_library_heading, GROUP)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_LIBRARY_HEADING,
    .label="LIBRARY",.heading=1,.tree_node=FM_MENU_recipes__library};
X70_MENU_ITEM(recipes_root_mine, PAGE)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_MINE,
    .label="MY RECIPES",.value_text=count_value,
    .activate=open_files_activate,.open_page=&recipes_files_page,.tree_node=FM_MENU_recipes__library__mine};
X70_MENU_ITEM(recipes_root_by_name, PAGE)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_BY_NAME,
    .label="BY NAME",.value_text=count_value,.icon_resource=RECIPES_ICON_LIBRARY,
    .activate=open_files_activate,.open_page=&recipes_files_page,.tree_node=FM_MENU_recipes__library__by_name};
X70_MENU_ITEM(recipes_root_by_film, PAGE)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_BY_FILM,
    .label="BY FILM SIMULATION",.icon_resource=RECIPES_ICON_FILM,
    .activate=open_films_activate,.open_page=&recipes_files_page,.tree_node=FM_MENU_recipes__library__by_film};
X70_MENU_ITEM(recipes_root_by_author, PAGE)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_BY_AUTHOR,
    .label="BY AUTHOR",.activate=open_authors_activate,.open_page=&recipes_files_page,
    .tree_node=FM_MENU_recipes__library__by_author};
X70_MENU_ITEM(recipes_root_any_color, PAGE)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_ANY_COLOR,
    .label="ANY COLOR",.value_text=count_value,.icon_resource=RECIPES_ICON_COLOR,
    .activate=open_files_activate,.open_page=&recipes_files_page,.tree_node=FM_MENU_recipes__library__any_color};
X70_MENU_ITEM(recipes_root_any_mono, PAGE)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_ANY_MONO,
    .label="ANY MONOCHROME",.value_text=count_value,.icon_resource=RECIPES_ICON_MONOCHROME,
    .activate=open_files_activate,.open_page=&recipes_files_page,.tree_node=FM_MENU_recipes__library__any_mono};
X70_MENU_ITEM(recipes_root_uses_custom, PAGE)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_USES_CUSTOM,
    .label="USES CUSTOM FILM",.value_text=count_value,
    .activate=open_files_activate,.open_page=&recipes_files_page,.tree_node=FM_MENU_recipes__library__uses_custom};
X70_MENU_ITEM(recipes_root_hidden, PAGE)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_HIDDEN,
    .label="HIDDEN",.value_text=hidden_count_value,
    .activate=open_files_activate,.open_page=&recipes_files_page,.tree_node=FM_MENU_recipes__library__hidden};
X70_MENU_ITEM(recipes_root_erase_hidden, COMMAND)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_ERASE_HIDDEN,
    .label="ERASE HIDDEN",.icon_resource=RECIPES_ICON_ERASE,.activate=erase_hidden_activate,
    .tree_node=FM_MENU_recipes__library__recipes_erase_hidden};
/* SETTING CONTROL: for each setting a mod owns, whether custom settings
 * carry it (FROM CUSTOM SETTING) or never touch it (GLOBAL). The rows come
 * from lib/custom-settings; one shows when its mod is installed. */
static const struct x70_setting_choice control_choices[]={{"GLOBAL",1},{"FROM CUSTOM SETTING",0},{0,0}};
static int control_row(const struct x70_menu_item *item)
{
    return FM_CustomSetting_owner((unsigned int)item->key-1)!=0;
}
/* CURRENT's unsaved changes depend on what custom settings control. */
static void control_changed(int value)
{
    (void)value;
    recipes_status.generation++;
}
static const struct x70_menu_page control_page={.title="SETTING CONTROL"};
X70_MENU_ITEM(recipes_root_control, PAGE)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_CONTROL,
    .label="SETTING CONTROL",.page=&control_page,.icon_resource=RECIPES_ICON_SELECT,
    .tree_node=FM_MENU_recipes__control};
#define CONTROL_ROW(id,title) X70_MENU_ITEM(recipes_control_##id, VALUE)={.parent_item=&recipes_root_control, \
    .key=FM_CUSTOM_SETTING_ID_##id+1,.label=title,.visible=control_row, \
    .file=&FM_CustomSetting_controlSettings,.value=&FM_CustomSetting_global[FM_CUSTOM_SETTING_ID_##id], \
    .choices=control_choices,.changed=control_changed, \
    .tree_node=FM_MENU_recipes__control__recipes_control_##id};
FM_CUSTOM_SETTING_IDS(CONTROL_ROW)
#undef CONTROL_ROW
/* ENTER AUTHOR INFO: the name and URL new settings and remixes are signed
 * with (lib/owner). */
static void author_named(const char *text)
{
    if(text&&FM_setOwnerName(text)==0)x70_menu_refresh();
}
static void author_url_entered(const char *text)
{
    if(text&&FM_setOwnerUrl(text)==0)x70_menu_refresh();
}
static int author_name_activate(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    FM_TextEntry_open(&(struct FM_TextEntryRequest){.title="NAME",.initial=FM_ownerName(),.maximum=FM_OWNER_TEXT_MAX,.validate=FM_ownerTextValid,.done=author_named});
    return 1;
}
static int author_url_activate(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    FM_TextEntry_open(&(struct FM_TextEntryRequest){.title="URL",.initial=FM_ownerUrl(),.maximum=FM_OWNER_TEXT_MAX,.validate=FM_ownerTextValid,.done=author_url_entered});
    return 1;
}
static const char *author_name_value(const struct x70_menu_item *item)
{
    (void)item;
    return FM_ownerName();
}
static const char *author_url_value(const struct x70_menu_item *item)
{
    (void)item;
    return FM_ownerUrl();
}
static const struct x70_menu_page recipes_author_info_page_def={.title="ENTER AUTHOR INFO"};
X70_MENU_ITEM(recipes_author_info_page, PAGE)={.label="ENTER AUTHOR INFO",.page=&recipes_author_info_page_def,
    .input=page_input,.event=page_event};
X70_MENU_ITEM(recipes_author_info_name, COMMAND)={.parent_item=&recipes_author_info_page,.key=0,
    .label="NAME",.value_text=author_name_value,.activate=author_name_activate,
    .tree_node=FM_MENU_recipes__owner__recipes_author_name};
X70_MENU_ITEM(recipes_author_info_url, COMMAND)={.parent_item=&recipes_author_info_page,.key=1,
    .label="URL",.value_text=author_url_value,.activate=author_url_activate,
    .tree_node=FM_MENU_recipes__owner__recipes_author_url};
X70_MENU_ITEM(recipes_root_owner, PAGE)={.parent_item=&recipes_root,.visible=root_row,.key=ROOT_OWNER,
    .label="ENTER AUTHOR INFO",.value_text=author_name_value,.open_page=&recipes_author_info_page,
    .tree_node=FM_MENU_recipes__owner};

/* ---- library lists ----------------------------------------------------- */


static void build_list(int view)
{
    int i,count=0;
    menu_list_view=view;menu_list_offset=0;menu_list_count=0;
    if(view==LIST_HIDDEN){
        for(i=0;i<recipes_catalog_count()&&count<RECIPES_FILES_MAX;++i)
            if(recipes_is_hidden(i))menu_list_indices[count++]=(short)i;
    }else if(author_group_view()){
        int author,first,n;
        if(recipes_author_group(view-LIST_AUTHOR_GROUP,&author,&first,&n)==0){
            for(i=0;i<n&&count<RECIPES_FILES_MAX;++i){
                int index=recipes_author_group_member(first+i);
                if(index>=0)menu_list_indices[count++]=(short)index;
            }
        }
    }else if(film_group_view()){
        int film,first,n;
        if(recipes_film_group(view-LIST_FILM_GROUP,&film,&first,&n)==0){
            for(i=0;i<n&&count<RECIPES_FILES_MAX;++i){
                int index=recipes_film_group_member(first+i);
                if(index>=0)menu_list_indices[count++]=(short)index;
            }
        }
    }else{
        count=recipes_view_count(view);
        if(count>RECIPES_FILES_MAX)count=RECIPES_FILES_MAX;
        for(i=0;i<count;++i){
            int index=recipes_view_member(view,i);
            if(index>=0)menu_list_indices[i]=(short)index;
        }
    }
    menu_list_count=count;
}
static void open_files(int view)
{
    build_list(view);
}
static void open_groups(int view,int count)
{
    int i;
    menu_list_view=view;menu_list_offset=0;menu_list_count=0;
    if(count>RECIPES_FILES_MAX)count=RECIPES_FILES_MAX;
    for(i=0;i<count;++i)menu_list_indices[i]=(short)i;
    menu_list_count=count;
}
static void open_films(void){open_groups(LIST_FILMS,recipes_film_group_count());}
static void open_authors(void){open_groups(LIST_AUTHORS,recipes_author_group_count());}
static int list_more(void)
{
    return menu_list_offset+LIST_ROWS<menu_list_count;
}
#define LIST_NONE (-3)
static int list_index_at(int row)
{
    int position=menu_list_offset+row;
    if(row<0||row>=LIST_ROWS)return -1;
    /* An empty view shows one inactive NONE row: a stock page with no
     * visible rows does not open (X100T 1.11). */
    if(!menu_list_count)return row==0?LIST_NONE:-1;
    if(list_more()&&row==LIST_ROWS-1)return -2; /* MORE */
    return position<menu_list_count?menu_list_indices[position]:-1;
}
static const char *film_group_name(int group)
{
    int film,first,n;
    if(recipes_film_group(group,&film,&first,&n)<0)return "";
    return film_name(film);
}
static int film_group_size(int group)
{
    int film,first,n;
    return recipes_film_group(group,&film,&first,&n)==0?n:0;
}
static const char *author_group_name(int group)
{
    int author,first,n;
    if(recipes_author_group(group,&author,&first,&n)<0)return "";
    return author?recipes_author_name(author):"OTHER";
}
static int author_group_size(int group)
{
    int author,first,n;
    return recipes_author_group(group,&author,&first,&n)==0?n:0;
}
static int list_visible(const struct x70_menu_item *item)
{
    return list_index_at(item->key)!=-1;
}
static const char *list_label(const struct x70_menu_item *item)
{
    int index=list_index_at(item->key);
    const struct recipes_file *file;
    if(index==-2)return "MORE";
    if(index==LIST_NONE)return "NONE";
    if(index<0)return "";
    if(menu_list_view==LIST_FILMS)return film_group_name(index);
    if(menu_list_view==LIST_AUTHORS)return author_group_name(index);
    file=recipes_catalog_file(index);
    return file?file->name:"";
}
static const char *list_value(const struct x70_menu_item *item)
{
    int index=list_index_at(item->key),slot;
    if(index==-2)return "";
    if(index<0)return "";
    if(list_of_groups()){
        count_text(menu_text,menu_list_view==LIST_FILMS?film_group_size(index):author_group_size(index));
        return menu_text;
    }
    if(recipes_is_hidden(index))return "HIDDEN";
    slot=recipes_slot(index);
    if(slot){menu_text[0]='C';menu_text[1]=(char)('0'+slot);menu_text[2]=0;return menu_text;}
    return "";
}
static unsigned int list_icon(const struct x70_menu_item *item)
{
    int index=list_index_at(item->key);
    const struct recipes_file *file;
    if(index<0)return 0;
    if(menu_list_view==LIST_FILMS){
        int film,first,n;
        if(recipes_film_group(index,&film,&first,&n)<0)return 0;
        return film_icon(film);
    }
    if(menu_list_view==LIST_AUTHORS)return 0;
    file=recipes_catalog_file(index);
    return file?film_icon(file->film):0;
}
static unsigned int list_value_resource(const struct x70_menu_item *item)
{
    int index=list_index_at(item->key);
    return !list_of_groups()&&index>=0&&protected_file(index)?key_value(item):0;
}
static int list_activate(const struct x70_menu_item *item,int event)
{
    int index=list_index_at(item->key);
    (void)event;
    if(index==-2){
        menu_list_offset+=LIST_ROWS-1;
        if(menu_list_offset>menu_list_count-1)menu_list_offset=menu_list_count>0?menu_list_count-1:0;
        x70_menu_refresh();
        return 1;
    }
    if(index<0)return 1;
    if(list_of_groups()){
        open_files((menu_list_view==LIST_FILMS?LIST_FILM_GROUP:LIST_AUTHOR_GROUP)+index);
        x70_menu_refresh();
        return 1;
    }
    menu_setting_index=index;
    if(recipes_request(index)<0)return request(-4);
    return -1;
}
static int list_initial_key(const struct x70_menu_item *item)
{
    (void)item;
    return 0;
}
static const char *list_title(const struct x70_menu_item *item)
{
    (void)item;
    if(menu_list_view==LIST_FILMS)return "BY FILM SIMULATION";
    if(menu_list_view==LIST_AUTHORS)return "BY AUTHOR";
    if(author_group_view())return author_group_name(menu_list_view-LIST_AUTHOR_GROUP);
    if(menu_list_view==0)return "BY NAME";
    if(menu_list_view==1)return "ANY COLOR";
    if(menu_list_view==2)return "ANY MONOCHROME";
    if(menu_list_view==3)return "USES CUSTOM FILM";
    if(menu_list_view==4)return "MY RECIPES";
    if(menu_list_view==LIST_HIDDEN)return "HIDDEN";
    if(film_group_view()){
        int film,first,n;
        if(recipes_film_group(menu_list_view-LIST_FILM_GROUP,&film,&first,&n)==0)
            return film_name(film);
    }
    return "LIBRARY";
}
static const struct x70_menu_page recipes_files_page_def={
    .title_text=list_title,.initial_key=list_initial_key
};
X70_MENU_ITEM(recipes_files_page, PAGE)={.label="LIBRARY",.page=&recipes_files_page_def,
    .input=page_input,.event=page_event};
#define LIST_ROW(n) X70_MENU_ITEM(recipes_list_row_##n, PAGE)={.parent_item=&recipes_files_page,.key=n, \
    .label="",.label_text=list_label,.value_text=list_value,.icon_resource_fn=list_icon, \
    .value_resource_fn=list_value_resource,.visible=list_visible,.activate=list_activate, \
    .open_page=&recipes_setting_page}
LIST_ROW(0);LIST_ROW(1);LIST_ROW(2);LIST_ROW(3);LIST_ROW(4);LIST_ROW(5);LIST_ROW(6);LIST_ROW(7);
LIST_ROW(8);LIST_ROW(9);LIST_ROW(10);LIST_ROW(11);LIST_ROW(12);LIST_ROW(13);LIST_ROW(14);LIST_ROW(15);
#undef LIST_ROW

/* ---- setting page ------------------------------------------------------ */

static int setting_index(void){return menu_setting_index;}
static const struct recipes_file *setting_file(void)
{
    int index=setting_index();
    return index>=0?recipes_catalog_file(index):0;
}
static const struct recipe *setting_recipe(void)
{
    int index=setting_index();
    return index>=0?recipes_recipe(index):0;
}
static const char *setting_title(const struct x70_menu_item *item)
{
    const struct recipes_file *file=setting_file();
    int slot=setting_index()>=0?recipes_slot(setting_index()):0;
    char *out=menu_text;
    (void)item;
    if(!file)return "CUSTOM SETTING";
    if(slot){*out++='C';*out++=(char)('0'+slot);*out++=' ';}
    text_copy(out,file->name,sizeof menu_text-(unsigned int)(out-menu_text));
    return menu_text;
}
static int setting_initial_key(const struct x70_menu_item *item)
{
    (void)item;
    return recipes_chooser() ? SETTING_CHOOSER : SETTING_SELECT;
}

/* ---- Consumer rows and chooser sessions -------------------------------- */

X70_SHARED static const struct recipes_page_action *page_actions[RECIPES_PAGE_ACTIONS];
X70_SHARED static int page_action_count;
int recipes_page_action_register(const struct recipes_page_action *action)
{
    int i;
    if (!action || !action->label || (!action->activate && !action->tree_action && !action->tree_view)) return -22;
    for (i = 0; i < page_action_count; ++i)
        if (page_actions[i] == action) return 0;
    if (page_action_count == RECIPES_PAGE_ACTIONS) return -28;
    page_actions[page_action_count++] = action;
    return 1;
}
int recipes_page_action_count(void) { return page_action_count; }

X70_SHARED static const struct recipes_chooser *chooser;
int recipes_chooser_open(const struct recipes_chooser *session)
{
    if (!session || (!session->select && !session->remove)) return -22;
    if (chooser) return -16;
    chooser = session;
    return 0;
}
void recipes_chooser_close(void) { chooser = 0; }
const struct recipes_chooser *recipes_chooser(void) { return chooser; }
void recipes_menu_setting(int index) { menu_setting_index = index; }
int recipes_menu_setting_index(void) { return menu_setting_index; }

static int chooser_available(const struct x70_menu_item *item)
{
    (void)item;
    return chooser != 0;
}
static const char *chooser_label(const struct x70_menu_item *item)
{
    (void)item;
    return chooser ? (chooser->removing ? chooser->remove_label : chooser->select_label) : "";
}
static unsigned int chooser_icon(const struct x70_menu_item *item)
{
    (void)item;
    return chooser ? chooser->icon : 0;
}
X70_SHARED static void (*chooser_return_fn)(void);
static void chooser_return(void)
{
    void (*return_to)(void) = chooser_return_fn;
    chooser_return_fn = 0;
    if (return_to) return_to();
}
static void chooser_choose(void)
{
    const struct recipes_chooser *session = chooser;
    int index = setting_index();
    if (!session) return;
    if (session->removing) { if (session->remove) session->remove(); }
    else if (index >= 0 && session->select) session->select(index);
    chooser_return_fn = session->return_to;
    recipes_chooser_close();
    ascend();
    if (chooser_return_fn) (void)x70_menu_post(chooser_return);
}
static int chooser_activate(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    chooser_choose();
    return 1;
}
X70_MENU_ITEM(recipes_setting_chooser, COMMAND)={.parent_item=&recipes_setting_page,.key=SETTING_CHOOSER,
    .label="SELECT",.label_text=chooser_label,.icon_resource_fn=chooser_icon,
    .visible=chooser_available,.activate=chooser_activate};

/* Where a page action's row is: 0 hidden, 1 enabled, 2 disabled. */
static int page_action_place(int slot)
{
    const struct recipes_page_action *action =
        slot >= 0 && slot < page_action_count ? page_actions[slot] : 0;
    return action && action->available ? action->available() : 0;
}
/* The same for its hand-written row, which an action the tree alone lists
 * does not have. */
static int page_action_state(int key)
{
    int slot = key - SETTING_ACTION_0;
    return slot >= 0 && slot < page_action_count && page_actions[slot]->activate ?
        page_action_place(slot) : 0;
}
static const char *page_action_label(const struct x70_menu_item *item)
{
    int slot = item->key - SETTING_ACTION_0;
    return slot >= 0 && slot < page_action_count && page_actions[slot] ?
        page_actions[slot]->label : "";
}
static unsigned int page_action_icon(const struct x70_menu_item *item)
{
    int slot = item->key - SETTING_ACTION_0;
    return slot >= 0 && slot < page_action_count && page_actions[slot] ?
        page_actions[slot]->icon : 0;
}
static int page_action_available(const struct x70_menu_item *item)
{
    return page_action_state(item->key) != 0;
}
static int page_action_disabled(const struct x70_menu_item *item)
{
    return page_action_state(item->key) == 2;
}
static unsigned int page_action_value(const struct x70_menu_item *item)
{
    int slot = item->key - SETTING_ACTION_0;
    const struct recipes_page_action *action =
        slot >= 0 && slot < page_action_count ? page_actions[slot] : 0;
    return page_action_state(item->key) == 2 && action && action->value_resource ?
        action->value_resource() : 0;
}
static void page_action_run(int slot)
{
    if (page_action_place(slot) == 1 && page_actions[slot]->activate) page_actions[slot]->activate();
}
static int page_action_activate(const struct x70_menu_item *item,int event)
{
    (void)event;
    page_action_run(item->key - SETTING_ACTION_0);
    return 1;
}
#define ACTION_ROW(n) X70_MENU_ITEM(recipes_setting_action_##n, COMMAND)={ \
    .parent_item=&recipes_setting_page,.key=SETTING_ACTION_0+n,.label="ACTION", \
    .label_text=page_action_label,.icon_resource_fn=page_action_icon, \
    .visible=page_action_available,.disabled=page_action_disabled, \
    .value_resource_fn=page_action_value,.activate=page_action_activate}
ACTION_ROW(0); ACTION_ROW(1); ACTION_ROW(2); ACTION_ROW(3);

static const struct x70_menu_page recipes_setting_page_def={
    .title_text=setting_title,.initial_key=setting_initial_key
};
X70_MENU_ITEM(recipes_setting_page, PAGE)={.label="CUSTOM SETTING",.page=&recipes_setting_page_def,
    .input=page_input,.event=page_event};

static int setting_protected_action(const struct x70_menu_item *item)
{
    (void)item;
    return protected_file(setting_index());
}
static int setting_is_current(void)
{
    return setting_index()>=0&&recipes_current()==setting_index();
}
static int setting_has_changes(const struct x70_menu_item *item)
{
    (void)item;
    return setting_is_current()&&recipes_differences(setting_index(),0);
}
static int setting_not_current(const struct x70_menu_item *item)
{
    (void)item;
    return !setting_is_current();
}
static void setting_select(void)
{
    int result=recipes_select(setting_index());
    if(result<0){request(result);return;}
    /* BACK would cancel the review of CURRENT's unsaved changes. */
    if(recipes_leave_reviewing())return;
    if(!result)waiting=WAITING_PAGE;
    ascend();
}
static int setting_select_action(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    setting_select();
    return 1;
}
static int setting_place_a(void)
{
    int place=recipes_place(setting_index());
    return place==RECIPES_FAVORITE?RECIPES_LIBRARY:place==RECIPES_LIBRARY?RECIPES_FAVORITE:RECIPES_LIBRARY;
}
static int setting_place_b(void)
{
    int place=recipes_place(setting_index());
    return place==RECIPES_HIDDEN?RECIPES_FAVORITE:RECIPES_HIDDEN;
}
static const char *place_label(int place)
{
    return place==RECIPES_FAVORITE?"MOVE TO FAVORITES":place==RECIPES_HIDDEN?"MOVE TO HIDDEN":"MOVE TO LIBRARY";
}
unsigned int recipes_current_mark(unsigned int *icon)
{
    int current=recipes_current(),slot=current>=0?recipes_slot(current):0;
    *icon=current>=0&&(slot<1||slot>7)?RECIPES_ICON_LIBRARY:0;
    return slot>=1&&slot<=7?(unsigned int)slot:0;
}
static unsigned int place_icon(int place)
{
    return place==RECIPES_FAVORITE?RECIPES_ICON_FAVORITE:
        place==RECIPES_HIDDEN?x70_menu_item_bitmap(&recipes_root_hidden):RECIPES_ICON_LIBRARY;
}
static unsigned int setting_move_a_icon(const struct x70_menu_item *item)
{
    (void)item;
    return place_icon(setting_place_a());
}
static unsigned int setting_move_b_icon(const struct x70_menu_item *item)
{
    (void)item;
    return place_icon(setting_place_b());
}
static const char *setting_move_a_label(const struct x70_menu_item *item)
{
    (void)item;
    return place_label(setting_place_a());
}
static const char *setting_move_b_label(const struct x70_menu_item *item)
{
    (void)item;
    return place_label(setting_place_b());
}
/* Move the setting to `place`: 1 once asked for, or 0 when the favorite it
 * goes to is still to be picked. */
static int setting_move(int place)
{
    if(place==RECIPES_FAVORITE)return 0;
    request(recipes_move_to(setting_index(),place,0));
    return 1;
}
static int setting_move_a_action(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    if(setting_move(setting_place_a()))return 1;
    pick_destination(PICKER_MOVE,setting_index(),1);
    return -1; /* opens the picker through .open_page */
}
static int setting_move_b_action(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    if(setting_move(setting_place_b()))return 1;
    pick_destination(PICKER_MOVE,setting_index(),1);
    return -1;
}
static void setting_save_changes(void){request(recipes_save_changes());}
static void setting_reset_changes(void){request(recipes_reset_changes());}
static int setting_save_changes_action(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    setting_save_changes();
    return 1;
}
static int setting_reset_changes_action(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    setting_reset_changes();
    return 1;
}
static int setting_copy_action(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    pick_destination(PICKER_COPY,setting_index(),1);
    return -1;
}
static const char *protect_label(const struct x70_menu_item *item)
{
    (void)item;
    return protected_file(setting_index())?"UNPROTECT":"PROTECT";
}
static void setting_protect(void)
{
    request(recipes_set_protected(setting_index(),!protected_file(setting_index())));
}
static int protect_action(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    setting_protect();
    return 1;
}
static void setting_erase(void)
{
    menu_confirm_kind=CONFIRM_ERASE;menu_confirm_index=setting_index();menu_confirm_slot=0;
    x70_dialog_confirm2("CUSTOM SETTINGS","ERASE?",setting_file()?setting_file()->name:0,confirmed);
}
static int erase_action(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    setting_erase();
    return 1;
}
static void renamed(const char *text)
{
    if(text)request(recipes_rename(setting_index(),text));
}
static void setting_rename(void)
{
    FM_TextEntry_open(&(struct FM_TextEntryRequest){.title="EDIT CUSTOM NAME",.initial=setting_file()?setting_file()->name:"",.maximum=RECIPES_NAME_MAX,.validate=valid_name,.done=renamed});
}
static int rename_action(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    setting_rename();
    return 1;
}
static unsigned int setting_value(const struct x70_menu_item *item)
{
    if(!protected_file(setting_index()))return 0;
    switch(item->key){
    case SETTING_EDIT:case SETTING_SAVE_CHANGES:case SETTING_SAVE_FROM:
    case SETTING_ERASE:case SETTING_RENAME:return key_value(item);
    default:return 0;
    }
}
static int edit_open_activate(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    recipes_edit_open(setting_index());
    return -1;
}
/* The file's author, above the rows of a presenter that draws small section
 * headings (Focalized UI); stock-drawn menus do not show it. */
X70_SHARED static char setting_author_text[RECIPES_NAME_MAX+4];
static const char *setting_author_name(void)
{
    const struct recipes_file *file=setting_file();
    return file?recipes_author_name(file->author):"";
}
static int setting_author_visible(const struct x70_menu_item *item)
{
    (void)item;
    return x70_menu_page_presenting()&&setting_author_name()[0];
}
static const char *setting_author_label(const struct x70_menu_item *item)
{
    (void)item;
    strcpy(setting_author_text,"by ");
    text_copy(setting_author_text+3,setting_author_name(),sizeof setting_author_text-3);
    return setting_author_text;
}
X70_MENU_ITEM(recipes_setting_author, GROUP)={.parent_item=&recipes_setting_page,.key=SETTING_AUTHOR,
    .label="",.label_text=setting_author_label,.visible=setting_author_visible,.heading=1};
X70_MENU_ITEM(recipes_setting_select, COMMAND)={.parent_item=&recipes_setting_page,.key=SETTING_SELECT,
    .label="SELECT AS CURRENT",.icon_resource=RECIPES_ICON_SELECT,.activate=setting_select_action};
X70_MENU_ITEM(recipes_setting_move_a, PAGE)={.parent_item=&recipes_setting_page,.key=SETTING_MOVE_A,
    .label="MOVE TO LIBRARY",.label_text=setting_move_a_label,.icon_resource_fn=setting_move_a_icon,
    .activate=setting_move_a_action,.open_page=&recipes_edit_page};
X70_MENU_ITEM(recipes_setting_move_b, COMMAND)={.parent_item=&recipes_setting_page,.key=SETTING_MOVE_B,
    .label="MOVE TO HIDDEN",.label_text=setting_move_b_label,.icon_resource_fn=setting_move_b_icon,
    .activate=setting_move_b_action};
/* Blank heading rows split the page into place, contents and file actions. */
X70_MENU_ITEM(recipes_setting_gap_contents, GROUP)={.parent_item=&recipes_setting_page,.key=SETTING_GAP_CONTENTS,
    .label="",.heading=1};
X70_MENU_ITEM(recipes_setting_edit, PAGE)={.parent_item=&recipes_setting_page,.key=SETTING_EDIT,
    .label="EDIT/CHECK",.icon_resource=RECIPES_ICON_EDIT,.activate=edit_open_activate,.open_page=&recipes_edit_page,
    .disabled=setting_protected_action,.value_resource_fn=setting_value};
X70_MENU_ITEM(recipes_setting_save_changes, COMMAND)={.parent_item=&recipes_setting_page,.key=SETTING_SAVE_CHANGES,
    .label="SAVE THE CHANGES",.icon_resource=RECIPES_ICON_SAVE,.visible=setting_has_changes,
    .activate=setting_save_changes_action,.disabled=setting_protected_action,
    .value_resource_fn=setting_value};
X70_MENU_ITEM(recipes_setting_reset_changes, COMMAND)={.parent_item=&recipes_setting_page,.key=SETTING_RESET_CHANGES,
    .label="RESET THE CHANGES",.icon_resource=RECIPES_ICON_RESET,.visible=setting_has_changes,
    .activate=setting_reset_changes_action};
X70_MENU_ITEM(recipes_setting_compare, PAGE)={.parent_item=&recipes_setting_page,.key=SETTING_SAVE_FROM,
    .label="COMPARE WITH CURRENT",.icon_resource=RECIPES_ICON_COMPARE,.visible=setting_not_current,
    .open_page=&recipes_edit_page,.disabled=setting_protected_action,.value_resource_fn=setting_value};
X70_MENU_ITEM(recipes_setting_copy, PAGE)={.parent_item=&recipes_setting_page,.key=SETTING_COPY,
    .label="COPY",.icon_resource=RECIPES_ICON_COPY,.activate=setting_copy_action,
    .open_page=&recipes_edit_page};
X70_MENU_ITEM(recipes_setting_gap_file, GROUP)={.parent_item=&recipes_setting_page,.key=SETTING_GAP_FILE,
    .label="",.heading=1};
X70_MENU_ITEM(recipes_setting_protect, COMMAND)={.parent_item=&recipes_setting_page,.key=SETTING_PROTECT,
    .label="PROTECT",.label_text=protect_label,.icon_resource=RECIPES_ICON_PROTECT,
    .activate=protect_action};
X70_MENU_ITEM(recipes_setting_erase, COMMAND)={.parent_item=&recipes_setting_page,.key=SETTING_ERASE,
    .label="ERASE",.icon_resource=RECIPES_ICON_ERASE,.activate=erase_action,
    .disabled=setting_protected_action,.value_resource_fn=setting_value};
X70_MENU_ITEM(recipes_setting_rename, COMMAND)={.parent_item=&recipes_setting_page,.key=SETTING_RENAME,
    .label="EDIT CUSTOM NAME",.activate=rename_action,
    .disabled=setting_protected_action,.value_resource_fn=setting_value};

/* ---- EDIT/CHECK's value rows --------------------------------------------- */

static int value_key(const struct x70_menu_item *item)
{
    int row=(int)item->context;
    return row>=0&&row<RECIPES_VALUE_ROWS?recipes_fields[row].key:RECIPE_FILM;
}
static const struct recipe *value_recipe(void)
{
    return setting_recipe();
}
static void value_row_text(int row,char *out)
{
    const struct recipe *recipe=value_recipe();
    struct recipes_page_row page_row;
    if(!recipe){strcpy(out,"--");return;}
    recipes_recipe_row(recipe,row,&page_row);
    text_copy(out,page_row.value,64);
}
/* The row's setting name; HIGH ISO NR follows the shooting menu's label. */
static const char *edit_row_label(int row)
{
    struct recipes_page_row page_row;
    if(row<0||row>=RECIPES_VALUE_ROWS)return "";
    recipes_recipe_row(value_recipe(),row,&page_row);
    return page_row.label;
}
/* A value row's stock resource. A bitmap (DR100's badge, a film icon) draws
 * as stock draws it. A stock text caption is left to the row's value text,
 * the same characters, which lib/resources right-aligns to stock's value
 * column and fits beside the row's label. Drawn by stock, a long name
 * (ETERNA/CINEMA on the X-T10) ran past the panel's right edge. A caption
 * with no printable characters (an icon glyph alone) stays stock's. */
static unsigned int row_value_resource(const struct recipes_page_row *row)
{
    return row->value_resource>=0xff000000u||!row->value[0]?row->value_resource:0;
}
static unsigned int edit_choice_count(const struct x70_menu_item *item)
{
    int key=value_key(item),count=recipes_edit_count(key);
    unsigned int capacity=x70_menu_choice_capacity(item);
    return (unsigned int)count<capacity?(unsigned int)count:capacity;
}
static const char *edit_choice_label(const struct x70_menu_item *item,unsigned int index)
{
    static char choice_text[RECIPES_EDIT_CHOICES][24];
    int key=value_key(item),row;
    const struct recipe *candidate=recipes_edit_candidate(key,(int)index);
    struct recipes_page_row page_row;
    if(index>=RECIPES_EDIT_CHOICES)return "";
    if(!candidate)return "";
    row=0;
    while(row<RECIPES_VALUE_ROWS&&recipes_fields[row].key!=key)++row;
    if(row>=RECIPES_VALUE_ROWS)return "";
    if(key==RECIPE_RED||key==RECIPE_BLUE)recipes_signed_text(choice_text[index],candidate->values[key]);
    else{
        recipes_recipe_row(candidate,row,&page_row);
        text_copy(choice_text[index],page_row.value,sizeof choice_text[0]);
    }
    return choice_text[index];
}
/* A choice made while another SD card operation runs (-1) waits for it; each
 * row keeps its newest choice. A choice stays pending, and its row shows it,
 * until the write that saves it has finished. */
X70_SHARED static short edit_pending[RECIPES_EDIT_KEYS];  /* choice + 1; 0 for none */
X70_SHARED static int edit_pending_file;            /* file index + 1; 0 for none */
X70_SHARED static short edit_writing_key=-1,edit_writing_choice;
/* The position, in the row's list, of the choice the row shows: the pending one,
 * else the file's. Both menu styles open the list on it, and choosing the
 * entry a list opened on writes nothing. A position, not a stock option code or a
 * signed WB SHIFT: raw_candidate puts shift 9-n at position n. */
static int edit_position(int file,int key)
{
    if(edit_pending_file==file+1&&edit_pending[key])return edit_pending[key]-1;
    return recipes_edit_current(key);
}
static int edit_choice_current(const struct x70_menu_item *item)
{
    return value_recipe()?edit_position(setting_index(),value_key(item)):-1;
}
static void edit_flush(void)
{
    int key,result;
    if(!edit_pending_file||recipes_status.busy)return;
    if(edit_writing_key>=0){
        if(edit_pending[edit_writing_key]==edit_writing_choice)edit_pending[edit_writing_key]=0;
        edit_writing_key=-1;
    }
    for(key=0;key<RECIPES_EDIT_KEYS;++key){
        if(!edit_pending[key])continue;
        result=recipes_edit_value(edit_pending_file-1,key,edit_pending[key]-1);
        if(result==-1)return;
        if(result)edit_pending[key]=0;
        else{edit_writing_key=(short)key;edit_writing_choice=edit_pending[key];}
        request(result);
        return;
    }
    edit_pending_file=0;
}
static void edit_apply(int key,unsigned int index)
{
    /* The file already holds this choice: nothing to write. */
    if(!edit_pending[key]&&(int)index==recipes_edit_current(key))return;
    if(edit_pending_file!=setting_index()+1){
        memset(edit_pending,0,sizeof edit_pending);
        edit_writing_key=-1;
    }
    edit_pending_file=setting_index()+1;
    edit_pending[key]=(short)(index+1);
    edit_flush();
}
static void edit_choice_apply(const struct x70_menu_item *item,unsigned int index)
{
    edit_apply(value_key(item),index);
}
static unsigned int edit_choice_resource(const struct x70_menu_item *item,unsigned int index)
{
    int key=value_key(item),row;
    const struct recipe *candidate=recipes_edit_candidate(key,(int)index);
    struct recipes_page_row page_row;
    if(!candidate)return 0;
    row=0;
    while(row<RECIPES_VALUE_ROWS&&recipes_fields[row].key!=key)++row;
    if(row>=RECIPES_VALUE_ROWS)return 0;
    if(key==RECIPE_RED||key==RECIPE_BLUE)return 0;
    recipes_recipe_row(candidate,row,&page_row);
    return page_row.value_resource;
}
static const struct x70_menu_choices edit_choices={
    edit_choice_count,edit_choice_label,edit_choice_current,edit_choice_apply,0
};
/* COMPARE WITH CURRENT: SAVE ALL, then one row per setting. A red dot marks a
 * setting whose live value differs from the file. */
/* The fields value row `row` saves: its own, and the one stored with it. */
static int row_differs(int index,int row)
{
    struct recipe_fields changed,fields;
    recipes_row_fields(row,&fields);
    return recipes_differences(index,&changed)&&FM_BITS_INTERSECT(changed,fields);
}
static const char *value_text_of(int row)
{
    if(row<0||row>=RECIPES_VALUE_ROWS)return "--";
    value_row_text(row,menu_text);
    return menu_text;
}
static unsigned int value_resource_of(int row)
{
    struct recipes_page_row page_row;
    const struct recipe *recipe=value_recipe();
    if(row<0||row>=RECIPES_VALUE_ROWS||!recipe)return 0;
    recipes_recipe_row(recipe,row,&page_row);
    return row_value_resource(&page_row);
}
/* The live values of `fields` into the setting's file. */
static void compare_save(const struct recipe_fields *fields)
{
    request(recipes_save_from_current(setting_index(),fields));
}
/* The live value of value row `row` into the setting's file. */
static void compare_save_row(int row)
{
    struct recipe_fields fields;
    recipes_row_fields(row,&fields);
    compare_save(&fields);
}
static void compare_save_all(void)
{
    struct recipe_fields fields;
    if(recipes_differences(setting_index(),&fields))compare_save(&fields);
}

/* ---- COPY/MOVE destination picker -------------------------------------- */

/* Destination 0 is LIBRARY, then C1-C7. Pool rows past C7 read as empty
 * whenever no page has opened the pool. */
#define PICKER_ROWS 8
static int picker_slot(int slot){return slot>=0&&slot<PICKER_ROWS;}
static const char *picker_label(int slot)
{
    if(!picker_slot(slot))return "";
    if(slot==0)return "LIBRARY";
    menu_text[0]='C';menu_text[1]=(char)('0'+slot);menu_text[2]=0;
    return menu_text;
}
static const char *picker_value(int slot)
{
    int index;
    const struct recipes_file *file;
    if(slot<=0||!picker_slot(slot))return "";
    index=recipes_slot_file(slot);
    file=index>=0?recipes_catalog_file(index):0;
    return file?file->name:"";
}
static unsigned int picker_icon(int slot)
{
    if(!picker_slot(slot))return 0;
    return slot?X70_MENU_BITMAP(RECIPES_BITMAP_PIN_C1+slot-1):RECIPES_ICON_LIBRARY;
}
static void picker_choose(int slot)
{
    int index;
    if(menu_picker_action==PICKER_SAVE_NEW){
        menu_confirm_kind=CONFIRM_SAVE_NEW;
        menu_confirm_index=-1;
        menu_confirm_slot=slot;
        if(slot>0&&recipes_slot_file(slot)>=0){
            index=recipes_slot_file(slot);
            x70_dialog_confirm2("CUSTOM SETTINGS","REPLACE?",recipes_catalog_file(index)->name,confirmed);
        }else{
            FM_TextEntry_open(&(struct FM_TextEntryRequest){.title="NEW CUSTOM SETTING",.initial=new_name(),.maximum=RECIPES_NAME_MAX,.validate=valid_name,.done=new_named});
        }
        return;
    }
    if(menu_picker_action==PICKER_COPY){
        menu_confirm_kind=CONFIRM_COPY;menu_confirm_index=menu_picker_index;menu_confirm_slot=slot;
        if(slot>0&&recipes_slot_file(slot)>=0){
            index=recipes_slot_file(slot);
            x70_dialog_confirm2("CUSTOM SETTINGS","REPLACE?",recipes_catalog_file(index)->name,confirmed);
        }else{menu_after_action=menu_picker_page;request(recipes_copy_to(menu_picker_index,0,slot));}
        return;
    }
    if(menu_picker_action==PICKER_MOVE){
        menu_confirm_kind=CONFIRM_MOVE;menu_confirm_index=menu_picker_index;menu_confirm_slot=slot;
        if(slot>0&&recipes_slot_file(slot)>=0){
            index=recipes_slot_file(slot);
            x70_dialog_confirm2("CUSTOM SETTINGS","REPLACE?",recipes_catalog_file(index)->name,confirmed);
        }else{menu_after_action=menu_picker_page;request(recipes_move_to(menu_picker_index,RECIPES_FAVORITE,slot));}
        return;
    }
}

/* ---- one page for EDIT/CHECK, COMPARE WITH CURRENT and the destination --- */

/* A setting's EDIT/CHECK, its COMPARE WITH CURRENT and the destination of
 * COPY, MOVE or SAVE CURRENT AS NEW are never open together. They are one
 * page with one pool of rows, and the row that opened the page says which
 * it is. Pool row n is EDIT/CHECK's value row n; COMPARE WITH CURRENT's SAVE
 * ALL (0) or value row n-1; or destination n. */
#define POOL_ROWS (RECIPES_VALUE_ROWS+1)
_Static_assert(PICKER_ROWS<=POOL_ROWS,"the destinations fit the pool");
enum { POOL_EDIT, POOL_COMPARE, POOL_PICKER };
static int pool_mode(void)
{
    const struct x70_menu_item *opener=x70_menu_page_opener();
    return opener==&recipes_setting_edit?POOL_EDIT:opener==&recipes_setting_compare?POOL_COMPARE:POOL_PICKER;
}
static const char *pool_title(const struct x70_menu_item *item)
{
    (void)item;
    switch(pool_mode()){
    case POOL_EDIT:return "EDIT/CHECK";
    case POOL_COMPARE:return "COMPARE WITH CURRENT";
    default:
        return menu_picker_action==PICKER_SAVE_NEW?"SAVE CURRENT AS NEW":
            menu_picker_action==PICKER_MOVE?"MOVE TO":"COPY TO";
    }
}
static int pool_visible(const struct x70_menu_item *item)
{
    int n=item->key;
    switch(pool_mode()){
    case POOL_EDIT:return n<RECIPES_VALUE_ROWS;
    case POOL_COMPARE:return n?value_recipe()!=0:recipes_differences(setting_index(),0);
    default:return n<PICKER_ROWS&&!(n==0&&menu_picker_action==PICKER_MOVE);
    }
}
static const char *pool_label(const struct x70_menu_item *item)
{
    int n=item->key;
    switch(pool_mode()){
    case POOL_EDIT:return edit_row_label(n);
    case POOL_COMPARE:return n?recipes_fields[n-1].label:"SAVE ALL";
    default:return picker_label(n);
    }
}
static const char *pool_value(const struct x70_menu_item *item)
{
    int n=item->key;
    switch(pool_mode()){
    case POOL_EDIT:return value_text_of(n);
    case POOL_COMPARE:return n?value_text_of(n-1):"";
    default:return picker_value(n);
    }
}
static unsigned int pool_value_resource(const struct x70_menu_item *item)
{
    int n=item->key;
    switch(pool_mode()){
    case POOL_EDIT:return value_resource_of(n);
    case POOL_COMPARE:return n?value_resource_of(n-1):0;
    default:return 0;
    }
}
static unsigned int pool_icon(const struct x70_menu_item *item)
{
    int n=item->key;
    switch(pool_mode()){
    case POOL_EDIT:return 0;
    case POOL_COMPARE:
        if(!n)return RECIPES_ICON_SAVE;
        return row_differs(setting_index(),n-1)?dot_value(item):0;
    default:return picker_icon(n);
    }
}
static int pool_disabled(const struct x70_menu_item *item)
{
    return pool_mode()==POOL_EDIT&&setting_protected_action(item);
}
/* EDIT/CHECK's rows open their choices; the others act at once. */
static int pool_activate(const struct x70_menu_item *item,int event)
{
    int n=item->key;
    (void)event;
    switch(pool_mode()){
    case POOL_EDIT:return -1;
    case POOL_COMPARE:
        if(n)compare_save_row(n-1);
        else compare_save_all();
        return 1;
    default:picker_choose(n);return 1;
    }
}
/* The native cursor remembers the last row of any mode; open on a row the
 * current mode shows. */
static int pool_initial_key(const struct x70_menu_item *item)
{
    (void)item;
    switch(pool_mode()){
    case POOL_EDIT:return 0;
    case POOL_COMPARE:return recipes_differences(setting_index(),0)||!value_recipe()?0:1;
    default:return menu_picker_action==PICKER_MOVE?1:0;
    }
}
static const struct x70_menu_page recipes_edit_page_def={.title_text=pool_title,.initial_key=pool_initial_key};
X70_MENU_ITEM(recipes_edit_page, PAGE)={.label="EDIT/CHECK",.page=&recipes_edit_page_def,
    .input=page_input,.event=page_event};
#define POOL_ROW_FIELDS(n) .parent_item=&recipes_edit_page,.key=n,.context=n,.label="", \
    .label_text=pool_label,.value_text=pool_value,.value_resource_fn=pool_value_resource, \
    .icon_resource_fn=pool_icon,.visible=pool_visible,.disabled=pool_disabled,.activate=pool_activate
/* Each row reserves its field's most choices (recipes.h), in recipes_fields order. */
#define EDIT_ROW(n,capacity) X70_MENU_ITEM(recipes_edit_row_##n, VALUE)={POOL_ROW_FIELDS(n), \
    .dynamic_choices=&edit_choices,.choice_capacity=(capacity),.choice_resource_fn=edit_choice_resource}
EDIT_ROW(0,RECIPES_ISO_CHOICES);EDIT_ROW(1,RECIPES_DR_CHOICES);EDIT_ROW(2,RECIPES_FILM_CHOICES);
EDIT_ROW(3,RECIPES_WB_CHOICES);EDIT_ROW(4,RECIPES_SHIFT_CHOICES);EDIT_ROW(5,RECIPES_SHIFT_CHOICES);
EDIT_ROW(6,RECIPES_COLOR_CHOICES);EDIT_ROW(7,RECIPES_TONE_CHOICES);
EDIT_ROW(8,RECIPES_TONE_STEP_CHOICES);EDIT_ROW(9,RECIPES_TONE_STEP_CHOICES);EDIT_ROW(10,RECIPES_TONE_CHOICES);
#define AUTO_ROWS(base,max,shutter) EDIT_ROW(base,RECIPES_AUTO_BASE_CHOICES); \
    EDIT_ROW(max,RECIPES_AUTO_MAX_CHOICES);EDIT_ROW(shutter,RECIPES_AUTO_SHUTTER_CHOICES)
AUTO_ROWS(11,12,13);AUTO_ROWS(14,15,16);AUTO_ROWS(17,18,19);
#undef AUTO_ROWS
#undef EDIT_ROW
_Static_assert(RECIPES_VALUE_ROWS==20,"one pool row with choices per value row");
/* COMPARE WITH CURRENT's last value row has no EDIT/CHECK row under it. */
X70_MENU_ITEM(recipes_edit_row_20, COMMAND)={POOL_ROW_FIELDS(20)};
#undef POOL_ROW_FIELDS

/* ---- the menu tree ------------------------------------------------------ */

/* The handle of a computed row: what the row is in the high byte, and the
 * favorite, group or catalog file it is for in the low one. A row of a
 * setting's page, and of the pages under it, carries the setting's file. */
enum {
    ROW_CURRENT=1,ROW_FAVORITE,ROW_FILE,ROW_FILM_GROUP,ROW_AUTHOR_GROUP,ROW_EMPTY,
    ROW_AUTHOR,ROW_CHOOSE,ROW_ACTION,ROW_ACTION_LAST=ROW_ACTION+RECIPES_PAGE_ACTIONS-1,
    ROW_SELECT,ROW_MOVE_A,ROW_MOVE_B,ROW_EDIT,ROW_SAVE_CHANGES,ROW_RESET_CHANGES,ROW_COMPARE,
    ROW_COPY,ROW_PROTECT,ROW_ERASE,ROW_RENAME,
    ROW_EDIT_VALUE,ROW_EDIT_VALUE_LAST=ROW_EDIT_VALUE+RECIPES_VALUE_ROWS-1,
    ROW_SAVE_ALL,ROW_SAVE_VALUE,ROW_SAVE_VALUE_LAST=ROW_SAVE_VALUE+RECIPES_VALUE_ROWS-1,
    /* EDIT/CHECK's groups: each AUTO ISO set, and each custom setting of
     * more than one value; then each custom setting value. */
    ROW_EDIT_AUTO,ROW_EDIT_AUTO_LAST=ROW_EDIT_AUTO+2,
    ROW_EDIT_LOOK,ROW_EDIT_LOOK_LAST=ROW_EDIT_LOOK+FM_CUSTOM_SETTINGS-1,
    ROW_EDIT_CUSTOM,ROW_EDIT_CUSTOM_LAST=ROW_EDIT_CUSTOM+FM_CUSTOM_VALUES-1
};
_Static_assert(ROW_EDIT_CUSTOM_LAST<0x100,"a row's kind is its handle's high byte");
/* EDIT/CHECK lists the stock values, an AUTO ISO set's three values under
 * its heading, then each setting custom settings control: one value as a
 * row, more under the setting's heading. */
#define EDIT_STOCK_ROWS 11
static int edit_rows(void)
{
    unsigned int id;
    int count=EDIT_STOCK_ROWS+3;
    for(id=0;id<FM_CUSTOM_SETTINGS;++id)count+=FM_CustomSetting_controlled(id)!=0;
    return count;
}
static int edit_row_kind(int index)
{
    unsigned int id;
    if(index<EDIT_STOCK_ROWS)return ROW_EDIT_VALUE+index;
    if(index<EDIT_STOCK_ROWS+3)return ROW_EDIT_AUTO+index-EDIT_STOCK_ROWS;
    index-=EDIT_STOCK_ROWS+3;
    for(id=0;id<FM_CUSTOM_SETTINGS;++id){
        const struct fm_custom_setting_format *format=&fm_custom_setting_formats[id];
        if(!FM_CustomSetting_controlled(id)||index--)continue;
        return format->count>1?ROW_EDIT_LOOK+(int)id:ROW_EDIT_CUSTOM+format->first;
    }
    return 0;
}
/* The custom setting value `value` belongs to. */
static unsigned int custom_setting_of(unsigned int value)
{
    unsigned int id;
    for(id=0;id<FM_CUSTOM_SETTINGS;++id)
        if(value>=fm_custom_setting_formats[id].first&&
           value<(unsigned int)fm_custom_setting_formats[id].first+fm_custom_setting_formats[id].count)break;
    return id;
}
#define ROW(kind,value) ((uint32_t)(kind)<<8|(uint32_t)(value))
#define ROW_KIND(item) ((int)((item)>>8))
#define ROW_VALUE(item) ((int)((item)&0xffu))
/* The rows the root page computes, beside menu_list_view's lists. */
#define LIST_CURRENT 0x303
#define LIST_FAVORITES 0x304

static const unsigned char setting_rows[]={
    ROW_AUTHOR,ROW_CHOOSE,ROW_ACTION,ROW_ACTION+1,ROW_ACTION+2,ROW_ACTION+3,
    ROW_SELECT,ROW_MOVE_A,ROW_MOVE_B,ROW_EDIT,ROW_SAVE_CHANGES,ROW_RESET_CHANGES,ROW_COMPARE,
    ROW_COPY,ROW_PROTECT,ROW_ERASE,ROW_RENAME
};

/* Text for a node, from `at`: as much as fits, ending on a whole character. */
static void node_text(struct FM_Text *out,unsigned int at,const char *text)
{
    unsigned int n=0,room=sizeof out->utf8-at;
    while(text&&text[n]&&n+1<room)++n;
    if(text&&text[n])while(n&&((unsigned char)text[n]&0xc0u)==0x80u)--n;
    if(n)memcpy(out->utf8+at,text,n);
    out->utf8[at+n]=0;
}
/* A FONT_ICON glyph, or artwork: a bitmap or a stock resource. */
static void node_icon(struct FM_Icon *out,unsigned int resource)
{
    if(!resource)return;
    out->kind=resource>=0xf000u&&resource<=0xfaffu?FM_IconKind_GLYPH:FM_IconKind_ARTWORK;
    out->value=resource;
}
static void slot_text(struct FM_Text *out,int slot)
{
    out->utf8[0]='C';out->utf8[1]=(char)('0'+slot);out->utf8[2]=0;
}
/* The title of a page for setting `index`: `page`, then the favorite it is
 * in and its name ("EDIT/CHECK [C2] MIAMI Color"). */
static void page_title(struct FM_Text *out,int index,const char *page)
{
    const struct recipes_file *file=recipes_catalog_file(index);
    int slot=recipes_slot(index);
    unsigned int at=0;
    if(!file)return;
    if(page){node_text(out,0,page);at=(unsigned int)strlen(out->utf8);out->utf8[at++]=' ';}
    if(slot&&at+5<sizeof out->utf8){
        out->utf8[at++]='[';out->utf8[at++]='C';out->utf8[at++]=(char)('0'+slot);
        out->utf8[at++]=']';out->utf8[at++]=' ';
    }
    node_text(out,at,file->name);
}

/* The file whose page a row is, or -1. */
static int page_file(uint32_t page)
{
    switch(ROW_KIND(page)){
    case ROW_CURRENT:return recipes_current();
    case ROW_FAVORITE:return recipes_slot_file(ROW_VALUE(page));
    case ROW_FILE:return ROW_VALUE(page)<recipes_catalog_count()?ROW_VALUE(page):-1;
    default:return -1;
    }
}
static int list_count(int list)
{
    if(list==LIST_CURRENT)return 1;
    if(list==LIST_FAVORITES)return 7;
    if(list==LIST_FILMS)return recipes_film_group_count();
    if(list==LIST_AUTHORS)return recipes_author_group_count();
    if(list==LIST_HIDDEN)return hidden_count();
    return recipes_view_count(list);
}
static uint32_t list_item(int list,int position)
{
    int index;
    if(list==LIST_CURRENT)return ROW(ROW_CURRENT,0);
    if(list==LIST_FAVORITES)return ROW(ROW_FAVORITE,position+1);
    if(list==LIST_FILMS)return ROW(ROW_FILM_GROUP,position);
    if(list==LIST_AUTHORS)return ROW(ROW_AUTHOR_GROUP,position);
    if(list==LIST_HIDDEN){
        for(index=0;index<recipes_catalog_count();++index)
            if(recipes_is_hidden(index)&&!position--)return ROW(ROW_FILE,index);
        return 0;
    }
    index=recipes_view_member(list,position);
    return index>=0?ROW(ROW_FILE,index):0;
}
/* The rows under `parent`, or a declared page's own rows of `list`. A list
 * with nothing in it says so in one row: a page that lists nothing is not
 * shown at all. */
static int rows_count(int list,uint32_t parent)
{
    int key,first,count;
    if(!parent){
        count=list_count(list);
        return count>0?count:1;
    }
    switch(ROW_KIND(parent)){
    case ROW_FILM_GROUP:return recipes_film_group(ROW_VALUE(parent),&key,&first,&count)==0?count:0;
    case ROW_AUTHOR_GROUP:return recipes_author_group(ROW_VALUE(parent),&key,&first,&count)==0?count:0;
    case ROW_CURRENT:case ROW_FAVORITE:case ROW_FILE:return page_file(parent)>=0?(int)sizeof setting_rows:0;
    case ROW_EDIT:return edit_rows();
    case ROW_COMPARE:return RECIPES_VALUE_ROWS+1;
    default:
        if(ROW_KIND(parent)>=ROW_EDIT_AUTO&&ROW_KIND(parent)<=ROW_EDIT_AUTO_LAST)return 3;
        if(ROW_KIND(parent)>=ROW_EDIT_LOOK&&ROW_KIND(parent)<=ROW_EDIT_LOOK_LAST)
            return FM_CustomSetting_controlled((unsigned int)(ROW_KIND(parent)-ROW_EDIT_LOOK))?
                fm_custom_setting_formats[ROW_KIND(parent)-ROW_EDIT_LOOK].count:0;
        return 0;
    }
}
static uint32_t rows_item(int list,uint32_t parent,int index)
{
    int key,first,count,file;
    if(index<0)return 0;
    if(!parent)return list_count(list)>0?list_item(list,index):ROW(ROW_EMPTY,0);
    switch(ROW_KIND(parent)){
    case ROW_FILM_GROUP:
        if(recipes_film_group(ROW_VALUE(parent),&key,&first,&count)||index>=count)return 0;
        file=recipes_film_group_member(first+index);
        return file>=0?ROW(ROW_FILE,file):0;
    case ROW_AUTHOR_GROUP:
        if(recipes_author_group(ROW_VALUE(parent),&key,&first,&count)||index>=count)return 0;
        file=recipes_author_group_member(first+index);
        return file>=0?ROW(ROW_FILE,file):0;
    case ROW_CURRENT:case ROW_FAVORITE:case ROW_FILE:
        file=page_file(parent);
        if(file<0||index>=(int)sizeof setting_rows)return 0;
        /* The page is being shown: it is the setting other mods' rows ask
         * about, and its values are read from its file, once per visit. */
        if(!recipes_recipe(file))(void)(menu_setting_index!=file?recipes_request(file):recipes_load(file));
        menu_setting_index=file;
        return ROW(setting_rows[index],file);
    case ROW_EDIT:return index<edit_rows()?ROW(edit_row_kind(index),ROW_VALUE(parent)):0;
    case ROW_COMPARE:
        if(index>RECIPES_VALUE_ROWS)return 0;
        return index?ROW(ROW_SAVE_VALUE+index-1,ROW_VALUE(parent)):ROW(ROW_SAVE_ALL,ROW_VALUE(parent));
    default:
        if(ROW_KIND(parent)>=ROW_EDIT_AUTO&&ROW_KIND(parent)<=ROW_EDIT_AUTO_LAST)
            return index<3?ROW(ROW_EDIT_VALUE+EDIT_STOCK_ROWS+3*(ROW_KIND(parent)-ROW_EDIT_AUTO)+index,
                               ROW_VALUE(parent)):0;
        if(ROW_KIND(parent)>=ROW_EDIT_LOOK&&ROW_KIND(parent)<=ROW_EDIT_LOOK_LAST&&
           index<fm_custom_setting_formats[ROW_KIND(parent)-ROW_EDIT_LOOK].count)
            return ROW(ROW_EDIT_CUSTOM+fm_custom_setting_formats[ROW_KIND(parent)-ROW_EDIT_LOOK].first+index,
                       ROW_VALUE(parent));
        return 0;
    }
}
static int group_of(int index,int groups,int (*group)(int,int *,int *,int *),int (*member)(int))
{
    int at,key,first,count,i;
    for(at=0;at<groups;++at)
        if(group(at,&key,&first,&count)==0)
            for(i=0;i<count;++i)if(member(first+i)==index)return at;
    return 0;
}
/* The row a row is inside, or 0 for a declared page's own row. */
static uint32_t rows_parent(int list,uint32_t item)
{
    int kind=ROW_KIND(item),file=ROW_VALUE(item);
    if(kind==ROW_FILE){
        if(list==LIST_FILMS)
            return ROW(ROW_FILM_GROUP,group_of(file,recipes_film_group_count(),recipes_film_group,recipes_film_group_member));
        if(list==LIST_AUTHORS)
            return ROW(ROW_AUTHOR_GROUP,group_of(file,recipes_author_group_count(),recipes_author_group,recipes_author_group_member));
        return 0;
    }
    if(kind<ROW_AUTHOR)return 0;
    if(kind>=ROW_EDIT_CUSTOM){
        unsigned int id=custom_setting_of((unsigned int)(kind-ROW_EDIT_CUSTOM));
        return id<FM_CUSTOM_SETTINGS&&fm_custom_setting_formats[id].count>1?
            ROW(ROW_EDIT_LOOK+(int)id,file):ROW(ROW_EDIT,file);
    }
    if(kind>=ROW_EDIT_AUTO)return ROW(ROW_EDIT,file);
    if(kind>=ROW_SAVE_ALL)return ROW(ROW_COMPARE,file);
    if(kind>=ROW_EDIT_VALUE+EDIT_STOCK_ROWS)
        return ROW(ROW_EDIT_AUTO+(kind-ROW_EDIT_VALUE-EDIT_STOCK_ROWS)/3,file);
    if(kind>=ROW_EDIT_VALUE)return ROW(ROW_EDIT,file);
    if(list==LIST_CURRENT)return ROW(ROW_CURRENT,0);
    if(list==LIST_FAVORITES)return ROW(ROW_FAVORITE,recipes_slot(file));
    return ROW(ROW_FILE,file);
}
#define TREE_ROWS(name,list) \
    int Recipes_##name##Count(uint32_t parent){return rows_count(list,parent);} \
    uint32_t Recipes_##name##Item(uint32_t parent,int index){return rows_item(list,parent,index);} \
    uint32_t Recipes_##name##Parent(uint32_t item){return rows_parent(list,item);}
TREE_ROWS(current,LIST_CURRENT)
TREE_ROWS(favorites,LIST_FAVORITES)
TREE_ROWS(mine,4)
TREE_ROWS(byName,0)
TREE_ROWS(byFilm,LIST_FILMS)
TREE_ROWS(byAuthor,LIST_AUTHORS)
TREE_ROWS(anyColor,1)
TREE_ROWS(anyMono,2)
TREE_ROWS(usesCustom,3)
TREE_ROWS(hidden,LIST_HIDDEN)
#undef TREE_ROWS

/* A setting's own rows for another mod's page of it: the page's rows past
 * the author's, less the chooser's and the page actions'. */
#define SETTING_CONSUMER_ROWS (1+RECIPES_PAGE_ACTIONS)
uint32_t Recipes_settingPage(int index){return ROW(ROW_FILE,index);}
int Recipes_settingRowCount(uint32_t parent)
{
    int count=rows_count(0,parent);
    return ROW_KIND(parent)==ROW_FILE&&count?count-SETTING_CONSUMER_ROWS:count;
}
uint32_t Recipes_settingRowItem(uint32_t parent,int index)
{
    if(ROW_KIND(parent)==ROW_FILE&&index>0)index+=SETTING_CONSUMER_ROWS;
    return rows_item(0,parent,index);
}
uint32_t Recipes_settingRowParent(uint32_t item){return rows_parent(0,item);}
int Recipes_rowSetting(uint32_t item){return ROW_VALUE(item);}

/* A setting's row in a list, which is its page; an empty favorite makes a
 * new one, and CURRENT with nothing loaded opens nothing. */
static void file_node(uint32_t item,struct FM_MenuNode *out)
{
    int kind=ROW_KIND(item),slot=kind==ROW_FAVORITE?ROW_VALUE(item):0,index=page_file(item);
    const struct recipes_file *file=index>=0?recipes_catalog_file(index):0;
    out->kind=FM_MenuKind_PAGE;
    if(slot)node_icon(&out->icon,X70_MENU_BITMAP(RECIPES_BITMAP_PIN_C1+slot-1));
    if(!file){
        if(slot){
            out->kind=FM_MenuKind_COMMAND;
            out->action=FM_ACTION_recipes_create;
            node_text(&out->label,0,"CREATE NEW");
        }else{
            out->status=FM_MenuStatus_DISABLED;
            node_text(&out->label,0,"NONE");
            node_icon(&out->icon,RECIPES_ICON_NONE);
        }
        return;
    }
    node_text(&out->label,0,file->name);
    page_title(&out->title,index,0);
    if(slot){
        if(index==recipes_current())node_text(&out->value,0,"CURRENT");
        return;
    }
    node_icon(&out->icon,film_icon(file->film));
    if(kind!=ROW_FILE)return;
    if(recipes_is_hidden(index))node_text(&out->value,0,"HIDDEN");
    else if(recipes_slot(index))slot_text(&out->value,recipes_slot(index));
    else if(file->protected)out->value.resource=X70_RESOURCE_ID(recipes_key_icon);
}
static void group_node(uint32_t item,struct FM_MenuNode *out)
{
    int key=0,first,count=0,group=ROW_VALUE(item);
    out->kind=FM_MenuKind_PAGE;
    if(ROW_KIND(item)==ROW_FILM_GROUP){
        if(recipes_film_group(group,&key,&first,&count)==0)node_icon(&out->icon,film_icon(key));
        node_text(&out->label,0,film_group_name(group));
    }else{
        (void)recipes_author_group(group,&key,&first,&count);
        node_text(&out->label,0,author_group_name(group));
    }
    count_text(out->value.utf8,count);
}
/* A value as text. A graphic value (a DR, film or white balance icon) has
 * no text of its own: its resource's caption stands for it where the menu
 * shown has no artwork for the resource. */
static void value_text(struct FM_Text *out,const struct recipes_page_row *row)
{
    node_text(out,0,row->value);
    if(!out->utf8[0]&&row->value_resource)node_text(out,0,x70_resource_caption(row->value_resource,0));
}
/* A value of the setting's file, as EDIT/CHECK and COMPARE WITH CURRENT show it. */
static void value_node(int row,const struct recipe *recipe,struct FM_MenuNode *out)
{
    struct recipes_page_row page_row;
    recipes_recipe_row(recipe,row,&page_row);
    node_text(&out->label,0,page_row.label);
    if(!recipe){node_text(&out->value,0,"--");return;}
    value_text(&out->value,&page_row);
    out->value.resource=page_row.value_resource;
}
/* The row of custom setting value `value` in EDIT/CHECK: under its
 * setting's heading, the part of its name after the setting's ("SIZE"
 * under GRAIN EFFECT). */
static void custom_node(unsigned int value,int index,struct FM_MenuNode *out)
{
    const struct recipe *recipe=recipes_recipe(index);
    unsigned int id=custom_setting_of(value);
    const struct FM_CustomSetting *owner=id<FM_CUSTOM_SETTINGS?FM_CustomSetting_owner(id):0;
    const char *label,*title;
    unsigned int length;
    char number[FM_CUSTOM_RATIO_TEXT];
    if(!owner){out->status=FM_MenuStatus_HIDDEN;return;}
    label=owner->values[value-fm_custom_setting_formats[id].first].label;
    title=fm_custom_setting_formats[id].title;
    length=(unsigned int)strlen(title);
    if(fm_custom_setting_formats[id].count>1&&!strncmp(label,title,length)&&label[length]==' ')
        label+=length+1;
    node_text(&out->label,0,label);
    out->kind=FM_MenuKind_VALUE;
    out->action=FM_ACTION_recipes_edit_value;
    /* A choice waiting behind another SD card write shows already. */
    if(edit_pending_file==index+1&&edit_pending[RECIPES_EDIT_CUSTOM(value)]){
        const struct recipe *pending=recipes_edit_candidate(RECIPES_EDIT_CUSTOM(value),
            edit_pending[RECIPES_EDIT_CUSTOM(value)]-1);
        if(pending)recipe=pending;
    }
    if(!recipe||!FM_CustomValues_has(&recipe->custom,id)){node_text(&out->value,0,"--");return;}
    node_text(&out->value,0,recipes_custom_text(value,FM_CustomValues_get(&recipe->custom,value),number));
}
/* AUTO ISO n's values under its heading, as ISO AUTO SETTING names them. */
static const char *const auto_labels[3]={"DEFAULT SENSITIVITY","MAX. SENSITIVITY","MIN. SHUTTER SPEED"};
/* A row of a setting's page, or of a page under it. */
static void setting_node(int kind,int index,struct FM_MenuNode *out)
{
    const struct recipes_file *file=recipes_catalog_file(index);
    int is_current=index==recipes_current(),place,slot;
    unsigned int key_icon;
    out->kind=FM_MenuKind_COMMAND;
    if(!file){out->status=FM_MenuStatus_HIDDEN;return;}
    key_icon=file->protected?X70_RESOURCE_ID(recipes_key_icon):0;
    if(kind>=ROW_EDIT_CUSTOM){
        custom_node((unsigned int)(kind-ROW_EDIT_CUSTOM),index,out);
        return;
    }
    if(kind>=ROW_EDIT_LOOK){
        out->kind=FM_MenuKind_GROUP;
        node_text(&out->label,0,fm_custom_setting_formats[kind-ROW_EDIT_LOOK].title);
        return;
    }
    if(kind>=ROW_EDIT_AUTO){
        out->kind=FM_MenuKind_GROUP;
        node_text(&out->label,0,"AUTO ISO ");
        out->label.utf8[9]=(char)('1'+kind-ROW_EDIT_AUTO);
        out->label.utf8[10]=0;
        return;
    }
    if(kind>=ROW_SAVE_VALUE){
        value_node(kind-ROW_SAVE_VALUE,recipes_recipe(index),out);
        node_text(&out->label,0,recipes_fields[kind-ROW_SAVE_VALUE].label);
        out->action=FM_ACTION_recipes_save_value;
        if(row_differs(index,kind-ROW_SAVE_VALUE))
            node_icon(&out->icon,X70_RESOURCE_ID(recipes_dot_icon));
        return;
    }
    if(kind>=ROW_EDIT_VALUE&&kind<=ROW_EDIT_VALUE_LAST){
        const int key=recipes_fields[kind-ROW_EDIT_VALUE].key;
        const struct recipe *shown=0;
        /* A choice waiting behind another SD card write shows already. */
        if(edit_pending_file==index+1&&edit_pending[key])
            shown=recipes_edit_candidate(key,edit_pending[key]-1);
        value_node(kind-ROW_EDIT_VALUE,shown?shown:recipes_recipe(index),out);
        if(kind-ROW_EDIT_VALUE>=EDIT_STOCK_ROWS)
            node_text(&out->label,0,auto_labels[(kind-ROW_EDIT_VALUE-EDIT_STOCK_ROWS)%3]);
        out->kind=FM_MenuKind_VALUE;
        out->action=FM_ACTION_recipes_edit_value;
        return;
    }
    if(kind>=ROW_ACTION&&kind<=ROW_ACTION_LAST){
        slot=kind-ROW_ACTION;
        place=page_action_place(slot);
        if(!place){out->status=FM_MenuStatus_HIDDEN;return;}
        node_text(&out->label,0,page_actions[slot]->label);
        node_icon(&out->icon,page_actions[slot]->icon);
        if(place==2&&page_actions[slot]->value_resource)
            out->value.resource=page_actions[slot]->value_resource();
        if(page_actions[slot]->tree_view){
            out->kind=FM_MenuKind_PAGE;
            out->detail_view=page_actions[slot]->tree_view;
        }else if(page_actions[slot]->tree_action){
            out->kind=FM_MenuKind_VALUE;
            out->action=page_actions[slot]->tree_action;
        }else out->action=FM_ACTION_recipes_page_action;
        return;
    }
    switch(kind){
    case ROW_AUTHOR:
        /* A heading over the page. It has no rows of its own, so it is not a
         * group: a menu shows no group without rows. */
        out->kind=FM_MenuKind_INFO;
        out->heading=1;
        if(!file->author){out->status=FM_MenuStatus_HIDDEN;break;}
        node_text(&out->label,0,"by ");
        node_text(&out->label,3,recipes_author_name(file->author));
        break;
    case ROW_CHOOSE:
        if(!chooser){out->status=FM_MenuStatus_HIDDEN;break;}
        node_text(&out->label,0,chooser->removing?chooser->remove_label:chooser->select_label);
        node_icon(&out->icon,chooser->icon);
        out->action=FM_ACTION_recipes_choose;
        break;
    case ROW_SELECT:
        node_text(&out->label,0,"SELECT AS CURRENT");
        node_icon(&out->icon,RECIPES_ICON_SELECT);
        out->action=FM_ACTION_recipes_select;
        break;
    case ROW_MOVE_A:case ROW_MOVE_B:
        place=recipes_place(index);
        if(kind==ROW_MOVE_A)place=place==RECIPES_LIBRARY?RECIPES_FAVORITE:RECIPES_LIBRARY;
        else place=place==RECIPES_HIDDEN?RECIPES_FAVORITE:RECIPES_HIDDEN;
        node_text(&out->label,0,place_label(place));
        node_icon(&out->icon,place_icon(place));
        /* The favorite a setting moves to is picked from the row. */
        if(place==RECIPES_FAVORITE){
            out->kind=FM_MenuKind_VALUE;
            out->action=FM_ACTION_recipes_move_favorite;
        }else out->action=FM_ACTION_recipes_move;
        break;
    case ROW_EDIT:
        out->kind=FM_MenuKind_PAGE;
        node_text(&out->label,0,"EDIT/CHECK");
#ifdef FM_VIEW_MenuRecipeEditor
        out->detail_view=FM_VIEW_MenuRecipeEditor;
        node_text(&out->title,0,file->name);
#else
        page_title(&out->title,index,"EDIT/CHECK");
#endif
        node_icon(&out->icon,RECIPES_ICON_EDIT);
        out->value.resource=key_icon;
        if(file->protected)out->status=FM_MenuStatus_DISABLED;
        break;
    case ROW_SAVE_CHANGES:
        if(!is_current||!recipes_differences(index,0)){out->status=FM_MenuStatus_HIDDEN;break;}
        node_text(&out->label,0,"SAVE THE CHANGES");
        node_icon(&out->icon,RECIPES_ICON_SAVE);
        out->value.resource=key_icon;
        out->action=FM_ACTION_recipes_save_changes;
        break;
    case ROW_RESET_CHANGES:
        if(!is_current||!recipes_differences(index,0)){out->status=FM_MenuStatus_HIDDEN;break;}
        node_text(&out->label,0,"RESET THE CHANGES");
        node_icon(&out->icon,RECIPES_ICON_RESET);
        out->action=FM_ACTION_recipes_reset_changes;
        break;
    case ROW_COMPARE:
        out->kind=FM_MenuKind_PAGE;
        if(is_current){out->status=FM_MenuStatus_HIDDEN;break;}
        node_text(&out->label,0,"COMPARE WITH CURRENT");
        page_title(&out->title,index,"COMPARE WITH CURRENT");
        node_icon(&out->icon,RECIPES_ICON_COMPARE);
        out->value.resource=key_icon;
        if(file->protected)out->status=FM_MenuStatus_DISABLED;
        break;
    case ROW_COPY:
        out->kind=FM_MenuKind_VALUE;
        node_text(&out->label,0,"COPY");
        node_icon(&out->icon,RECIPES_ICON_COPY);
        out->action=FM_ACTION_recipes_copy;
        break;
    case ROW_PROTECT:
        node_text(&out->label,0,file->protected?"UNPROTECT":"PROTECT");
        node_icon(&out->icon,RECIPES_ICON_PROTECT);
        out->action=FM_ACTION_recipes_protect;
        break;
    case ROW_ERASE:
        node_text(&out->label,0,"ERASE");
        node_icon(&out->icon,RECIPES_ICON_ERASE);
        out->value.resource=key_icon;
        out->action=FM_ACTION_recipes_erase;
        break;
    case ROW_RENAME:
        node_text(&out->label,0,"EDIT CUSTOM NAME");
        out->value.resource=key_icon;
        out->action=FM_ACTION_recipes_rename;
        break;
    case ROW_SAVE_ALL:
        if(!recipes_differences(index,0)){out->status=FM_MenuStatus_HIDDEN;break;}
        node_text(&out->label,0,"SAVE ALL");
        node_icon(&out->icon,RECIPES_ICON_SAVE);
        out->action=FM_ACTION_recipes_save_all;
        break;
    default:
        out->status=FM_MenuStatus_HIDDEN;
        break;
    }
}
void Recipes_rowNode(uint32_t item,struct FM_MenuNode *out)
{
    int kind=ROW_KIND(item);
    out->status=FM_MenuStatus_ENABLED;
    if(kind==ROW_EMPTY){
        out->kind=FM_MenuKind_INFO;
        node_text(&out->label,0,"NONE");
        node_icon(&out->icon,RECIPES_ICON_NONE);
    }else if(kind==ROW_FILM_GROUP||kind==ROW_AUTHOR_GROUP)group_node(item,out);
    else if(kind<ROW_AUTHOR)file_node(item,out);
    else setting_node(kind,ROW_VALUE(item),out);
}

#ifdef FM_VIEW_MenuRecipeEditor
int Recipes_editStore(const struct FM_MenuNode *node, struct FM_RecipeEditorStore *out)
{
    if (FM_Id_number(node->id) < FM_ID_MOD_FIRST || FM_Id_number(node->id) > FM_ID_MOD_LAST ||
        ROW_KIND(FM_Id_item(node->id)) != ROW_EDIT) return 0;
    return recipes_edit_store_open(ROW_VALUE(FM_Id_item(node->id)), out) ? 1 : -1;
}
#endif

/* What each row does. An action under a setting's page is told the row it
 * is for, whose handle names the setting's file. */
static int use_setting(uint32_t item)
{
    menu_setting_index=ROW_VALUE(item);
    return menu_setting_index;
}
static int setting_writable(uint32_t item){return !protected_file(ROW_VALUE(item));}

/* A destination: LIBRARY, then C1..C7 with the setting each holds. Nothing
 * is held, so no destination is marked. */
static int destination_none(uint32_t item){(void)item;return -1;}
static int destination_count(uint32_t item){(void)item;return 8;}
static void destination_option(uint32_t item,int slot,struct FM_ActionOption *out)
{
    int index=slot?recipes_slot_file(slot):-1;
    const struct recipes_file *file=index>=0?recipes_catalog_file(index):0;
    (void)item;
    out->key=(uint32_t)slot;
    out->allowed=true;
    if(!slot){node_text(&out->caption,0,"LIBRARY");return;}
    slot_text(&out->caption,slot);
    if(file){node_text(&out->caption,2," ");node_text(&out->caption,3,file->name);}
}
static int favorite_count(uint32_t item){(void)item;return 7;}
static void favorite_option(uint32_t item,int index,struct FM_ActionOption *out)
{
    destination_option(item,index+1,out);
}
static enum FM_Result save_new_write(uint32_t item,int slot)
{
    (void)item;
    pick_destination(PICKER_SAVE_NEW,-1,0);
    picker_choose(slot);
    return FM_Result_DONE;
}
static enum FM_Result copy_write(uint32_t item,int slot)
{
    pick_destination(PICKER_COPY,use_setting(item),0);
    picker_choose(slot);
    return FM_Result_DONE;
}
static enum FM_Result move_favorite_write(uint32_t item,int slot)
{
    pick_destination(PICKER_MOVE,use_setting(item),0);
    picker_choose(slot);
    return FM_Result_DONE;
}
FM_ACTION(recipes_save_new, .label = "SAVE CURRENT AS NEW", .read = destination_none, .write = save_new_write,
          .count = destination_count, .option = destination_option, .option_limit = 8);
FM_ACTION(recipes_copy, .label = "COPY", .read = destination_none, .write = copy_write,
          .count = destination_count, .option = destination_option, .option_limit = 8);
FM_ACTION(recipes_move_favorite, .label = "MOVE TO FAVORITES", .read = destination_none, .write = move_favorite_write,
          .count = favorite_count, .option = favorite_option, .option_limit = 7);

static void auto_update_changed(uint32_t item,int value){(void)item;set_auto_update(value);}
static const struct FM_ActionChoiceDeclaration auto_update_choices[] = {{"OFF", 0}, {"ON", 1}};
FM_ACTION(recipes_auto_update, .label = "AUTO-UPDATE CURRENT", .value = &recipes_auto_update,
          FM_CHOICES(auto_update_choices), .changed = auto_update_changed, .kind = FM_ActionKind_TOGGLE);

static void unselect_run(uint32_t item){(void)item;unselect();}
static int unselect_enabled(uint32_t item){(void)item;return recipes_current()>=0;}
FM_ACTION(recipes_unselect, .label = "UNSELECT", .run = unselect_run, .enabled = unselect_enabled);
static void erase_hidden_run(uint32_t item){(void)item;erase_hidden();}
FM_ACTION(recipes_erase_hidden, .label = "ERASE HIDDEN", .run = erase_hidden_run);
static void create_run(uint32_t item){create_in_slot(ROW_VALUE(item));}
FM_ACTION(recipes_create, .label = "CREATE NEW", .run = create_run);

static void choose_run(uint32_t item){use_setting(item);chooser_choose();}
FM_ACTION(recipes_choose, .label = "SELECT", .run = choose_run);
static void page_action_item_run(uint32_t item){use_setting(item);page_action_run(ROW_KIND(item)-ROW_ACTION);}
static int page_action_enabled(uint32_t item){return page_action_place(ROW_KIND(item)-ROW_ACTION)==1;}
FM_ACTION(recipes_page_action, .label = "ACTION", .run = page_action_item_run, .enabled = page_action_enabled);
static void select_run(uint32_t item){use_setting(item);setting_select();}
FM_ACTION(recipes_select, .label = "SELECT AS CURRENT", .run = select_run);
static void move_run(uint32_t item)
{
    use_setting(item);
    (void)setting_move(ROW_KIND(item)==ROW_MOVE_A?setting_place_a():setting_place_b());
}
FM_ACTION(recipes_move, .label = "MOVE TO LIBRARY", .run = move_run);
static void save_changes_run(uint32_t item){use_setting(item);setting_save_changes();}
FM_ACTION(recipes_save_changes, .label = "SAVE THE CHANGES", .run = save_changes_run, .enabled = setting_writable);
static void reset_changes_run(uint32_t item){use_setting(item);setting_reset_changes();}
FM_ACTION(recipes_reset_changes, .label = "RESET THE CHANGES", .run = reset_changes_run);
static void protect_run(uint32_t item){use_setting(item);setting_protect();}
FM_ACTION(recipes_protect, .label = "PROTECT", .run = protect_run);
static void erase_run(uint32_t item){use_setting(item);setting_erase();}
FM_ACTION(recipes_erase, .label = "ERASE", .run = erase_run, .enabled = setting_writable);
static void rename_run(uint32_t item){use_setting(item);setting_rename();}
FM_ACTION(recipes_rename, .label = "EDIT CUSTOM NAME", .run = rename_run, .enabled = setting_writable);

/* EDIT/CHECK: a value's choices are the file's candidates for it. The
 * candidates are read again once a card operation has changed the file. */
X70_SHARED static int edit_file=-1,edit_generation;
static int edit_key(uint32_t item)
{
    int index=ROW_VALUE(item);
    if(edit_file!=index||edit_generation!=recipes_status.generation){
        edit_file=recipes_edit_open(index)?index:-1;
        edit_generation=recipes_status.generation;
    }
    if(ROW_KIND(item)>=ROW_EDIT_CUSTOM)return RECIPES_EDIT_CUSTOM(ROW_KIND(item)-ROW_EDIT_CUSTOM);
    return recipes_fields[ROW_KIND(item)-ROW_EDIT_VALUE].key;
}
static int edit_value_count(uint32_t item)
{
    int key=edit_key(item);
    return edit_file<0?0:recipes_edit_count(key);
}
static void edit_value_option(uint32_t item,int index,struct FM_ActionOption *out)
{
    int key=edit_key(item);
    const struct recipe *candidate=edit_file<0?0:recipes_edit_candidate(key,index);
    struct recipes_page_row page_row;
    out->key=(uint32_t)index;
    out->allowed=true;
    if(!candidate)return;
    if(key>=RECIPE_KEYS){
        char number[FM_CUSTOM_RATIO_TEXT];
        unsigned int value=(unsigned int)(key-RECIPE_KEYS);
        node_text(&out->caption,0,recipes_custom_text(value,FM_CustomValues_get(&candidate->custom,value),number));
        return;
    }
    if(key==RECIPE_RED||key==RECIPE_BLUE){recipes_signed_text(out->caption.utf8,candidate->values[key]);return;}
    recipes_recipe_row(candidate,ROW_KIND(item)-ROW_EDIT_VALUE,&page_row);
    value_text(&out->caption,&page_row);
    /* A stock bitmap is artwork; any other resource is the text already read. */
    if((page_row.value_resource&0xffff0000u)==0xff000000u){
        out->artwork.kind=FM_IconKind_ARTWORK;
        out->artwork.value=page_row.value_resource;
    }
}
static int edit_value_read(uint32_t item)
{
    int key=edit_key(item);
    return edit_file<0?-1:edit_position(ROW_VALUE(item),key);
}
static enum FM_Result edit_value_write(uint32_t item,int value)
{
    int key=edit_key(item);
    use_setting(item);
    edit_apply(key,(unsigned int)value);
    return FM_Result_DONE;
}
FM_ACTION(recipes_edit_value, .label = "EDIT/CHECK", .read = edit_value_read, .write = edit_value_write,
          .count = edit_value_count, .option = edit_value_option, .option_limit = 64,
          .enabled = setting_writable);

static void save_all_run(uint32_t item){use_setting(item);compare_save_all();}
FM_ACTION(recipes_save_all, .label = "SAVE ALL", .run = save_all_run);
static void save_value_run(uint32_t item){use_setting(item);compare_save_row(ROW_KIND(item)-ROW_SAVE_VALUE);}
FM_ACTION(recipes_save_value, .label = "SAVE", .run = save_value_run);

/* Confirmations and name entry are lib/menu's, shown over a page it is
 * presenting: the tree's root presents the record's page while it is open,
 * as stock's own menu does when the record opens it. */
void Recipes_enter(void){(void)x70_menu_page_present(&recipes_edit_save);}
void Recipes_leave(void){(void)x70_menu_page_present_end(&recipes_edit_save);}
/* A consumer that opened the root with a context lists its own rows there,
 * and a chooser session brings the favorites and the library back. */
enum FM_MenuStatus Recipes_currentStatus(void)
{
    return consumer_mode()?FM_MenuStatus_HIDDEN:FM_MenuStatus_ENABLED;
}
enum FM_MenuStatus Recipes_listsStatus(void)
{
    return consumer_mode()&&!recipes_chooser()?FM_MenuStatus_HIDDEN:FM_MenuStatus_ENABLED;
}
#define COUNT_TEXT(name,count) void Recipes_##name##Text(struct FM_Text *out){count_text(out->utf8,(count));}
COUNT_TEXT(mine,recipes_view_count(4))
COUNT_TEXT(byName,recipes_view_count(0))
COUNT_TEXT(anyColor,recipes_view_count(1))
COUNT_TEXT(anyMono,recipes_view_count(2))
COUNT_TEXT(usesCustom,recipes_view_count(3))
COUNT_TEXT(hidden,hidden_count())
#undef COUNT_TEXT
#define ROW_ICON(name,resource) void Recipes_##name##Icon(struct FM_Icon *out){node_icon(out,(resource));}
ROW_ICON(saveNew,RECIPES_ICON_SAVE)
ROW_ICON(autoUpdate,RECIPES_ICON_AUTO_SAVE)
ROW_ICON(unselect,RECIPES_ICON_NONE)
ROW_ICON(mine,x70_menu_item_bitmap(&recipes_root_mine))
ROW_ICON(byName,RECIPES_ICON_LIBRARY)
ROW_ICON(byFilm,RECIPES_ICON_FILM)
ROW_ICON(byAuthor,x70_menu_item_bitmap(&recipes_root_by_author))
ROW_ICON(anyColor,RECIPES_ICON_COLOR)
ROW_ICON(anyMono,RECIPES_ICON_MONOCHROME)
ROW_ICON(usesCustom,x70_menu_item_bitmap(&recipes_root_uses_custom))
ROW_ICON(hidden,x70_menu_item_bitmap(&recipes_root_hidden))
ROW_ICON(eraseHidden,RECIPES_ICON_ERASE)
ROW_ICON(control,RECIPES_ICON_SELECT)
#undef ROW_ICON
/* The root's row in SHOOTING MENU keeps the artwork of the stock row it replaces. */
void Recipes_rootIcon(struct FM_Icon *out)
{
    out->kind=FM_IconKind_ARTWORK;
    out->value=x70_action_resource_artwork(RECIPES_CAPTION_SAVE);
}

static const struct FM_ActionChoiceDeclaration Recipes_controlChoices[]={{"GLOBAL",1},{"FROM CUSTOM SETTING",0}};
static void control_action_changed(uint32_t item,int value){(void)item;control_changed(value);}
#define CONTROL_STATUS(id,title) \
    enum FM_MenuStatus Recipes_control_##id##Status(void) \
    {return FM_CustomSetting_owner(FM_CUSTOM_SETTING_ID_##id)?FM_MenuStatus_ENABLED:FM_MenuStatus_HIDDEN;}
FM_CUSTOM_SETTING_IDS(CONTROL_STATUS)
#undef CONTROL_STATUS
#define CONTROL_ACTION(id,title) \
    FM_ACTION(recipes_control_##id,.label=title,.value=&FM_CustomSetting_global[FM_CUSTOM_SETTING_ID_##id], \
        FM_CHOICES(Recipes_controlChoices),.settings=&FM_CustomSetting_controlSettings,.changed=control_action_changed);
CONTROL_ACTION(grain_effect,"GRAIN EFFECT")
CONTROL_ACTION(color_chrome,"COLOR CHROME")
CONTROL_ACTION(halation,"HALATION")
CONTROL_ACTION(clarity,"CLARITY")
CONTROL_ACTION(smooth_skin,"SMOOTH SKIN EFFECT")
CONTROL_ACTION(light_leaks,"LIGHT LEAKS")
CONTROL_ACTION(d_range_priority,"D RANGE PRIORITY")
CONTROL_ACTION(film_borders,"FILM BORDERS")
CONTROL_ACTION(negative,"NEGATIVE")
CONTROL_ACTION(date_stamp,"DATE STAMP")
#ifdef FM_CUSTOM_SETTING_ID_matte
CONTROL_ACTION(matte,"MATTE")
#endif
#undef CONTROL_ACTION
static void author_name_run(uint32_t item){(void)item;(void)author_name_activate(0,0);}
static void author_url_run(uint32_t item){(void)item;(void)author_url_activate(0,0);}
FM_ACTION(recipes_author_name,.label="NAME",.run=author_name_run);
FM_ACTION(recipes_author_url,.label="URL",.run=author_url_run);
void Recipes_authorNameText(struct FM_Text *out){node_text(out,0,FM_ownerName());}
void Recipes_authorUrlText(struct FM_Text *out){node_text(out,0,FM_ownerUrl());}

#define CONTROL_VALUE(id,title) VALUE(recipes_control_##id,STATUS(Recipes_control_##id##Status),RECORD(recipes_control_##id)),
FM_MENU(recipes,
    PAGE("EDIT/SAVE CUSTOM SETTING", ICON(Recipes_rootIcon), ENTER(Recipes_enter), LEAVE(Recipes_leave),
        GROUP(current, "CURRENT", STATUS(Recipes_currentStatus), RECORD(recipes_root_current_heading),
            ROWS(Recipes_currentCount, Recipes_rowNode, Recipes_currentItem, Recipes_currentParent),
            VALUE(recipes_save_new, ICON(Recipes_saveNewIcon), RECORD(recipes_root_save_new)),
            VALUE(recipes_auto_update, ICON(Recipes_autoUpdateIcon), RECORD(recipes_root_auto)),
            COMMAND(recipes_unselect, ICON(Recipes_unselectIcon), RECORD(recipes_root_unselect))),
        GROUP(favorites, "FAVORITES", STATUS(Recipes_listsStatus), RECORD(recipes_root_favorites_heading),
            ROWS(Recipes_favoritesCount, Recipes_rowNode, Recipes_favoritesItem, Recipes_favoritesParent)),
        GROUP(library, "LIBRARY", STATUS(Recipes_listsStatus), RECORD(recipes_root_library_heading),
            PAGE(mine, "MY RECIPES", TEXT(Recipes_mineText), ICON(Recipes_mineIcon), RECORD(recipes_root_mine),
                ROWS(Recipes_mineCount, Recipes_rowNode, Recipes_mineItem, Recipes_mineParent)),
            PAGE(by_name, "BY NAME", TEXT(Recipes_byNameText), ICON(Recipes_byNameIcon), RECORD(recipes_root_by_name),
                ROWS(Recipes_byNameCount, Recipes_rowNode, Recipes_byNameItem, Recipes_byNameParent)),
            PAGE(by_film, "BY FILM SIMULATION", ICON(Recipes_byFilmIcon), RECORD(recipes_root_by_film),
                ROWS(Recipes_byFilmCount, Recipes_rowNode, Recipes_byFilmItem, Recipes_byFilmParent)),
            PAGE(by_author, "BY AUTHOR", ICON(Recipes_byAuthorIcon), RECORD(recipes_root_by_author),
                ROWS(Recipes_byAuthorCount, Recipes_rowNode, Recipes_byAuthorItem, Recipes_byAuthorParent)),
            PAGE(any_color, "ANY COLOR", TEXT(Recipes_anyColorText), ICON(Recipes_anyColorIcon), RECORD(recipes_root_any_color),
                ROWS(Recipes_anyColorCount, Recipes_rowNode, Recipes_anyColorItem, Recipes_anyColorParent)),
            PAGE(any_mono, "ANY MONOCHROME", TEXT(Recipes_anyMonoText), ICON(Recipes_anyMonoIcon), RECORD(recipes_root_any_mono),
                ROWS(Recipes_anyMonoCount, Recipes_rowNode, Recipes_anyMonoItem, Recipes_anyMonoParent)),
            PAGE(uses_custom, "USES CUSTOM FILM", TEXT(Recipes_usesCustomText), ICON(Recipes_usesCustomIcon), RECORD(recipes_root_uses_custom),
                ROWS(Recipes_usesCustomCount, Recipes_rowNode, Recipes_usesCustomItem, Recipes_usesCustomParent)),
            PAGE(hidden, "HIDDEN", TEXT(Recipes_hiddenText), ICON(Recipes_hiddenIcon), RECORD(recipes_root_hidden),
                ROWS(Recipes_hiddenCount, Recipes_rowNode, Recipes_hiddenItem, Recipes_hiddenParent)),
            COMMAND(recipes_erase_hidden, ICON(Recipes_eraseHiddenIcon), RECORD(recipes_root_erase_hidden))),
        PAGE(control, "SETTING CONTROL", STATUS(Recipes_currentStatus), ICON(Recipes_controlIcon),
             RECORD(recipes_root_control),
            FM_CUSTOM_SETTING_IDS(CONTROL_VALUE)),
        PAGE(owner, "ENTER AUTHOR INFO", STATUS(Recipes_currentStatus), TEXT(Recipes_authorNameText), RECORD(recipes_root_owner),
            COMMAND(recipes_author_name, TEXT(Recipes_authorNameText), RECORD(recipes_author_info_name)),
            COMMAND(recipes_author_url, TEXT(Recipes_authorUrlText), RECORD(recipes_author_info_url)))));
#undef CONTROL_VALUE
FM_MENU_ATTACH(recipes, REPLACE(edit_custom_setting), RECORD(recipes_edit_save));
/* ---- dialogs, text entry and polling ----------------------------------- */

static void confirmed(int ok)
{
    int kind=menu_confirm_kind,index=menu_confirm_index,slot=menu_confirm_slot;
    menu_confirm_kind=0;
    if(!ok)return;
    if(kind==CONFIRM_SAVE_NEW)FM_TextEntry_open(&(struct FM_TextEntryRequest){.title="NEW CUSTOM SETTING",.initial=new_name(),.maximum=RECIPES_NAME_MAX,.validate=valid_name,.done=new_named});
    /* The erased file's page has nothing left to show: leave it once the
     * erase has finished, back to the list it was opened from. */
    else if(kind==CONFIRM_ERASE){menu_after_action=1;request(recipes_erase(index));}
    else if(kind==CONFIRM_ERASE_HIDDEN)request(recipes_erase_hidden());
    else if(kind==CONFIRM_COPY){menu_after_action=menu_picker_page;request(recipes_copy_to(index,0,slot));}
    else if(kind==CONFIRM_MOVE){menu_after_action=menu_picker_page;request(recipes_move_to(index,RECIPES_FAVORITE,slot));}
}
static int dialog_input(const struct x70_menu_item *item,unsigned int key,unsigned int phase)
{
    (void)item;
    if(x70_dialog_input(key,phase)!=-1)return 0;
    if(!phase&&pending_error){
        if(x70_dialog_message(refusal(pending_error)))pending_error=0;
        return 0;
    }
    return -1;
}
static void page_event_common(void)
{
    FM_TextEntry_cancel();
    x70_dialog_cancel();
    pending_error=0;
}
static int page_input(const struct x70_menu_item *item,unsigned int key,unsigned int phase)
{
    int result=dialog_input(item,key,phase);
    const struct x70_menu_item *focus;
    if(result!=-1)return result;
    if(phase)return -1;
    focus=x70_menu_page_focus();
    if(!focus)return -1;
    if(key==2&&focus->key==0){
        if(item==&recipes_files_page&&menu_list_offset>0){
            menu_list_offset-=LIST_ROWS-1;
            if(menu_list_offset<0)menu_list_offset=0;
            x70_menu_refresh();return 0;
        }
    }
    if(key==9&&item==&recipes_files_page&&film_group_view()){
        open_films();x70_menu_refresh();return 0;
    }
    if(key==9&&item==&recipes_files_page&&author_group_view()){
        open_authors();x70_menu_refresh();return 0;
    }
    return -1;
}
static int page_event(const struct x70_menu_item *item,int event)
{
    (void)item;
    if(event==X70_MENU_INACTIVE)page_event_common();
    return -1;
}

/* The open list's rows are catalog indices taken when it opened. After the
 * catalog changes (ERASE, COPY, MOVE, a new card) they name other files or
 * none, so the list is built again for the same view. */
static void list_rebuild(void)
{
    int offset=menu_list_offset;
    if(menu_list_view==LIST_FILMS)open_films();
    else if(menu_list_view==LIST_AUTHORS)open_authors();
    else build_list(menu_list_view);
    menu_list_offset=offset<menu_list_count?offset:0;
}
void recipes_menu_refresh(void)
{
    if(observed_generation!=recipes_status.generation)list_rebuild();
    if(waiting&&!recipes_status.busy){
        const int from_recall=waiting==WAITING_RECALL;
        waiting=0;recipes_menu_result=recipes_status.result;
        if(recipes_menu_result< -1){
            if(from_recall)recipes_notice(recipes_menu_result);
            else pending_error=recipes_menu_result;
        }
        else if(recipes_menu_result>=0&&menu_after_action)ascend();
        menu_after_action=0;
    }
    observed_generation=recipes_status.generation;observed_busy=recipes_status.busy;
    recipes_marks_poll();
    if(recipes_status.ready||READ(menu_cursor.active_1368))menu_changed();
}
/* A failed save or a damaged file of any settings document waits for MENU, as pending_error does. */
static int settings_notice(void){return x70_settings_runtime.not_saved;}
void recipes_menu_poll(void)
{
    recipes_leave_poll();
    edit_flush();
#ifdef FM_VIEW_MenuRecipeEditor
    const int edit_result = recipes_edit_store_flush();
    if (edit_result) request(edit_result);
#endif
    if(observed_generation!=recipes_status.generation||observed_busy!=recipes_status.busy)
        recipes_menu_refresh();
    if(pending_error&&!waiting&&!x70_dialog_active()){
        if(x70_dialog_message(refusal(pending_error)))pending_error=0;
    }
    const int not_saved=settings_notice();
    if(not_saved&&x70_dialog_message("SETTINGS NOT SAVED"))FM_SettingsNotSavedShown(not_saved);
}
int recipes_menu_pending(void)
{
    return settings_notice()||recipes_leave_pending()||recipes_select_pending()||waiting||pending_error||menu_confirm_kind||edit_pending_file||
#ifdef FM_VIEW_MenuRecipeEditor
           recipes_edit_store_pending()||
#endif
           observed_generation!=recipes_status.generation||observed_busy!=recipes_status.busy;
}

/* ---- Q/Fn -------------------------------------------------------------- */

static unsigned int recall_count(const struct x70_menu_item *item){(void)item;return 8;}
static const char *pin_label(const struct x70_menu_item *item,unsigned int index)
{
    static const char *const names[]={"C1","C2","C3","C4","C5","C6","C7"};
    (void)item;return index<7?names[index]:"";
}
static const char *recall_label(const struct x70_menu_item *item,unsigned int index)
{
    const struct recipes_file *file;
    int slot_index;
    if(index==7)return "NONE";
    const char *name=FM_Recipes_favoriteName((int)index+1);
    slot_index=recipes_slot_file((int)index+1);
    file=slot_index>=0?recipes_catalog_file(slot_index):0;
    /* The camera's own slot is what the choice gives, not this recipe. */
    if(file&&file->unreadable)return pin_label(item,index);
    return name?name:file?file->name:pin_label(item,index);
}
static int recall_current(const struct x70_menu_item *item)
{
    int current=recipes_current(),slot,boot=FM_Recipes_bootSelection();
    (void)item;
    if(boot>=0)return boot;
    slot=current>=0?recipes_slot(current):recipes_status.active;
    return slot>=1&&slot<=7?slot-1:7;
}
static int recall_allowed(const struct x70_menu_item *item,unsigned int index)
{
    (void)item;
    if(index>=7)return index==7;
    /* Stock Fn skips disabled entries, including its saved selection. Every
     * slot with a file can be chosen, whether or not the file can be used, and
     * so can the camera's own slots without an SD card. While the files are
     * still loading, recall_apply refuses with PLEASE WAIT. */
    if(recipes_slots.file[index][0]||FM_Recipes_favoriteName((int)index+1))return 1;
    return recipes_slot_state((int)index+1)==RECIPES_SLOT_NO_CARD;
}
X70_SHARED static volatile int recall_notice;
static void recall_notice_clear(void){recall_notice=0;x70_menu_redraw();}
FM_WORK_DEFINE(recall_notice_work,recall_notice_clear,FM_PHASE_OVERLAYS);
static void recall_notice_draw(void)
{
    int result=READ(recall_notice);
    if(!result||*(const volatile int *)FUJIMOD_NATIVE_MODE_ADDRESS!=(int)FUJIMOD_NATIVE_REC_MODE||x70_menu_cursor_active())return;
    x70_text_draw(320,96,refusal(result),7,0,200,X70_TEXT_CENTER);
}
/* Fn's list is closing while its choice is applied. A menu-owned dialog would
 * vanish; keep a short notice on REC instead. */
void recipes_notice(int result)
{
    recall_notice=result;
    (void)FM_Work_scheduleAfter(&recall_notice_work,1800);
}
static void recall_apply(const struct x70_menu_item *item,unsigned int index)
{
    int result;
    (void)item;
    if(index<8){
        result=recipes_recall_commit(index);
        recipes_menu_result=result;menu_after_action=0;
        if(result<0)recipes_notice(result);
        /* A slot whose file is still read reports its own outcome. */
        else if(!result&&!recipes_select_slot_pending())waiting=WAITING_RECALL;
        menu_changed();
    }
}
static int recall_action_read(uint32_t item)
{ (void)item; return recall_current(0); }
static enum FM_Result recall_action_write(uint32_t item, int value)
{
    (void)item;
    if(value<0 || value>=8 || (value<7&&recipes_slot_state(value+1)==RECIPES_SLOT_WAITS) || !recall_allowed(0,(unsigned int)value))
        return FM_Result_REJECTED;
    recall_apply(0,(unsigned int)value);
    return FM_Result_DONE;
}
static int recall_action_count(uint32_t item)
{ (void)item; return (int)recall_count(0); }
static void recall_action_option(uint32_t item,int index,struct FM_ActionOption *out)
{
    const char *caption;
    unsigned int used=0;
    (void)item;
    out->key=index>=0 ? (uint32_t)index : FM_ACTION_NONE;
    out->allowed=index>=0 && index<8 && recall_allowed(0,(unsigned int)index);
    caption=index>=0 && index<8 ? recall_label(0,(unsigned int)index) : "";
    while(caption[used] && used+1<sizeof out->caption.utf8) {
        out->caption.utf8[used]=caption[used];
        ++used;
    }
    out->caption.utf8[used]=0;
}
static const char *const recall_action_names[]={"c1","c2","c3","c4","c5","c6","c7","none"};
FM_ACTION(select_recipe,.label="CUSTOM SETTINGS",.name="select_recipe",
          .read=recall_action_read,.write=recall_action_write,
          .count=recall_action_count,.option=recall_action_option,
          .option_names=recall_action_names,.option_limit=8,
          .assign=FM_ASSIGN_CONTROL);
static void recall_staged(const struct x70_menu_item *item,int index)
{
    (void)item;
    recipes_recall_preview=index<0?7:index;
    recipes_qfn_preview(recipes_recall_preview);
}
static void recall_discarded(const struct x70_menu_item *item,int index)
{
    (void)item;
    recipes_recall_preview=index<0?7:index;
    recipes_qfn_cancel();
}
static const struct x70_menu_choices recall={recall_count,recall_label,recall_current,recall_apply,recall_allowed};
X70_TEXT_RESOURCE(recipes_fn_none)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="NONE"};
static unsigned int recall_column(const struct x70_menu_item *item,unsigned int key)
{
    (void)item;
    return key<7?X70_MENU_BITMAP(RECIPES_BITMAP_PIN_C1+key):X70_RESOURCE_ID(recipes_fn_none);
}
static void recall_qtile(const struct x70_menu_item *item,unsigned int index,struct x70_menu_qtile_value *value)
{
    (void)item;
    value->primary=index==7?X70_MENU_BITMAP(RECIPES_BITMAP_QTILE_BASE):X70_MENU_BITMAP(RECIPES_BITMAP_QTILE_PIN);
    value->secondary=index<7?X70_MENU_BITMAP(RECIPES_BITMAP_QTILE_C1+index):0;
}
X70_MENU_ITEM(recipes_recall, VALUE)={.icon_resource=RECIPES_CAPTION_CALL,.label="CUSTOM SETTINGS",.short_label="CUSTOM",
    .q_assignable=1,.q_context_free=1,.dynamic_choices=&recall,.choice_capacity=8,
    .qtile_value=recall_qtile,.fn_column_resource=recall_column,
    .staged_changed=recall_staged,.staged_discarded=recall_discarded};
X70_SHARED int recipes_qfn_status;
X70_SHARED static struct x70_qfn_menu_binding recall_adapter;
X70_SHARED static struct x70_menu_record recall_q_records[9];
X70_TEXT_RESOURCE(recipes_qfn_label)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="CUSTOM SETTINGS"};
static const char *recall_q_title(const struct x70_text_resource *resource)
{
    const char *text=recipes_active_name();
    (void)resource;
    /* No recipe: stock's own title, SELECT CUSTOM SETTING. */
    return text?text:x70_action_resource_caption(RECIPES_CAPTION_CALL,0);
}
X70_TEXT_RESOURCE(recipes_q_title)={.magic=X70_TEXT_RESOURCE_MAGIC,.text_fn=recall_q_title,.fit_width=600};
static const char *q_title_prefix(unsigned int title)
{
    return title==X70_RESOURCE_ID(recipes_q_title)?0:recipes_active_name();
}
static void recipes_menu_init(void)
{
    (void)x70_screen_overlay_register(recall_notice_draw);
#define ACTION(...) if(!recipes_qfn_status)recipes_qfn_status=X70_QFN_ACTION(__VA_ARGS__);
#include "actions.def"
#undef ACTION
    x70_qfn_q_title_prefix=q_title_prefix;
    if(!recipes_qfn_status){
        recall_adapter.binding.q_title_resource=X70_RESOURCE_ID(recipes_q_title);
        recipes_qfn_status=x70_qfn_replace_stock(RECIPES_UI_SETP_CUSTOM_SET_CALL,RECIPES_RECALL_FN_OPERATION,&recipes_recall);
        if(!recipes_qfn_status)recipes_qfn_status=x70_qfn_native_bind();
    }
}
FM_ON(FM_BootScreenOn, recipes_menu_init);

FM_FEATURE("RECIPES");
