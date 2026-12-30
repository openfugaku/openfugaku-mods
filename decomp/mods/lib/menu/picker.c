#include "fm_log.h"
#include "x70mod.h"
/* Stock film-picker presentation; private data, no setting-menu entry. */
#include "api.h"
#include "x70_picker.h"
#include "x70_dialog.h"
#include "menu_roots.h"
#include "menu_scenes_target.h"
#if X70_MENU_NODE_BYTES != 0x24
#include "native_state_target.h"
#endif
#include "ui/render/ov48b_state.h"
#include "ui/dispatch/record_transition_state.h"
#if X70_MENU_NODE_BYTES == 0x24
/* Narrow view of ui_presets.h's verified 0x5c packet, no geometry changes. */
struct picker_packet {
    unsigned char before_id[4]; unsigned int id;
    unsigned char before_attribute[0x3c-8]; unsigned char attribute;
    unsigned char tail[0x5c-0x3d];
};
typedef char picker_packet_size[sizeof(struct picker_packet)==0x5c ? 1 : -1];
#define PICKER_PACKET_ID(packet) ((packet).id)
#else
#include "picker_packet.h"
/* Narrow word view of the selected target's stock canvas packet
 * (x70_picker_packet.h): only its resource id word is read or replaced. */
struct picker_packet { unsigned int words[X70_PICKER_PACKET_BYTES/4]; };
#define PICKER_PACKET_ID(packet) ((packet).words[X70_PICKER_PACKET_ID/4])
typedef char picker_packet_size[sizeof(struct picker_packet)==X70_PICKER_PACKET_BYTES &&
                                X70_PICKER_PACKET_ID%4==0 ? 1 : -1];
#endif
extern struct x70_menu_node *menu_tree_roots[];
extern const struct x70_menu_item *x70_menu_overlay_item;
extern unsigned int x70_menu_close_pending;
int x70_menu_internal_overlay_mount(const struct x70_menu_item *, unsigned int);
int x70_menu_internal_overlay_unmount(const struct x70_menu_item *);
const struct x70_menu_item *x70_menu_internal_overlay_screen(void);

#define PICKER_ROOT X70_MENU_PICKER_ROOT
/* The selected firmware's film-simulation setting and ASTIA caption
 * templates (lib/menu/roots): X70 0x19a, X-E2 and X-E2S 0x198. */
#define FILM_SETTING X70_MENU_FILM_SETTING
#define NAME_TEMPLATE X70_MENU_FILM_NAME_TEMPLATE
#define DESCRIPTION_TEMPLATE X70_MENU_FILM_DESCRIPTION_TEMPLATE
X70_SHARED static const struct x70_picker *active;
X70_SHARED static const struct x70_menu_item *host_overlay;
X70_SHARED static unsigned int selected, entered, epoch, direction_epoch[2], notification_pending, redraw_pending;
X70_SHARED static unsigned int returning_to_rec;
static unsigned int drawing;
/* The picker a stock pass started drawing. A host may close it during that
 * pass; the rest of the pass still describes it, never stock's closed menu. */
static const struct x70_picker *drawn;
static const unsigned short (*caption)[33];
static unsigned int caption_template;
static const struct x70_menu_item picker_overlay;
X70_SHARED struct x70_menu_node x70_picker_node = {
    .index_0=PICKER_ROOT, .value_4=2, .id_8=FILM_SETTING, .value_c=4,
};
/* Core's allocator skips the occupied slot before any page is constructed. */
#if X70_MENU_NODE_BYTES == 0x24
FM_HOOK_WORD((unsigned int)&menu_tree_roots[PICKER_ROOT], &x70_picker_node, 0, FM_PHASE_STARTUP);
#else
FM_HOOK_WORD_AT((unsigned int)&menu_tree_roots[X70_MENU_PICKER_ROOT_SOURCE],
                 (unsigned int)&menu_tree_roots[PICKER_ROOT], &x70_picker_node, 0, FM_PHASE_STARTUP);
#endif

