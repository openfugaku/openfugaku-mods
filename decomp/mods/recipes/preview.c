/* Declaration-owned Q/Fn previews. C1..C7 plus NONE; accepted commits go
 * through CURRENT so the switch-away review is shared with the list. */
#include "api.h"
#include "x70mod.h"
#include <string.h>
#include "recipes.h"
#include "x70_menu.h"
#include "ui/record/ui_input_settings.h"
#include "recipes_target.h"
#ifdef RECIPES_SAVE_ACTIVE_ON_LOAD
void recipes_save_active(void);
#define SAVE_ACTIVE() recipes_save_active()
#else
#define SAVE_ACTIVE() ((void)0)
#endif
extern unsigned char ui_input_base_snapshot[];
extern int recipes_menu_load_requests;
extern int recipes_leave_state;
X70_SHARED static int session,base_ev_present,base_ev,preview_generation,preview_selected;
/* The shown slot is not settled yet: the catalog is still loading (Q lists
 * C1..C7 by SETTINGS.JSN's cached names) or its file was not read yet. The
 * preview applies once it is (recipes_slot_state). */
X70_SHARED static int preview_waiting,preview_posted;
/* The preview shows the camera's own C slot. */
X70_SHARED static int preview_stock;
/* The shown slot's file was read, or its read runs: once per preview step. */
X70_SHARED static int preview_read;
X70_SHARED static x70_stock_choice_snapshot base_stock_choices;
X70_SHARED static struct FM_CustomSnapshot base_custom;
X70_SHARED static struct recipe resolved_preview;
X70_SHARED static struct recipe entry_recipe;
X70_SHARED static struct recipe_fields entry_changes;
X70_SHARED static int entry_changed;
X70_SHARED static unsigned int base_white_balance;
static void snapshot(void)
{
    base_white_balance=recipes_white_balance();
    x70_stock_choice_capture(&base_stock_choices,1);
    FM_CustomSettings_snapshot(&base_custom,FM_CUSTOM_RECALL);
    ui_update_setting_value_snapshot(1,0);
    ui_backup_snapshot_active_body_forward();
    ui_copy_input_snapshot(ui_input_base_snapshot,&ui_input_settings);
    ui_input_swap_state(0);
}
/* Restoring commits stock choices, as applying a recipe does. */
X70_SHARED static volatile int restoring;
int recipes_preview_restoring(void) { return restoring; }
static void restore(void)
{
    restoring = 1;
    ui_restore_backup_body_and_input_snapshot();
    /* Stock's snapshot has every setting but the white balance mode. The next
     * call loads the mode's shift from the profile, so put the mode back first. */
    recipes_commit_white_balance(base_white_balance);
    ui_update_setting_value_snapshot(0x51,0);
    x70_stock_choice_restore(&base_stock_choices,1,0);
    FM_CustomSettings_restore(&base_custom);
    restoring = 0;
}
/* A consumer applies one custom setting for a single development and restores
 * the live settings afterward. The Q/Fn preview keeps its own entry snapshot,
 * so the two are never active together. */
X70_SHARED static int scope_session;
int recipes_scope_active(void) { return scope_session; }
int recipes_scope_begin(const struct recipe *r)
{
    if (!r) return -22;
    if (session || scope_session) return -16;
    snapshot();
    scope_session = 1;
    /* The engine reads its settings from the active input block, so a
     * development scope applies through the propagating path. The snapshot
     * above owns the live values and restores them below. */
    if (recipes_apply_preview(r) < 0) {
        restore();
        scope_session = 0;
        return -4;
    }
    return 0;
}
int recipes_scope_update(const struct recipe *r)
{
    if (!scope_session || !r) return -22;
    restore();
    return recipes_apply_preview(r);
}
int recipes_scope_end(void)
{
    if (!scope_session) return -22;
    restore();
    scope_session = 0;
    return 0;
}
/* A development applies only the mod-owned settings a recipe carries. The
 * capture already holds the stock fields, so the live stock settings and the
 * UI snapshot stay untouched. */
