#include "api.h"
#include "x70_canvas_host.h"
#include "x70_walkthrough_canvas.h"
#include "x70_dialog.h"
extern struct x70_menu_node ui_shooting_menu_node;
extern const struct x70_canvas_live_host ch_host;
extern const struct x70_canvas_live_host ch_raw_host;
extern const struct x70_menu_item ch_action_item;

X70_SHARED unsigned int ch_draws, ch_bodies, ch_keys, ch_edit, ch_key, ch_phase;
X70_SHARED unsigned int ch_overlay_draws, ch_notice_draws;
X70_SHARED unsigned int ch_navigation[4], ch_action, ch_destination, ch_event[6];
X70_SHARED unsigned int ch_destination_row;
X70_SHARED unsigned int ch_inline_commits, ch_inline_value, ch_initial_screen, ch_unused_input;
X70_SHARED unsigned int ch_raw_calls, ch_raw_key, ch_raw_phase;
X70_SHARED int ch_raw_result;
X70_SHARED unsigned int ch_popup_calls[4], ch_popup_previews, ch_popup_commits;
X70_SHARED int ch_popup_current, ch_popup_previous, ch_popup_staged, ch_discard_previous;
X70_SHARED struct x70_canvas_rect ch_body = {0,228,640,212};
static int body(void *user, struct x70_canvas_rect *out)
{
    (void)user; ++ch_bodies; *out = ch_body; return 1;
}
static void graphic(const struct x70_canvas_context *context, void *user)
{
    (void)user; ++ch_draws;
    x70_canvas_fill(context,0,0,160,120,X70_CANVAS_PAPER,191);
    x70_canvas_fill(context,12 + ch_edit % 16,12,8,8,X70_CANVAS_INK,255);
}
static int slot_input(unsigned int key, unsigned int phase, void *user)
{
    (void)user; ++ch_keys; ++ch_edit; ch_key=key; ch_phase=phase;
    x70_canvas_changed(1);
    return -1; /* Cannot release host-owned directions to live view. */
}
static const struct x70_canvas_colors colors = {{0,7,0x39,0,0,7}};
static const struct x70_canvas slots[] = {
    {.inset={240,12,160,120}, .draw=graphic, .input=slot_input,
     .body_fn=body, .colors=&colors},
};
static struct x70_host_action navigation(const struct x70_host_event *event, unsigned int kind)
{
    ++ch_navigation[kind];
    ch_event[0]=event->screen; ch_event[1]=event->row; ch_event[2]=event->previous_row;
    ch_event[3]=event->key; ch_event[4]=event->phase; ch_event[5]=event->value;
    return (struct x70_host_action){ch_action,ch_destination,ch_destination_row};
}
static struct x70_host_action highlight(const struct x70_host_event *event) { return navigation(event,0); }
static struct x70_host_action activate(const struct x70_host_event *event) { return navigation(event,1); }
static struct x70_host_action back(const struct x70_host_event *event) { return navigation(event,2); }
static struct x70_host_action choice(const struct x70_host_event *event) { return navigation(event,3); }
static int inline_choice(unsigned int row, unsigned int key, unsigned int phase, void *user)
{
    (void)row; (void)phase; (void)user;
    ch_inline_value=(ch_inline_value + (key==4 ? 3 : 1))%4;
    ++ch_inline_commits;
    return ch_inline_value;
}
/* Explicit transaction test double: previews mutate current(), while the
 * separately retained entry value drives accept/discard. Settings integration
 * belongs to its owner's explicit live-host API, not forged menu activity. */
static int popup_enter(void *user)
{
    (void)user; ++ch_popup_calls[0];
    ch_popup_previous=ch_popup_current; ch_popup_staged=ch_popup_current;
    return 0;
}
static int popup_move(unsigned int key, unsigned int phase, void *user)
{
    int value;
    (void)phase; (void)user; ++ch_popup_calls[1];
    if (key!=2 && key!=3) return -1;
    value=ch_popup_staged+(key==2 ? -1 : 1);
    if (value<0 || value>3) return -1;
    ch_popup_staged=value; ch_popup_current=value; ++ch_popup_previews;
    return value;
}
static int popup_accept(void *user)
{
    (void)user; ++ch_popup_calls[2];
    if (ch_popup_staged!=ch_popup_previous) ++ch_popup_commits;
    ch_popup_current=ch_popup_staged;
    return ch_popup_staged;
}
static void popup_cancel(void *user)
{
    (void)user; ++ch_popup_calls[3];
    ch_discard_previous=ch_popup_previous; ch_popup_current=ch_popup_previous;
}
static const struct x70_canvas_popup popup = {
    .enter=popup_enter, .move=popup_move, .accept=popup_accept, .cancel=popup_cancel,
};
static const struct x70_canvas_screen screens[] = {
    {.id=10, .slots=1, .focus=1},
    {.id=20, .rows=3},
    {.id=30, .rows=2, .inline_choice=inline_choice},
    {.id=40, .rows=1},
    {.id=50, .rows=4, .popup=&popup},
    {.id=60, .rows=3, .flags=X70_CANVAS_SCREEN_WRAP},
    {.id=70, .rows=0, .flags=X70_CANVAS_SCREEN_WRAP},
};
static void overlay_draw(const struct x70_menu_item *item)
{
    (void)item;
    ++ch_overlay_draws;
    if (x70_canvas_host_draw_notice(&ch_host)) { ++ch_notice_draws; return; }
    x70_canvas_render(0);
}
static int overlay_input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    (void)item; (void)key; (void)phase; ++ch_unused_input;
    return 1; /* Full host must bypass this legacy input for unused keys. */
}
const struct x70_menu_item ch_overlay = {.label="HOST", .draw=overlay_draw, .input=overlay_input};
const struct x70_canvas_live_host ch_host = {
    .overlay=&ch_overlay, .slots=slots, .slot_count=1,
    .screens=screens, .screen_count=7, .callbacks={highlight,activate,back,choice},
};
X70_WALKTHROUGH_INLINE(ch_inline_row_0,&ch_host,30,0,inline_choice,4,
                       &ch_inline_value,0,0,0,0);
