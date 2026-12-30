/* Recipes-shaped API proof. All settings/values are fixture-owned RAM;
 * 0x545 is the read-only DR400 graphic at stock record 0xa8067c word 0.
 * No stock custom-slot reads, writable stock setting IDs or card I/O. */
#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "x70_menu.h"
#include "x70_dialog.h"
extern struct x70_menu_node ui_select_custom_setting_node, ui_edit_custom_setting_node;
#ifndef SHARED_CHOICES
#define SHARED_CHOICES 48
#endif
X70_SHARED unsigned int shared_empty_mask = 1u << 7;
X70_SHARED unsigned int shared_applies, shared_dialog_results;
X70_SHARED unsigned int shared_style_calls;
static void style(int enter) { (void)enter; ++shared_style_calls; }
X70_SHARED unsigned int shared_current[8] = {
    SHARED_CHOICES-1,SHARED_CHOICES-1,SHARED_CHOICES-1,SHARED_CHOICES-1,
    SHARED_CHOICES-1,SHARED_CHOICES-1,SHARED_CHOICES-1,SHARED_CHOICES-1};
void __attribute__((noinline)) shared_empty_state(int empty)
{
    unsigned int bit=1u << x70_menu_page_context();
    if (empty) shared_empty_mask |= bit; else shared_empty_mask &= ~bit;
    x70_menu_refresh();
}
static char labels[48][12];
static const char *const titles[] = {"UNOPENED", "C1 KODACHROME 64", "C2 SOFT DAYLIGHT", "C3 BLUE SKY",
    "C4 PROVIA", "C5 ASTIA", "C6 MONOCHROME", "C7 EMPTY"};
static const char *title(const struct x70_menu_item *item)
{
    (void)item; return titles[x70_menu_page_context()];
}
static int visible(const struct x70_menu_item *item)
{
    return item->key < 2 || !(READ(shared_empty_mask) & (1u << x70_menu_page_context()));
}
static const char *value(const struct x70_menu_item *item)
{
    (void)item; return x70_menu_page_context() == 1 ? "AUTO3" : "AUTO1";
}
static unsigned int resource(const struct x70_menu_item *item)
{
    (void)item; return x70_menu_page_context() == 1 ? 0x545 : 0x544;
}
X70_SHARED unsigned int shared_choice_contexts;
void __attribute__((noinline)) shared_reset_choice_contexts(void) { shared_choice_contexts = 0; }
static unsigned int count(const struct x70_menu_item *item)
{
    (void)item;
    shared_choice_contexts |= 1u << x70_menu_page_context();
    return SHARED_CHOICES;
}
static const char *label(const struct x70_menu_item *item, unsigned int index) { (void)item; return labels[index]; }
static int current(const struct x70_menu_item *item) { (void)item; return READ(shared_current[x70_menu_page_context()]); }
static void apply(const struct x70_menu_item *item, unsigned int index)
{
    (void)item; WRITE(shared_current[x70_menu_page_context()],index); ++shared_applies;
}
static const struct x70_menu_choices catalog = {count,label,current,apply};
static void dialog_done(int ok) { (void)ok; ++shared_dialog_results; }
static int save(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event;
    x70_dialog_confirm2("EDIT/SAVE CUSTOM SETTING", "OVERWRITE RECIPE?", titles[x70_menu_page_context()], dialog_done);
    return 1;
}
static int clear(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event; shared_empty_state(1); return 1;
}
static int input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    (void)item; return x70_dialog_input(key,phase);
}
static int inactive(const struct x70_menu_item *item, int event)
{
    (void)item; if (event == X70_MENU_INACTIVE) x70_dialog_cancel(); return -1;
}
static const struct x70_menu_page card = { .title_text = title };
X70_MENU_ITEM(shared_page, PAGE) = { .label="SHARED CARD", .page=&card,
    .input=input, .event=inactive };
static int select_slot(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event; return 1;
}
#define SLOT(n) \
    X70_MENU_ITEM(shared_select_##n, COMMAND) = { .parent=&ui_select_custom_setting_node, .key=n-1, .label="C" #n, .activate=select_slot }; \
    X70_MENU_ITEM(shared_open_##n, PAGE) = { .parent=&ui_edit_custom_setting_node, .key=n-1, .label="C" #n, .open_page=&shared_page, .context=n }
SLOT(1); SLOT(2); SLOT(3); SLOT(4); SLOT(5); SLOT(6); SLOT(7);
#define ROW(name,n,text) X70_MENU_ITEM(name, INFO) = { .parent_item=&shared_page, .key=n, .label=text, .visible=visible }
X70_MENU_ITEM(shared_save, COMMAND) = { .parent_item=&shared_page, .key=0, .label="SAVE CURRENT SETTINGS", .activate=save, .visible=visible };
X70_MENU_ITEM(shared_picker, VALUE) = { .parent_item=&shared_page, .key=1, .label="CHOOSE FROM SD CARD", .value_label="", .dynamic_choices=&catalog, .visible=visible, .choice_capacity=48 };
ROW(shared_save_as,2,"SAVE AS NEW RECIPE");
X70_MENU_ITEM(shared_clear, COMMAND) = { .parent_item=&shared_page, .key=3, .label="CLEAR SLOT", .activate=clear, .visible=visible };
X70_MENU_ITEM(shared_iso, INFO) = { .parent_item=&shared_page, .key=4, .label="ISO", .value_text=value, .visible=visible };
X70_MENU_ITEM(shared_dr, INFO) = { .parent_item=&shared_page, .key=5, .label="DYNAMIC RANGE", .value_resource_fn=resource, .visible=visible };
ROW(shared_film,6,"FILM SIMULATION"); ROW(shared_wb,7,"WHITE BALANCE"); ROW(shared_color,8,"COLOR");
ROW(shared_sharp,9,"SHARPNESS"); ROW(shared_highlight,10,"HIGHLIGHT TONE"); ROW(shared_shadow,11,"SHADOW TONE"); ROW(shared_nr,12,"NOISE REDUCTION");
static void FM_SharedPages_testInit(void)
{
    unsigned int i;
    shared_reset_choice_contexts();
    x70_menu_style_scope=style;
    for (i=0;i<SHARED_CHOICES;++i) {
        labels[i][0]='R'; labels[i][1]='E'; labels[i][2]='C'; labels[i][3]='I'; labels[i][4]='P'; labels[i][5]='E';
        labels[i][6]=' '; labels[i][7]='0'+(i+1)/10; labels[i][8]='0'+(i+1)%10; labels[i][9]=0;
    }
}
FM_ON(FM_BootSettings, FM_SharedPages_testInit);