X70_SHARED static int development_session;
X70_SHARED static x70_stock_choice_snapshot development_choices;
X70_SHARED static struct FM_CustomSnapshot development_custom;
int recipes_development_active(void) { return development_session; }
int recipes_development_begin(const struct recipe *r)
{
    if (!r) return -22;
    if (development_session) return -16;
    x70_stock_choice_capture(&development_choices,1);
    FM_CustomSettings_snapshot(&development_custom,FM_CUSTOM_DEVELOPMENT);
    development_session=1;
    if (x70_stock_choice_restore(&r->stock_choices,1,0)<0) { development_session=0; return -4; }
    FM_CustomSettings_apply(&r->custom,0,FM_CUSTOM_DEVELOPMENT);
    return 0;
}
int recipes_development_end(void)
{
    if (!development_session) return -22;
    x70_stock_choice_restore(&development_choices,1,0);
    FM_CustomSettings_restore(&development_custom);
    development_session=0;
    return 0;
}
const struct recipe *recipes_preview_recipe(void)
{
    int index;
    if (session && preview_selected < 7) {
        index = recipes_slot_file(preview_selected + 1);
        return index >= 0 ? recipes_recipe(index) : 0;
    }
    return recipes_recipe(recipes_current());
}
const struct recipe *recipes_preview_entry(void) { return session ? &entry_recipe : 0; }
int recipes_preview_changes(struct recipe_fields *fields)
{
    if (fields) {
        if (session) *fields = entry_changes;
        else FM_BITS_ZERO(*fields);
    }
    return session ? entry_changed : 0;
}
int recipes_preview_selection(void) { return session ? preview_selected : -1; }
int recipes_preview_stock(void) { return session && preview_stock; }
void recipes_preview_card_updated(void) { if(session)preview_generation=recipes_status.generation; }
/* The live view re-reads the picture settings only when stock publishes
 * them, as its pickers do when they apply or close. A preview step publishes
 * them, so the live view shows each step at once; closing Q or Fn publishes
 * the restored settings itself. */