X70_WALKTHROUGH_INLINE(ch_inline_row_1,&ch_host,30,1,inline_choice,4,
                       &ch_inline_value,0,0,0,0);
static int raw_input(unsigned int key, unsigned int phase, void *user)
{
    (void)user; ++ch_raw_calls; ch_raw_key=key; ch_raw_phase=phase;
    if (ch_raw_result==2) { x70_canvas_host_close(&ch_raw_host); return 1; }
    return ch_raw_result;
}
const struct x70_canvas_live_host ch_raw_host = {
    .overlay=&ch_overlay, .slots=slots, .slot_count=1,
    .screens=screens, .screen_count=7, .raw_input=raw_input,
};
X70_WALKTHROUGH_INLINE(ch_raw_inline_row_0,&ch_raw_host,30,0,inline_choice,4,
                       &ch_inline_value,0,0,0,0);
X70_WALKTHROUGH_INLINE(ch_raw_inline_row_1,&ch_raw_host,30,1,inline_choice,4,
                       &ch_inline_value,0,0,0,0);
__attribute__((section(".text.x70mod_runtime")))
int ch_open_raw(void) { return x70_canvas_open_host(ch_action_item,&ch_raw_host,10); }
__attribute__((section(".text.x70mod_runtime")))
int ch_open(void) { return x70_canvas_open_host(ch_action_item,&ch_host,ch_initial_screen ? ch_initial_screen : 10); }
__attribute__((section(".text.x70mod_runtime")))
int ch_initial(unsigned int id) { ch_initial_screen=id; return 0; }
__attribute__((section(".text.x70mod_runtime")))
int ch_goto(unsigned int id) { return x70_canvas_host_goto(&ch_host,id); }
__attribute__((section(".text.x70mod_runtime")))
int ch_goto_row(unsigned int id, unsigned int row) { return x70_canvas_host_goto_row(&ch_host,id,row); }
__attribute__((section(".text.x70mod_runtime")))
int ch_set_row(unsigned int row) { return x70_canvas_host_set_row(&ch_host,row); }
__attribute__((section(".text.x70mod_runtime")))
int ch_set_rows(unsigned int id, unsigned int n) { return x70_canvas_host_set_rows(&ch_host,id,n); }
__attribute__((section(".text.x70mod_runtime")))
int ch_close(void) { return x70_canvas_host_close(&ch_host); }
__attribute__((section(".text.x70mod_runtime")))
int ch_busy(unsigned int busy) { return x70_canvas_host_busy(&ch_host,busy); }
__attribute__((section(".text.x70mod_runtime")))
int ch_notice(unsigned int which)
{ return x70_canvas_host_notice(&ch_host,which==0 ? "SAVING..." : which==1 ? "SAVED" : "FAILED"); }
__attribute__((section(".text.x70mod_runtime")))
int ch_notice_style(unsigned int style)
{ return x70_canvas_host_notice(&ch_host,"SAVED",(enum x70_dialog_notice_style)style); }
__attribute__((section(".text.x70mod_runtime")))
int ch_choice(int value) { return x70_canvas_host_choice_selected(&ch_host,value); }
__attribute__((section(".text.x70mod_runtime")))
int ch_ready(void) { return x70_canvas_host_ready(&ch_host); }
__attribute__((section(".text.x70mod_runtime")))
unsigned int ch_query(unsigned int what)
{
    if (what==0) return x70_canvas_host_screen();
    if (what==1) return x70_canvas_host_row();
    if (what==2) return x70_canvas_host_status();
    if (what==3) { x70_canvas_host_clear_status(~0u); return x70_canvas_host_status(); }
    return x70_dialog_active();
}
static int open(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event;
    return ch_open()==0 ? X70_MENU_KEY_TO_STOCK(9) : 1;
}
X70_MENU_ITEM(ch_action_item, COMMAND) = {
    .parent=&ui_shooting_menu_node, .key=0x183,
    .label="LIVE HOST", .activate=open,
};
