/* Selected verified native table bindings; stock performs rebuild and navigation. */
#include "api.h"
#include "x70mod.h"
#include "fm_event.h"
#include "x70_stock_menu.h"
#include "x70_qfn_native.h"
#include "x70_qfn_backend.h"
#include "qfn_native_target.h"
#include "fn_scenes_target.h"
#include "fm_event_rows.h"
#include "ui/record/frame_policy.h"
#include "settings/setting_value_tables.h"
#include "ui/menus/notification_views.h"
void overlay_dispatch_linear_category_notice(void);
void overlay_render_panel_item_with_primary_state(int index);
extern struct x70_menu_node *menu_tree_roots[];
/* The selected stock dispatch loop proves STR/STR/STRH packet fields. Keep
 * the canonical X70 expressions below intact; X30 uses only checked offsets. */
_Static_assert(sizeof(int) == 4 && sizeof(unsigned short) == 2 &&
    QFN_NATIVE_FRAME_ACTION_OFFSET % sizeof(int) == 0 &&
    QFN_NATIVE_FRAME_ARGUMENT_OFFSET == QFN_NATIVE_FRAME_ACTION_OFFSET + 4 &&
    QFN_NATIVE_FRAME_MODIFIERS_OFFSET == QFN_NATIVE_FRAME_ACTION_OFFSET + 8,
    "Native Q/Fn consumed-input packet layout");
#if X70_MENU_NODE_BYTES == 0x24
_Static_assert(__builtin_offsetof(struct shared_frame_policy, current_setting) ==
    QFN_NATIVE_FRAME_ACTION_OFFSET, "X70 Q/Fn action offset");
_Static_assert(__builtin_offsetof(struct shared_frame_policy, field_0004) ==
    QFN_NATIVE_FRAME_ARGUMENT_OFFSET, "X70 Q/Fn argument offset");
_Static_assert(__builtin_offsetof(struct shared_frame_policy, sub_8) ==
    QFN_NATIVE_FRAME_MODIFIERS_OFFSET, "X70 Q/Fn modifiers offset");
#endif
/* A consumed physical press bypasses TOP's ordinary REC event dispatch.
 * Clear that consumed packet, then run the same native REC command controller
 * used after an Fn request. The next input loop clears exe, so setting the
 * request alone would drop it. No assignment or controller state is patched. */
int x70_qfn_native_open_picker(unsigned int menu)
{
#if X70_MENU_NODE_BYTES == 0x2c
    *(int *)((unsigned char *)&frame_policy + QFN_NATIVE_FRAME_ACTION_OFFSET) = 0;
    *(int *)((unsigned char *)&frame_policy + QFN_NATIVE_FRAME_ARGUMENT_OFFSET) = 0;
    *(unsigned short *)((unsigned char *)&frame_policy + QFN_NATIVE_FRAME_MODIFIERS_OFFSET) = 0;
#else
    frame_policy.current_setting = 0;
    frame_policy.field_0004 = 0;
    frame_policy.sub_8 = 0;
#endif
    ui_request_execution1f_kind1_value((int)menu);
    ui_record_control_dispatch_candidate();
    return 0;
}

#define Q_CODES QFN_NATIVE_Q_CODES
#define Q_ROWS QFN_NATIVE_Q_ROWS
#define FN_ROWS QFN_NATIVE_FN_ROWS
#define FN_CODES QFN_NATIVE_FN_CODES
X70_SHARED static struct s4_setting_code_row codes[Q_CODES+X70_QFN_MAX+1];
X70_SHARED static struct x70_menu_child q_children[Q_ROWS+X70_QFN_MAX+1] = X70_MENU_EMPTY_CHILDREN;
X70_SHARED static struct x70_menu_record q_records[Q_ROWS+X70_QFN_MAX];
X70_SHARED static struct x70_menu_child fn_children[FN_ROWS+X70_QFN_MAX+1] = X70_MENU_EMPTY_CHILDREN;
X70_SHARED static struct x70_menu_record fn_records[FN_ROWS+X70_QFN_MAX];
X70_SHARED static struct x70_menu_child buttons[QFN_NATIVE_FN_BUTTONS+1];
X70_SHARED static struct x70_qfn_fn_assignment_view assignment;
X70_SHARED struct x70_menu_node x70_qfn_native_assignment_node;
/* These are containers composed from the stock prefix and the compiler's
 * enrolled Q/Fn owners. Describe the same hook once for passive inventory;
 * this metadata is not loaded and does not change catalog construction. */
