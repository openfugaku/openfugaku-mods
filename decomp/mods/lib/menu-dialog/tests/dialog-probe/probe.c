#include "x70mod.h"
#include "api.h"
#include "x70_menu.h"
#include "x70_dialog.h"
extern struct x70_menu_node ui_setup_menu_node;
X70_SHARED unsigned int probe_results, probe_opens, probe_chain, probe_custom;
X70_SHARED int probe_ok;
void dialog_probe_done(int ok)
{
    WRITE(probe_results, READ(probe_results) + 1);
    WRITE(probe_ok, ok);
    if (READ(probe_chain)) {
        WRITE(probe_chain, 0);
        x70_dialog_message("SAVED");
    }
}

static int event(const struct x70_menu_item *item, int event)
{
    (void)item;
    if (event == X70_MENU_INACTIVE) x70_dialog_cancel();
    return -1;
}

static int input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    (void)item;
    if (x70_dialog_input(key, phase) != -1) return 0;
    if (!phase && (key == 1 || key == 5)) {
        int shown;
        if (READ(probe_custom)) shown = x70_dialog_confirm2("EDIT/SAVE CUSTOM SETTING", "OVERWRITE RECIPE?",
                                        "ABCDEFGHIJKLMNOPQRSTUVWX", dialog_probe_done);
        else if (menu_cursor.start_8 == 0) shown = x70_dialog_confirm("OVERWRITE KODACHROME 64?", dialog_probe_done);
        else shown = x70_dialog_message("SAVED");
        WRITE(probe_opens, READ(probe_opens) + shown);
        return 0;
    }
    return -1;
}

static const struct x70_menu_page card = {.title="DIALOG PROBE"};
X70_MENU_ITEM(dialog_probe_item, PAGE) = {
    .parent=&ui_setup_menu_node,.key=0x180,.label="DIALOG PROBE",
    .page=&card,.event=event,.input=input,
};
X70_MENU_ITEM(dialog_probe_confirm, INFO) = {.parent_item=&dialog_probe_item,.key=0,.label="CONFIRM PROBE"};
X70_MENU_ITEM(dialog_probe_message, INFO) = {.parent_item=&dialog_probe_item,.key=1,.label="MESSAGE PROBE"};
/* Declared native-fixture anchors for the opt-in live-host notice API. */
__attribute__((section(".text.x70mod_runtime")))
int dialog_probe_live_message(const void *host, const char *text)
{ return x70_dialog_live_message(host, text); }
__attribute__((section(".text.x70mod_runtime")))
int dialog_probe_live_draw(const void *host) { return x70_dialog_live_draw(host); }
__attribute__((section(".text.x70mod_runtime")))
void dialog_probe_live_cancel(const void *host) { x70_dialog_live_cancel(host); }
/* Native presentation boundary; retained independently of a custom .draw. */
extern void x70_menu_cards_draw(void);
__attribute__((section(".text.x70mod_runtime")))
void dialog_probe_native_scene(void) { x70_menu_cards_draw(); }

__attribute__((section(".text.x70mod_runtime")))
int dialog_probe_active(void) { return x70_dialog_active(); }

__attribute__((section(".text.x70mod_runtime")))
int dialog_probe_review(const char *title)
{
    static const struct x70_dialog_review_row rows[] = {
        {0x522,"ISO",{0,"200"},{0,"400"}},
        {0x540,"DYNAMIC RANGE",{0,"100"},{0,"200"}},
        {0x546,"FILM SIMULATION",{0,"Provia"},{0,"Velvia"}},
        {0x551,"WHITE BALANCE",{0,"Auto"},{0,"Daylight"}},
        {0x562,"SHARPNESS",{0,"0"},{0,"-1"}},
        {0x568,"HIGHLIGHT TONE",{0,"0"},{0,"+1"}},
        {0x56e,"SHADOW TONE",{0,"0"},{0,"+1"}},
        {0x574,"NOISE REDUCTION",{0,"0"},{0,"-1"}},
    };
    static const char *const buttons[]={"Save","Discard"};
    return x70_dialog_review(title,rows,8,buttons,0,dialog_probe_done);
}

static X70_SHARED unsigned int probe_tree_active;
X70_SHARED unsigned int probe_tree_redraws;
static int presenter_active(void) { return READ(probe_tree_active); }
static void presenter_redraw(void) { WRITE(probe_tree_redraws, READ(probe_tree_redraws) + 1); }

__attribute__((section(".text.x70mod_runtime")))
void dialog_probe_tree_presenter(unsigned int active)
{
    WRITE(probe_tree_active, active);
    FM_MenuDialog_setPresenter(presenter_active, presenter_redraw);
}

X70_TOOL_ENTRY(FM_MenuDialog_cancelPresented);