extern int ui_apply_record_params_after_avout(void);
static void preview_step(int selected,int settled);
void recipes_qfn_preview(int selected)
{
    if(selected<0||selected>7)return;
    preview_step(selected,0);
    ui_apply_record_params_after_avout();
}
/* `settled`: the shown slot's file was read for this step. */
static void preview_step(int selected,int settled)
{
    const struct recipe *r;
    enum recipes_slot_state state;
    int index;
    if(!session){
        int current=recipes_current();
        const struct recipe *loaded=recipes_recipe(current);
        entry_changed=recipes_differences(current,&entry_changes);
        if(loaded)recipes_capture(&entry_recipe,loaded->name,0);
        else{memset(&entry_recipe,0,sizeof entry_recipe);strcpy(entry_recipe.name,"NONE");}
        base_ev_present=recipes_status.ev_present;base_ev=recipes_status.ev_thirds;
        if(base_ev_present){FM_BITS_SET(entry_recipe.present,RECIPE_EV);entry_recipe.values[RECIPE_EV]=base_ev;}
        snapshot();session=1;
    }
    restore();recipes_status.ev_present=base_ev_present;recipes_status.ev_thirds=base_ev;
    preview_selected=selected;preview_generation=recipes_status.generation;preview_waiting=preview_stock=0;
    if(!settled)preview_read=0;
    if(selected==7)return;
    index=recipes_slot_file(selected+1);
    state=recipes_slot_state(selected+1);
    if(state==RECIPES_SLOT_NO_CARD||state==RECIPES_SLOT_EMPTY||(settled&&state==RECIPES_SLOT_UNREADABLE)){
        recipes_status.ev_present=recipes_status.ev_thirds=0;
        preview_stock=1;
        (void)recipes_apply_stock(selected+1,0);
        return;
    }
    r=state==RECIPES_SLOT_RECIPE?recipes_recipe(index):0;
    if(!r){
        preview_waiting=1;
        if(state!=RECIPES_SLOT_WAITS&&!settled)preview_read=recipes_request_slot(selected+1)>=0;
        return;
    }
    resolved_preview=*r;
    /* The timer task replaced the catalog while the recipe was copied. */
    if(preview_generation!=recipes_status.generation){preview_waiting=1;return;}
    r=&resolved_preview;
    recipes_apply_preview(r);
    recipes_status.ev_present=FM_BITS_TEST(r->present,RECIPE_EV);
    recipes_status.ev_thirds=r->values[RECIPE_EV];
}
/* On the UI task, as a dial step's preview. */
static void apply_waiting(void)
{
    preview_posted=0;
    if(!session||!preview_waiting)return;
    preview_step(preview_selected,preview_read);
    ui_apply_record_params_after_avout();
}
int recipes_preview_waiting(void) { return session&&preview_waiting; }
void recipes_preview_poll(void)
{
    enum recipes_slot_state state;
    if(!session||!preview_waiting||preview_posted)return;
    state=recipes_slot_state(preview_selected+1);
    if(state==RECIPES_SLOT_WAITS)return;
    if((state==RECIPES_SLOT_UNREAD||state==RECIPES_SLOT_UNREADABLE)&&!preview_read){
        preview_read=recipes_request_slot(preview_selected+1)>=0;
        return;
    }
    /* The SD card did not answer. The entry settings stay shown; choosing the
     * slot, or showing it again, reads its file again. */
    if(state==RECIPES_SLOT_UNREAD){preview_waiting=0;return;}
    if(x70_menu_post(apply_waiting)==0)preview_posted=1;
}
void recipes_qfn_cancel(void)
{
    if(!session)return;
    restore();recipes_status.ev_present=base_ev_present;recipes_status.ev_thirds=base_ev;session=0;preview_waiting=0;
}
void recipes_qfn_accept(void)
{ session=0;preview_waiting=0;ui_input_swap_state(0); }
int recipes_recall_stock(int slot)
{
    /* Read first: accepting the slot does not change it, later work can. */
    const int result=recipes_slot_state(slot)==RECIPES_SLOT_UNREADABLE?-4:0;
    if(session&&preview_stock)recipes_persist_live_choices(); /* with other Q tiles' edits */
    else if(recipes_apply_stock(slot,1)<0)return -4;
    session=0;preview_waiting=0;ui_input_swap_state(0);
    ++recipes_menu_load_requests;
    recipes_accept_stock(slot,result);
    if(result)recipes_notice(result);
    return 0;
}
int recipes_recall_commit_notify(unsigned int selected, RecipesSelectionDone done)
{
    const struct recipe *r;enum recipes_slot_state state;int index,rc;
    if(selected>7)return -2;
    /* The preview no longer holds what this choice gives: step it first. The
     * closing list publishes the settings. Publishing them here, while the
     * list is still open, makes stock return from Fn to an empty SHOOTING MENU
     * (X-E2S). */
    if(session&&(preview_selected!=(int)selected||(selected<7&&preview_generation!=recipes_status.generation)))
        preview_step((int)selected,0);
    if(selected==7){
        recipes_qfn_accept();recipes_unselect();recipes_recall_publish(7);
        if(done)done(0);
        return 0;
    }
    state=recipes_slot_state(selected+1);
    if(state==RECIPES_SLOT_WAITS&&!recipes_reading()){
        recipes_qfn_cancel();(void)recipes_slots_retry();
        return -1;
    }
    if(state==RECIPES_SLOT_NO_CARD||state==RECIPES_SLOT_EMPTY||
       (state==RECIPES_SLOT_UNREADABLE&&recipes_preview_stock())){
        if((rc=recipes_recall_stock(selected+1))<0){recipes_qfn_cancel();return rc;}
        if(done)done(0);
        return 0;
    }
    /* A choice reads a file that is not resident, then applies the slot. */
    if(state!=RECIPES_SLOT_RECIPE||recipes_status.busy){
        recipes_qfn_cancel();
        return recipes_select_slot(selected+1,done);
    }
    index=recipes_slot_file(selected+1);
    r=recipes_recipe(index);
    if(session){
        /* The visible preview already owns ordinary settings. Other Q tiles
         * may have edited them afterward; mirror those final values when
         * accepting instead of replaying the saved recipe over the edits. */
        if(recipes_capture(&resolved_preview,r->name,0)<0){recipes_qfn_cancel();return -4;}
        FM_BITS_AND(resolved_preview.present,r->present);r=&resolved_preview;
    }
    rc=recipes_select_notify(index,done);
    if(rc<0){recipes_qfn_cancel();return rc;}
    if(recipes_current()==index&&!recipes_leave_state){
        if(session)recipes_apply(&resolved_preview,0);
        ui_input_swap_state(0);session=0;
        recipes_recall_publish(selected);++recipes_menu_load_requests;SAVE_ACTIVE();
    }
    return 0;
}

int recipes_recall_commit(unsigned int selected)
{
    return recipes_recall_commit_notify(selected,0);
}