#if X70_MENU_NODE_BYTES == 0x24
#define NATIVE_QFN_CONTAINER(name,node,children,expected,role) \
    FM_HOOK_WORD(node+0x18,children,expected,FM_PHASE_STARTUP); \
    static const unsigned int name[] \
    __attribute__((used, aligned(4), section(".x70mod.walkthrough_qfn_containers"))) = { \
        node, (unsigned int)children, sizeof(children), role, (unsigned int)&x70_qfn_native_bind }
#else
#define NATIVE_QFN_CONTAINER(name,node,children,expected,role) \
    X70_MENU_NODE_WORD(node,0x18,children,expected,FM_PHASE_STARTUP); \
    static const unsigned int name[] \
    __attribute__((used, aligned(4), section(".x70mod.walkthrough_qfn_containers"))) = { \
        (unsigned int)node, (unsigned int)children, sizeof(children), role, (unsigned int)&x70_qfn_native_bind }
#endif
/* Keep these records first: their checked stock words also supply the
 * immutable inputs below. Runtime code uses their linked symbols directly;
 * build metadata lives outside the installed payload. */
FM_HOOK_WORD((unsigned int)&ui_setting_code_tables[5],codes,(unsigned int)ui_qfn_code_table, FM_PHASE_STARTUP);
#if X70_MENU_NODE_BYTES == 0x24
NATIVE_QFN_CONTAINER(q_catalog_walkthrough,(unsigned int)ui_qfn_catalog_node,q_children,(unsigned int)ui_qfn_catalog_children,1);
FM_HOOK_WORD((unsigned int)ui_qfn_catalog_node+0x1c,q_records,(unsigned int)ui_qfn_catalog_records,FM_PHASE_MAIN);
FM_HOOK_WORD((unsigned int)&menu_tree_roots[QFN_NATIVE_FN_ROOT],&x70_qfn_native_assignment_node,(unsigned int)ui_qfn_fn_assignment_node, FM_PHASE_STARTUP);
NATIVE_QFN_CONTAINER(fn_buttons_walkthrough,(unsigned int)ui_qfn_fn_buttons_node,buttons,(unsigned int)ui_qfn_fn_buttons_children,2);
#else
NATIVE_QFN_CONTAINER(q_catalog_walkthrough,ui_qfn_catalog_node,q_children,(unsigned int)ui_qfn_catalog_children,1);
X70_MENU_NODE_WORD(ui_qfn_catalog_node,0x1c,q_records,(unsigned int)ui_qfn_catalog_records,FM_PHASE_MAIN);
FM_HOOK_WORD_AT((unsigned int)&menu_tree_roots[QFN_NATIVE_FN_ROOT_SOURCE],
    (unsigned int)&menu_tree_roots[QFN_NATIVE_FN_ROOT],&x70_qfn_native_assignment_node,(unsigned int)ui_qfn_fn_assignment_node, FM_PHASE_STARTUP);
NATIVE_QFN_CONTAINER(fn_buttons_walkthrough,ui_qfn_fn_buttons_node,buttons,(unsigned int)ui_qfn_fn_buttons_children,2);
#endif
#define Q_ASSIGNMENT_ROWS QFN_NATIVE_Q_ASSIGNMENT_ROWS
#define Q_ASSIGNMENT_CODES QFN_NATIVE_Q_ASSIGNMENT_CODES
X70_SHARED static struct x70_qfn_q_assignment_view q_assignment[X70_QFN_TILES];
X70_SHARED static struct x70_menu_node q_assignment_nodes[X70_QFN_TILES];
X70_SHARED static struct x70_menu_child q_slot_children[X70_QFN_TILES+1] = X70_MENU_EMPTY_CHILDREN;
X70_SHARED static struct x70_menu_child q_assignment_children[Q_ASSIGNMENT_ROWS+X70_QFN_MAX+1];
X70_SHARED static struct x70_menu_record q_assignment_records[Q_ASSIGNMENT_ROWS+X70_QFN_MAX];
/* EDIT/SAVE QUICK MENU's existing sixteen native popup roots. Keep their
 * presentation indices and all stock records; only identities are private. */