static int visible(void)
{
#if X70_MENU_NODE_BYTES == 0x24
    /* X70's REC machine is 70, the struct field_008c offset. */
    unsigned int rec=READ(record_transition_state.field_008c);
#else
    /* The located REC word; X30/X100T/X-T1 machine 74, not field_008c. */
    unsigned int rec=*(const volatile unsigned short *)FUJIMOD_NATIVE_CREC_ADDRESS;
#endif
    /* BACK clears cursor activity before C_REC has finished its menu exit.
     * UILIB can run in that gap: leave the picker quiet until stock commits
     * the ordinary REC state, rather than presenting a menu-shaped report. */
    return READ(active) && !READ(x70_menu_close_pending) &&
        (rec==4 || rec==5) &&
        x70_menu_internal_overlay_screen()==READ(host_overlay);
}
static void publish_node(void)
{
    const struct x70_picker *picker=READ(active);
    /* The reserved root must stay empty during stock's BACK teardown. */
    WRITE(x70_picker_node.children_18,picker->storage->children);
    WRITE(x70_picker_node.records_1c,picker->storage->records);
}
static void clear_node(void)
{
    WRITE(x70_picker_node.children_18,(struct x70_menu_child *)0);
    WRITE(x70_picker_node.records_1c,(struct x70_menu_record *)0);
}
static int text_valid(const char *text, unsigned int maximum, int required)
{
    unsigned int n;
    if (!text) return !required;
    for (n=0; text[n]; ++n)
        if (n==maximum || (unsigned char)text[n]<32 || (unsigned char)text[n]>126) return 0;
    return n || !required;
}
/* Native catalog variants are at most 32 glyphs. Split only supplied content;
 * stock owns metrics, fit, baseline, font, palette and the drawing itself. */
static int encode_lines(const char *text, unsigned short (*out)[33], unsigned int lines)
{
    unsigned int line, n, last_space, i;
    unsigned char bytes[33];
    if (!text) text="";
    for (line=0; line<lines; ++line) {
        for (n=0,last_space=0; n<32 && text[n]; ++n)
            if (text[n]==' ') last_space=n;
        if (n==32 && text[n] && last_space && line+1<lines) n=last_space;
        for (i=0; i<n; ++i) bytes[i]=text[i];
        bytes[n]=0;
        ov48b_encode_byte_text(bytes,out[line]);
        text+=n;
        while (*text==' ') ++text;
    }
    return !*text;
}
static int prepare(const struct x70_picker *picker)
{
    unsigned int i;
    struct x70_picker_storage *s;
    if (!picker || !picker->entries || !picker->count || picker->count>999 ||
        !(s=picker->storage) || s->capacity!=picker->count || !s->rows || !s->records || !s->children ||
        (s->prepared && s->owner!=picker)) return -1;
    for (i=0; i<picker->count; ++i) {
        const struct x70_picker_entry *e=&picker->entries[i];
        if (!text_valid(e->name,32,1) || !text_valid(e->description,96,0)) return -1;
        /* Use the same hooked getters as stock drawing. Consumers may extend
         * their tables; a numeric ceiling here would reject valid resources. */
        if (!ov48b_bitmap_width(e->bitmap) || !ov48b_bitmap_height(e->bitmap) ||
            !ov48b_bitmap_data(e->bitmap)) return X70_PICKER_BITMAP_UNRESOLVED;
    }
    if (s->prepared) return 0;
    for (i=0; i<picker->count; ++i) {
        struct x70_picker_row *r=&s->rows[i];
        if (!encode_lines(picker->entries[i].name,(unsigned short (*)[33])r->name,1) ||
            !encode_lines(picker->entries[i].description,r->description,3)) return -1;
        s->children[i]=(struct x70_menu_child){i,0};
        s->records[i]=(struct x70_menu_record){{0,0,0,0,0,picker->entries[i].bitmap,
            (int)r->name,(int)r->description}};
    }
    s->children[i]=(struct x70_menu_child){X70_MENU_CHILD_END_KEY,0};
    s->owner=picker; s->prepared=1;
    return 0;
}
const struct x70_picker *x70_picker_active(void) { return READ(active); }
unsigned int x70_picker_index(void) { return READ(selected); }
int x70_picker_bind(const struct x70_picker *picker,const struct x70_menu_item *overlay,unsigned int initial)
{
    int result;
    if (!overlay || !overlay->draw || READ(active) || READ(returning_to_rec) || READ(x70_menu_close_pending) ||
        (READ(x70_menu_overlay_item) && READ(x70_menu_overlay_item)!=overlay) ||
        initial>= (picker ? picker->count : 0)) return -1;
    result=prepare(picker);
    if (result) return result;
    WRITE(selected,initial); WRITE(entered,initial); WRITE(epoch,READ(epoch)+1);
    WRITE(redraw_pending,0);
    WRITE(host_overlay,overlay); WRITE(notification_pending,1);
    WRITE(active,picker);
    FM_LOG(Picker_Open, picker, initial, 0);
    return 0;
}
int x70_picker_ready(void)
{
    const struct x70_picker *picker=READ(active);
    if (!picker) return -1;
    if (!visible()) return 0;
    publish_node();
    if (READ(notification_pending)) {
        WRITE(notification_pending,0);
        if (picker->highlighted) FM_LOG_VOID(picker, picker->highlighted, Callback_Highlight, READ(selected), 1, picker->highlighted(picker,READ(selected)));
    }
    return 1;
}
int x70_picker_open(const struct x70_picker *picker, unsigned int initial)
{
    int result;
    if (READ(x70_menu_overlay_item) && READ(x70_menu_overlay_item)!=&picker_overlay) return -1;
    result=x70_picker_bind(picker,&picker_overlay,initial);
    if (result) return result;
    if (x70_menu_internal_overlay_mount(&picker_overlay,X70_MENU_OVERLAY_HIDE_INFO)) {
        WRITE(active,(const struct x70_picker *)0); return -1;
    }
    if (!READ(menu_cursor.active_1368)) x70_menu_redraw();
    x70_picker_ready();
    return 0;
}
int x70_picker_close(const struct x70_picker *picker)
{
    if (!picker || READ(active)!=picker) return -1;
    /* The old picker scene remains in UILIB until the REC renderer returns.
     * Its stock blink tick must not enqueue replays during that withdrawal. */
    WRITE(returning_to_rec,visible() && READ(host_overlay)==&picker_overlay);
    x70_dialog_live_cancel(picker);
    FM_LOG(Picker_Close, picker, 0, 0);
    WRITE(active,(const struct x70_picker *)0); WRITE(epoch,READ(epoch)+1);
    if (!drawing) clear_node();
    if (READ(host_overlay)==&picker_overlay) {
        x70_menu_internal_overlay_unmount(&picker_overlay);
        if (!READ(menu_cursor.active_1368) && !READ(x70_menu_close_pending)) x70_menu_redraw();
    }
    WRITE(host_overlay,(const struct x70_menu_item *)0);
    return 0;
}
/* lib/menu's overlay tick hook asks before stock's blink-phase redraw. */
int x70_picker_tick_suppressed(void)
{
    return READ(returning_to_rec) != 0;
}
int x70_picker_rec_render(unsigned int event,int source)
{
    unsigned int closing_epoch=READ(epoch);
    int result=overlay_render_event_view(event,source);
    if (FUJIMOD_SCENE_REC_SHOOTING(event) && !READ(active) && READ(epoch)==closing_epoch)
        WRITE(returning_to_rec,0);
    return result;
}
FM_HOOK_CALL(overlay_prepare_event_view,overlay_render_event_view,1,x70_picker_rec_render);
int x70_picker_select(const struct x70_picker *picker,unsigned int index)
{
    if (!picker || READ(active)!=picker || index>=picker->count || !visible()) return -1;
    x70_picker_ready();
    if (READ(active)!=picker) return -1;
    if (index!=READ(selected)) {
        WRITE(selected,index);
        FM_LOG(Picker_Select, picker, index, 0);
        if (picker->highlighted) FM_LOG_VOID(picker, picker->highlighted, Callback_Highlight, index, 1, picker->highlighted(picker,index));
    }
    return 0;
}
int x70_picker_key(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    const struct x70_picker *p=READ(active);
    unsigned int next=READ(selected);
    (void)item;
    if (!visible()) return 1;
    if (x70_dialog_input(key,phase)!=-1) {
        WRITE(direction_epoch[0],0); WRITE(direction_epoch[1],0); return 1;
    }
    if (key!=1 && key!=2 && key!=3 && key!=4 && key!=9) return -1;
    x70_picker_ready();
    if (READ(active)!=p) return 1;
    if (key==2 || key==3) {
        unsigned int d=key-2;
        if (phase==X70_MENU_KEY_PRESS) WRITE(direction_epoch[d],READ(epoch));
        else if (phase!=X70_MENU_KEY_REPEAT || READ(direction_epoch[d])!=READ(epoch)) return 1;
        next=key==2 ? (next ? next-1 : p->count-1) : (next+1==p->count ? 0 : next+1);
        if (next!=READ(selected)) {
            x70_picker_select(p,next);
            /* The pending stock pass reads the current selection. Keep every
             * highlight callback, but enqueue at most one navigation redraw
             * until UILIB starts that pass. Long panels must not fill its queue. */
            if (visible() && !READ(redraw_pending)) {
                WRITE(redraw_pending,1);
                x70_menu_redraw();
            }
        }
    } else if (phase==X70_MENU_KEY_PRESS) {
        if (key==1 && p->activated) FM_LOG_VOID(p, p->activated, Callback_Activate, next, 1, p->activated(p,next));
        else if (key==9 || key==4) {
            if (p->back) FM_LOG_VOID(p, p->back, Callback_Back, next, 1, p->back(p,next));
            if (READ(active)==p) x70_picker_close(p);
        }
    }
    return 1;
}
static void empty_draw(const struct x70_menu_item *item) { (void)item; }
static const struct x70_menu_item picker_overlay={.draw=empty_draw,.input=x70_picker_key};
int x70_picker_overlay_repeats(const struct x70_menu_item *item)
{
    return item==&picker_overlay && visible();
}