#if X70_MENU_NODE_BYTES == 0x24
NATIVE_QFN_CONTAINER(q_slots_walkthrough,(unsigned int)ui_qfn_slot_picker_node,q_slot_children,(unsigned int)ui_qfn_slot_picker_children,3);
#define SLOT_HOOK(index, root) FM_HOOK_WORD((unsigned int)&menu_tree_roots[root], \
    &q_assignment_nodes[index], (unsigned int)ui_q_assignment_slot_##index##_node, FM_PHASE_STARTUP);
#else
NATIVE_QFN_CONTAINER(q_slots_walkthrough,ui_qfn_slot_picker_node,q_slot_children,(unsigned int)ui_qfn_slot_picker_children,3);
#define SLOT_HOOK(index, root) FM_HOOK_WORD_AT( \
    (unsigned int)&menu_tree_roots[QFN_NATIVE_Q_SLOT_ROOT_##index##_SOURCE], \
    (unsigned int)&menu_tree_roots[root], &q_assignment_nodes[index], \
    (unsigned int)ui_q_assignment_slot_##index##_node, FM_PHASE_STARTUP);
#endif
QFN_NATIVE_SLOT_FIELDS(SLOT_HOOK)
#undef SLOT_HOOK
#define SLOT_ROOT(index, root) root,
static const unsigned short slot_roots[X70_QFN_TILES] = {QFN_NATIVE_SLOT_FIELDS(SLOT_ROOT)};
#undef SLOT_ROOT
int x70_qfn_native_bind(void)
{
    struct x70_menu_node stock=*(const struct x70_menu_node *)ui_qfn_catalog_node;
    unsigned int i;
    int count;
    if (x70_qfn_native_input_status) return x70_qfn_native_input_status;
    /* The hook words are installed before early init. Always copy the
     * immutable stock prefix, not our already-bound output buffers. */
    stock.children_18=(struct x70_menu_child *)ui_qfn_catalog_children;
    stock.records_1c=(struct x70_menu_record *)ui_qfn_catalog_records;
    if (x70_qfn_q_codes((const struct s4_setting_code_row *)ui_qfn_code_table,
        Q_CODES,codes,Q_CODES+X70_QFN_MAX+1)<0 ||
        x70_qfn_q_catalog((const x70_qfn_node *)&stock,Q_CODES,
            (x70_qfn_child *)q_children,(x70_qfn_record *)q_records,Q_ROWS+X70_QFN_MAX+1)<0) return -1;
    if (!assignment.state.setting) {
        count=x70_qfn_fn_assignment_view(&assignment,(const x70_qfn_node *)ui_qfn_fn_assignment_node,
            (x70_qfn_node *)&x70_qfn_native_assignment_node,
            (x70_qfn_child *)fn_children,(x70_qfn_record *)fn_records,FN_ROWS+X70_QFN_MAX+1,FN_CODES);
    } else {
        count=x70_qfn_fn_choices((const x70_qfn_node *)ui_qfn_fn_assignment_node,FN_CODES,
            (x70_qfn_child *)fn_children,(x70_qfn_record *)fn_records,FN_ROWS+X70_QFN_MAX+1);
        if (count>=0) assignment.count=count;
    }
    if (count<0) return -1;
    /* Terminate both lists before filling rows, so a reader that observes a
     * rebuild in progress always finds a bounded list. */
    q_slot_children[X70_QFN_TILES]=(struct x70_menu_child){X70_MENU_CHILD_END_KEY,0};
    buttons[QFN_NATIVE_FN_BUTTONS]=(struct x70_menu_child){X70_MENU_CHILD_END_KEY,0};
    for (i=0;i<X70_QFN_TILES;++i) {
        const struct x70_menu_child *stock=(const void *)ui_qfn_slot_picker_children;
        if (x70_qfn_q_assignment_view(&q_assignment[i],(const x70_qfn_node *)stock[i].node,(x70_qfn_node *)&q_assignment_nodes[i],
            (x70_qfn_child *)q_assignment_children,(x70_qfn_record *)q_assignment_records,Q_ASSIGNMENT_ROWS+X70_QFN_MAX+1,
            Q_ASSIGNMENT_CODES,i)<0) return -1;
        q_slot_children[i]=(struct x70_menu_child){stock[i].key,&q_assignment_nodes[i]};
    }
    for (i=0;i<QFN_NATIVE_FN_BUTTONS;++i)
        buttons[i]=(struct x70_menu_child){i,&x70_qfn_native_assignment_node};
    return 0;
}

const struct x70_menu_node *x70_qfn_native_value_node(unsigned int setting)
{
    unsigned int i;
    for (i=0;q_children[i].key!=X70_MENU_CHILD_END_KEY && i<Q_ROWS+X70_QFN_MAX;++i)
        if (q_children[i].node && (unsigned int)q_children[i].node->id_8==setting) return q_children[i].node;
    return 0;
}

const struct x70_qfn_binding *x70_qfn_native_q_assignment_binding(
    unsigned int setting, unsigned int key)
{
    unsigned int i;
    for (i = 0; i < X70_QFN_TILES; ++i)
        if (q_assignment[i].state.setting && setting == q_assignment[i].state.id)
            return x70_qfn_q_assignment_binding(&q_assignment[i], key);
    return 0;
}

const struct x70_menu_node *x70_qfn_native_q_slot(unsigned int tile)
{
    return tile < X70_QFN_TILES && q_assignment_nodes[tile].children_18 ?
        &q_assignment_nodes[tile] : 0;
}

unsigned int x70_qfn_native_choice_count(const struct x70_menu_node *node)
{
    unsigned int i;
    if (!node) return 0;
    for (i = 0; i < X70_QFN_TILES; ++i)
        if (node == &q_assignment_nodes[i]) return q_assignment[i].count;
    return node == &x70_qfn_native_assignment_node ? assignment.count : 0;
}

/* This stock scene dispatches by backend setting ID, not by menu root.
 * Keep private assignment identities behind the original sixteen screens. */
void x70_qfn_native_q_assignment_draw(void)
{
    unsigned int i;
    unsigned int id=*(const unsigned int *)((const unsigned char *)ov48u_notification_parameters+
        QFN_NATIVE_Q_ASSIGNMENT_OFFSET);
    for (i=0;i<X70_QFN_TILES;++i)
        if (q_assignment[i].state.setting && id==q_assignment[i].state.id) {
            overlay_render_panel_item_with_primary_state(slot_roots[i]);
            return;
        }
    overlay_dispatch_linear_category_notice();
}
FM_HOOK_WORD_AT(FM_EVENT_DRAW_SLOT_SOURCE(0x1ee), FM_EVENT_DRAW_SLOT(FUJIMOD_SCENE_Q_ASSIGNMENT),
    x70_qfn_native_q_assignment_draw,(unsigned int)&overlay_dispatch_linear_category_notice, FM_PHASE_OVERLAYS);

/* The editor asks its assignment child for word 4. Resolve the live value
 * here, at the stock lookup, so assignment needs no Q close/reopen rebuild. */
unsigned int x70_qfn_native_q_editor_resource(unsigned int menu,unsigned int setting,unsigned int key,unsigned int word)
{
    unsigned int i,resource;
    if (menu==QFN_NATIVE_Q_EDITOR_ROOT && word==4)
        for (i=0;i<X70_QFN_TILES;++i)
            if (q_assignment[i].state.setting && setting==q_assignment[i].state.id &&
                (resource=x70_qfn_q_assignment_tile_resource(&q_assignment[i],key))) return resource;
    return ui_menu_read_child_record_word(menu,setting,key,word);
}
FM_HOOK_CALL(overlay_draw_four_column_frame,ui_menu_read_child_record_word,2,x70_qfn_native_q_editor_resource);

/* Standalone declared actions need no mod-owned enrollment initializer. */
X70_SHARED int x70_qfn_native_status;
static void native_bind(void)
{ x70_qfn_native_status=x70_qfn_native_bind(); }
FM_ON(FM_BootBackground,native_bind);