int x70_picker_report(struct state_info *report)
{
    int *w=(int *)report;
    if (!drawing || !drawn) return ui_menu_collect_current_report(report);
    if (!report) return 0;
    w[0]=1; w[1]=PICKER_ROOT; w[2]=2; w[3]=FILM_SETTING;
    w[4]=READ(selected); w[5]=READ(entered); w[6]=READ(selected);
    w[7]=READ(selected); w[8]=drawn->count; w[9]=(READ(selected)+4)/4; w[10]=0;
    return 1;
}
#define REPORT_SITE(fn) FM_HOOK_CALL(fn,ui_menu_collect_current_report,1,x70_picker_report)
REPORT_SITE(ov48_menu_step_selectable_entry);
REPORT_SITE(ov48_menu_step_action_three);
REPORT_SITE(ov48_menu_step_action_five);
REPORT_SITE(apply_menu_action_six);
REPORT_SITE(apply_menu_action_seven);
REPORT_SITE(ov48_menu_step_action_seven);

int x70_picker_availability(int setting, unsigned int key)
{
    if (drawing && drawn && setting==FILM_SETTING && key<drawn->count) return 0;
    return ui_setting_availability(setting,key);
}
FM_HOOK_CALL(ui_menu_find_child_selection,ui_setting_availability,1,x70_picker_availability);
FM_HOOK_CALL(ui_menu_find_child_selection,ui_setting_availability,2,x70_picker_availability);
FM_HOOK_CALL(ui_menu_find_child_selection,ui_setting_availability,3,x70_picker_availability);
int x70_picker_override(unsigned int setting)
{
    return drawing ? 0 : overlay_setting_has_override(setting);
}
FM_HOOK_CALL(ov48_menu_step_action_three,overlay_setting_has_override,1,x70_picker_override);
FM_HOOK_CALL(ov48_menu_step_action_three,overlay_setting_has_override,2,x70_picker_override);
FM_HOOK_CALL(ov48_menu_step_action_three,overlay_setting_has_override,3,x70_picker_override);
int x70_picker_mode(void)
{
    return drawing ? 1 : ui_menu_get_report_field_04();
}

unsigned short *x70_picker_catalog(unsigned int resource,int variant)
{
    if (caption && resource==caption_template) return (unsigned short *)caption[variant>=0 && variant<3 ? variant : 0];
    return 0;
}
void x70_picker_caption(void *data)
{
    struct picker_packet packet=*(struct picker_packet *)data;
    const struct x70_picker_row *row;
    if (!drawing || !drawn) { overlay_draw_canvas_packet(data); return; }
    row=&drawn->storage->rows[READ(selected)];
    if (PICKER_PACKET_ID(packet)==(unsigned int)row->name) {
        caption=(const unsigned short (*)[33])row->name; caption_template=NAME_TEMPLATE;
    } else if (PICKER_PACKET_ID(packet)==(unsigned int)row->description) {
        caption=row->description; caption_template=DESCRIPTION_TEMPLATE;
    } else { overlay_draw_canvas_packet(data); return; }
    PICKER_PACKET_ID(packet)=caption_template;
    unsigned char flags=ov48b_palette.flags;
    int reuse=ov48b_palette.reuse_disabled;
    ov48b_palette.flags=flags|0x40;
    ov48b_palette.reuse_disabled=1; /* Caption template id stays stable. */
    overlay_draw_canvas_packet(&packet);
    ov48b_palette.flags=flags; ov48b_palette.reuse_disabled=reuse;
    caption=0;
}
FM_HOOK_CALL(ov48_draw_status_panel_01b04024,overlay_draw_canvas_packet,9,x70_picker_caption);
FM_HOOK_CALL(ov48_draw_status_panel_01b04024,overlay_draw_canvas_packet,11,x70_picker_caption);
int x70_picker_scene(void)
{
    unsigned int previous;
    const struct x70_picker *previous_picker;
    if (!visible()) return 0;
    publish_node();
    WRITE(redraw_pending,0);
    if (x70_dialog_live_draw(READ(active))) {
        WRITE(direction_epoch[0],0); WRITE(direction_epoch[1],0); return 1;
    }
    previous=drawing; previous_picker=drawn;
    drawing=1; drawn=READ(active);
    ov48_draw_status_panel_01b04024();
    drawing=previous; drawn=previous_picker;
    if (!drawing && !READ(active)) clear_node();
    return 1;
}
