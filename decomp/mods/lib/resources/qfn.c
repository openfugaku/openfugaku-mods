/* Custom Q/Fn assignments persist by declaration name in shared settings.
 * Stock owns ordinary assignments and entry/exit snapshot/restore. */
#include "x70mod.h"
#include "fm_event.h"
#include "x70mod.h"
#include "fm_action.h"
#include "api.h"
#include "x70_qfn.h"
#include "x70_qfn_backend.h"
#include "x70_settings.h"
#include "../settings/generated/controls_function.h"
#include "../settings/generated/controls_quick_menu.h"
#include "../libc/include/string.h"
#if X70_MENU_NODE_BYTES == 0x24
#include "ui/core/ui_core_frame_state.h"
#endif
X70_QFN_TREE_ASSERT_LAYOUT();
#include "settings/setting_value_tables.h"
#include "native_state_target.h"
#include "fm_stock_settings_exr2.h"

/* The native menu cursor's active word. The stock tree_cursor above pins it
 * at the X70's offset (0x1368); lib/menu reads it at this body's offset
 * (x70_menu_abi.h: 0x1364 on the X-T10). */
extern int x70_menu_cursor_active(void) __attribute__((weak));
static int cursor_active(void)
{
    return x70_menu_cursor_active ? x70_menu_cursor_active() : menu_cursor.active_1368;
}
#include "qfn_native_target.h"
#define SLOT_SETTING(index, setting) setting,
static const unsigned int native_q_slot_settings[]={QFN_NATIVE_SLOT_SETTINGS(SLOT_SETTING)};
#undef SLOT_SETTING
typedef char native_q_slot_count[sizeof(native_q_slot_settings)/sizeof(native_q_slot_settings[0])==X70_QFN_TILES ? 1 : -1];
X70_SHARED static const struct x70_qfn_binding *bindings[X70_QFN_MAX];
/* Enrollment is permanent. Index names once so a menu's option-status and
 * artwork queries do not scan every registered binding for every row. */
#define NAME_BUCKETS (X70_QFN_MAX * 2u)
X70_SHARED static unsigned short name_buckets[NAME_BUCKETS];
X70_SHARED static unsigned int q_catalog_code_count, q_catalog_size;
X70_SHARED static unsigned int used, session, closing, accepting;
/* Enrollment order: an enrollment the build wrote a record for (its
 * tree_node is set) is that declared action, and the catalog serves no
 * second action for it. */
X70_SHARED static unsigned int declared[(X70_QFN_MAX + 31) / 32];
X70_SHARED static unsigned int q_assignment_editing;
/* Consumer-declared replacements retain existing stock Q/Fn assignments.
 * Only recipes' C1-C7 recall declares one. */
#define QFN_REPLACEMENTS 4u
X70_SHARED static unsigned int replacement_settings[QFN_REPLACEMENTS], replacement_q_operations[QFN_REPLACEMENTS], replacement_operations[QFN_REPLACEMENTS], replacement_count;
X70_SHARED static unsigned int replacement_q_keys[QFN_REPLACEMENTS];
X70_SHARED static const struct x70_qfn_binding *replacement_bindings[QFN_REPLACEMENTS];
X70_SHARED static void (*picker_committed)(const struct x70_qfn_binding *, unsigned int);
X70_SHARED static unsigned int binding_ids[X70_QFN_MAX];
/* Permanent enrollment in the same bounded namespace as mod settings. */
X70_SHARED static unsigned int binding_index[X70_MOD_SETTING_LIMIT-X70_MOD_SETTING_FIRST];
/* Permanent enrollment order, excluding triggers. Native Q construction
 * visits this catalog repeatedly for each tile; do not rescan every prefix. */
X70_SHARED static const struct x70_qfn_binding *choice_bindings[X70_QFN_MAX];
X70_SHARED static unsigned int choice_count;
X70_SHARED static const struct x70_qfn_binding *function_bindings[X70_QFN_MAX];
X70_SHARED static unsigned int function_count;
X70_SHARED static const struct x70_qfn_binding *assigned[X70_QFN_BUTTONS], *q_assigned[X70_QFN_TILES];
X70_SHARED static unsigned int entry[X70_QFN_MAX], staged[X70_QFN_MAX];
X70_SHARED static unsigned char active[X70_QFN_MAX], touched[X70_QFN_MAX];
/* Host-only ABI for passive walkthrough inspection; nothing is loaded. */
const unsigned int x70_qfn_walkthrough_contract[]
__attribute__((used, aligned(4), section(".x70mod.qfn_walkthrough_layout"))) = {
    0x78575451u, 6, sizeof(struct x70_qfn_binding),
    __builtin_offsetof(struct x70_qfn_binding, owner),
    __builtin_offsetof(struct x70_qfn_binding, choices),
    __builtin_offsetof(struct x70_qfn_binding, fn_action),
    __builtin_offsetof(struct x70_qfn_binding, setting),
    sizeof(struct x70_mod_setting),
    __builtin_offsetof(struct x70_mod_setting, context),
    __builtin_offsetof(struct x70_mod_setting, apply),
    (unsigned int)&used, (unsigned int)bindings, (unsigned int)staged,
    (unsigned int)active, (unsigned int)&session,
    __builtin_offsetof(struct x70_qfn_binding, trigger_phase), X70_QFN_MAX,
    __builtin_offsetof(struct x70_qfn_binding, assignments),
    __builtin_offsetof(struct x70_qfn_binding, stock_choice)
};
/* Publish the Fn transport view with the hooks so runtime control can
 * distinguish installation from rollback. Activation fills the view from
 * its current binding before stock opens it. */
#define FN_VIEW_MENU QFN_NATIVE_FN_VIEW_ROOT
#define FN_STOCK_CODE_COUNT QFN_NATIVE_FN_CODES
static unsigned int fn_button(void);
X70_SHARED x70_qfn_node x70_qfn_fn_view;
X70_SHARED static const struct x70_qfn_binding *fn_request_binding;
X70_SHARED static const struct x70_qfn_binding *explicit_picker;
extern int FM_QFn_openDirectPicker(const struct x70_qfn_binding *,
    void (*)(const struct x70_qfn_binding *, unsigned int)) __attribute__((weak));
#if X70_MENU_NODE_BYTES == 0x24
FM_HOOK_WORD((unsigned int)&menu_tree_roots[FN_VIEW_MENU],&x70_qfn_fn_view,0, FM_PHASE_STARTUP);
#else
FM_HOOK_WORD_AT((unsigned int)&menu_tree_roots[QFN_NATIVE_FN_VIEW_ROOT_SOURCE],
    (unsigned int)&menu_tree_roots[FN_VIEW_MENU],&x70_qfn_fn_view,0, FM_PHASE_STARTUP);
#endif
static int index_of(unsigned int id)
{
    unsigned int index;
    if (id<X70_MOD_SETTING_FIRST || id>=X70_MOD_SETTING_LIMIT) return -1;
    index=binding_index[id-X70_MOD_SETTING_FIRST];
    return index ? (int)index-1 : -1;
}
static const struct x70_qfn_binding *for_owner(const void *owner)
{
    unsigned int i;
    for (i=0;i<used;++i) if (bindings[i]->owner==owner) return bindings[i];
    return 0;
}
static unsigned int name_bucket(const char *name)
{
    unsigned int hash = 2166136261u;
    const unsigned char *p = (const unsigned char *)name;
    while (*p) { hash = (hash ^ *p++) * 16777619u; }
    return hash % NAME_BUCKETS;
}
static const struct x70_qfn_binding *for_name(const char *name)
{
    unsigned int bucket, index;
    if (!name) return 0;
    bucket = name_bucket(name);
    while ((index = name_buckets[bucket]) != 0) {
        const struct x70_qfn_binding *binding = bindings[index - 1];
        if (!strcmp(binding->name, name)) return binding;
        bucket = (bucket + 1u) % NAME_BUCKETS;
    }
    return 0;
}
static const struct x70_qfn_binding *for_stock(unsigned int setting)
{
    unsigned int i;
    for (i=0;i<replacement_count;++i)
        if (replacement_settings[i]==setting) return replacement_bindings[i];
    return 0;
}
static const struct x70_qfn_binding *for_stock_q(unsigned int operation)
{
    unsigned int i;
    for (i=0;i<replacement_count;++i)
        if (replacement_q_operations[i]==operation) return replacement_bindings[i];
    return 0;
}
static const struct x70_qfn_binding *for_stock_fn(unsigned int operation)
{
    unsigned int i;
    for (i=0;i<replacement_count;++i)
        if (replacement_operations[i]==operation) return replacement_bindings[i];
    return 0;
}
int x70_qfn_replace_stock(unsigned int setting,unsigned int operation,const void *owner)
{
    const struct x70_qfn_binding *binding=for_owner(owner);
    if (!binding || !setting || setting>=X70_MOD_SETTING_FIRST || session || closing ||
        replacement_count==QFN_REPLACEMENTS || for_stock(setting) || for_stock_fn(operation)) return -1;
    replacement_settings[replacement_count]=setting;
    replacement_q_operations[replacement_count]=X70_MOD_VALUE_NONE;
    replacement_q_keys[replacement_count]=X70_MOD_VALUE_NONE;
    replacement_operations[replacement_count]=operation;
    replacement_bindings[replacement_count++]=binding;
    return 0;
}
static const struct x70_qfn_binding *replaced_fn_choice(unsigned int setting,unsigned int key)
{
    return replacement_count ? for_stock_fn(uicom_map_setting_code(setting,key,0,1)) : 0;
}
static const struct x70_qfn_binding *replaced_choice(unsigned int setting,unsigned int key)
{
    unsigned int i;
    if(setting!=5){
        for(i=0;i<X70_QFN_TILES;++i)
            if(setting==native_q_slot_settings[i])
                return for_stock_q(uicom_map_setting_code(setting,key,0,1));
        return 0;
    }
    /* Setting 5 also owns menu tabs and ordinary shooting rows. Several
     * of those keys translate to operation zero, like custom recall. Only
     * the original Q catalog row belongs to this replacement. */
    for(i=0;i<replacement_count;++i)
        if(replacement_q_keys[i]==key)return replacement_bindings[i];
    return 0;
}
const struct x70_qfn_binding *x70_qfn_binding_named(const char *name)
{
    return for_name(name);
}
const struct fujimod_action *x70_qfn_action_for_setting(unsigned int setting)
{
    int index=index_of(setting);
    const struct x70_qfn_binding *binding;
    if (index<0) return 0;
    binding=bindings[index];
    return binding->choices ? &binding->action : 0;
}
static settings_controls_function_t function_assignments;
static settings_controls_quick_menu_t quick_assignments;
static char function_buffer[512],quick_buffer[512];
#include "x70_function_slots.h"
static x70_action_t *function_slot(unsigned int slot)
{ return x70_qfn_function_slot(&function_assignments,slot); }
static x70_action_t *quick_slot(unsigned int slot)
{
    switch(slot){
    case 0:return &quick_assignments.slot_1;
    case 1:return &quick_assignments.slot_2;
    case 2:return &quick_assignments.slot_3;
    case 3:return &quick_assignments.slot_4;
    case 4:return &quick_assignments.slot_5;
    case 5:return &quick_assignments.slot_6;
    case 6:return &quick_assignments.slot_7;
    case 7:return &quick_assignments.slot_8;
    case 8:return &quick_assignments.slot_9;
    case 9:return &quick_assignments.slot_10;
    case 10:return &quick_assignments.slot_11;
    case 11:return &quick_assignments.slot_12;
    case 12:return &quick_assignments.slot_13;
    case 13:return &quick_assignments.slot_14;
    case 14:return &quick_assignments.slot_15;
    case 15:return &quick_assignments.slot_16;
    default:return 0;
    }
}
static const struct x70_qfn_binding *for_action(x70_action_t action)
{ return action==X70_ACTION_UNSET?0:for_name(x70_action_name(action)); }
void x70_qfn_reload_assignments(void)
{
    unsigned int i;
    for(i=0;i<X70_QFN_BUTTONS;i++){x70_action_t *slot=function_slot(i);const struct x70_qfn_binding *b=slot?for_action(*slot):0;assigned[i]=b && (b->assignments & X70_QFN_ASSIGN_FN)?b:0;}
    for(i=0;i<X70_QFN_TILES;i++){const struct x70_qfn_binding *b=for_action(*quick_slot(i));q_assigned[i]=b && b->choices && (b->assignments & X70_QFN_ASSIGN_Q)?b:0;}
}
static int function_decode(const char *text,int length)
{
    settings_controls_function_t candidate;
    if(json_parse_settings_controls_function_with_len(text,length,&candidate))return -22;
    function_assignments=candidate;x70_qfn_reload_assignments();return 1;
}
static int quick_decode(const char *text,int length)
{
    settings_controls_quick_menu_t candidate;
    if(json_parse_settings_controls_quick_menu_with_len(text,length,&candidate))return -22;
    quick_assignments=candidate;x70_qfn_reload_assignments();return 1;
}
static int function_encode(struct x70_json_writer *writer)
{ return json_emit_settings_controls_function(&function_assignments,0,writer); }
static int quick_encode(struct x70_json_writer *writer)
{ return json_emit_settings_controls_quick_menu(&quick_assignments,0,writer); }
X70_SHARED static struct x70_settings_file function_settings=
    X70_SETTINGS_SECTION("controls.function",function_decode,function_encode,function_buffer,sizeof function_buffer,0);
X70_SHARED static struct x70_settings_file quick_settings=
    X70_SETTINGS_SECTION("controls.quick_menu",quick_decode,quick_encode,quick_buffer,sizeof quick_buffer,0);
/* Registered before stock restores its settings: decoding only stores the
 * assignments and maps the registered bindings; each later registration
 * maps them again (x70_qfn_register). */
static void assignment_boot(void){x70_settings_register(&function_settings,300);x70_settings_register(&quick_settings,300);}
FM_ON(FM_BootSettings, assignment_boot);
static void assignment_save(int is_q,unsigned int slot,const char *name)
{
    x70_action_t *target=is_q?quick_slot(slot):function_slot(slot);
    x70_action_t action=x70_action_from_name(name);
    if(*target==action)return;*target=action;
    FM_NativeSettingsRequestSave(is_q?&quick_settings:&function_settings, 0);
}
static int available(const struct x70_mod_setting *s,unsigned int key)
{
    unsigned int i,count;
    if (s->row_status && s->row_status(s->context)>=2) return 0;
    count=s->count(s->context);
    for (i=0;i<count;++i)
        if (s->key(s->context,i)==key)
            return !s->value_status || s->value_status(s->context,key)<2;
    return 0;
}
static int register_binding(struct x70_qfn_binding *b, unsigned int is_declared)
{
    unsigned int i;
    unsigned int id=b?x70_mod_setting_id_for_owner(b->owner):0;
    const struct x70_mod_setting *s=b?b->setting:0;
    if (!s || session || closing || used==X70_QFN_MAX || b->assignments & ~X70_QFN_ASSIGN_BOTH ||
        (b->tile<X70_QFN_TILES && !(b->assignments & X70_QFN_ASSIGN_Q)) ||
        !b->owner || !b->name || !b->name[0] || !x70_action_from_name(b->name) || for_owner(b->owner) || for_name(b->name) ||
        id<X70_MOD_SETTING_FIRST || id>=X70_MOD_SETTING_LIMIT ||
        b->tile>X70_QFN_NO_TILE || !b->label ||
        (!!b->preview != !!b->restore)) return -1;
    if (b->choices) {
        if ((unsigned int)b->choices->id_8!=id ||
            !b->choices->children_18 || !b->choices->records_1c ||
            !s->current || !s->count || !s->key || !s->resource || !s->apply) return -1;
    } else if (!b->fn_action || b->tile!=X70_QFN_NO_TILE || (b->assignments & X70_QFN_ASSIGN_Q) ||
               b->popup || b->preview || b->restore) return -1;
    for (i=0;i<used;++i)
        if (b->tile<X70_QFN_TILES && bindings[i]->tile==b->tile) return -1;
    b->action.ops=&x70_qfn_action_ops;
    b->action.directional=(unsigned char)!!b->directional;
    binding_ids[used]=id;
    binding_index[id-X70_MOD_SETTING_FIRST]=used+1;
    bindings[used]=b;
    if (is_declared) declared[used >> 5] |= 1u << (used & 31);
    {
        unsigned int bucket = name_bucket(b->name);
        while (name_buckets[bucket]) bucket = (bucket + 1u) % NAME_BUCKETS;
        name_buckets[bucket] = (unsigned short)(used + 1u);
    }
    ++used;
    if (b->choices && (b->assignments & X70_QFN_ASSIGN_Q)) choice_bindings[choice_count++]=b;
    if (b->assignments & X70_QFN_ASSIGN_FN) function_bindings[function_count++]=b;
    if(b->tile<X70_QFN_TILES && *quick_slot(b->tile)==X70_ACTION_UNSET)
        *quick_slot(b->tile)=x70_action_from_name(b->name);
    x70_qfn_reload_assignments();
    return 0;
}
int x70_qfn_register(struct x70_qfn_binding *b)
{ return register_binding(b, 0); }
int x70_qfn_register_declared(struct x70_qfn_binding *b)
{ return register_binding(b, 1); }
unsigned int x70_qfn_binding_count(void)
{ return used; }
const struct x70_qfn_binding *x70_qfn_binding_at(unsigned int index)
{ return index<used ? bindings[index] : 0; }
int x70_qfn_binding_is_declared(unsigned int index)
{ return index<used && (declared[index >> 5] >> (index & 31) & 1u); }
int x70_qfn_current(unsigned int id,unsigned int *key)
{
    int i=index_of(id);
    if (!key || i<0 || !active[i]) return 0;
    *key=staged[i];
    return 1;
}
int x70_qfn_action_preview(uint32_t id,unsigned int *key)
{
    const struct x70_qfn_binding *binding=x70_qfn_binding_for_action(id);
    struct FM_ActionOption option;
    unsigned int index;
    if (!binding || !key || !x70_qfn_current(x70_mod_setting_id_for_owner(binding->owner),&index) ||
        FM_Action_getOption(id,index,&option)!=FM_Result_DONE) return 0;
    *key=option.key;
    return 1;
}
int x70_qfn_apply(unsigned int id,unsigned int key)
{
    int i=index_of(id);
    const struct x70_qfn_binding *b;
    if (i<0 || !active[i]) return 0;
    b=bindings[i];
    if (available(b->setting,key) && staged[i]!=key) {
        staged[i]=key;
        touched[i]=1;
        if (b->preview) b->preview(b->setting->context,key);
    }
    return 1;
}
static void restore(unsigned int i)
{
    const struct x70_qfn_binding *b=bindings[i];
    staged[i]=entry[i];
    if (touched[i] && b->restore) b->restore(b->setting->context,entry[i]);
    touched[i]=0;
}
static int q_contains(unsigned int id)
{
    unsigned int i;
    for (i=0;i<X70_QFN_TILES;++i)
        if (q_assigned[i] && x70_mod_setting_id_for_owner(q_assigned[i]->owner)==id) return 1;
    for (i=0;i<replacement_count;++i)
        if (x70_mod_setting_id_for_owner(replacement_bindings[i]->owner)==id) break;
    if (i<replacement_count) for (i=0;i<X70_QFN_TILES;++i)
        if ((unsigned int)x70_qfn_q_layout_read(native_q_slot_settings[i],0)==id) return 1;
    return 0;
}
int x70_qfn_context(unsigned int stage,unsigned int menu,unsigned int kind,
                     unsigned int setting,int accept)
{
    unsigned int i,owns=0,committed=0;
    if (stage==2 && menu==QFN_NATIVE_Q_SCENE) q_assignment_editing=0;
    if (stage==1) {
        if (session || closing || menu<QFN_NATIVE_FN_POPUP_MIN_ROOT || menu>QFN_NATIVE_Q_SCENE ||
            (menu!=QFN_NATIVE_Q_SCENE && index_of(setting)<0)) return 0;
        for (i=0;i<used;++i) if (menu!=QFN_NATIVE_Q_SCENE || q_contains(x70_mod_setting_id_for_owner(bindings[i]->owner))) owns=1;
        if (!owns) return 0;
        session=menu+1;
        for (i=0;i<used;++i) {
            const struct x70_qfn_binding *b=bindings[i];
            unsigned int id=x70_mod_setting_id_for_owner(b->owner);
            if (b->choices && ((menu==QFN_NATIVE_Q_SCENE && q_contains(id)) ||
                (menu!=QFN_NATIVE_Q_SCENE && (!b->fn_action || b==explicit_picker) && id==setting))) {
                entry[i]=staged[i]=b->setting->current(b->setting->context);
                active[i]=1;
                touched[i]=0;
            }
        }
    } else if (stage==2 && session && session==menu+1) {
        const struct x70_qfn_binding *picker=explicit_picker;
        void (*notify)(const struct x70_qfn_binding *, unsigned int)=picker_committed;
        /* End ownership before calling a commit callback: reentrant direct
         * Apply must not start staging inside the completed transaction. */
        session=0;
        q_assignment_editing=0;
        explicit_picker=0;
        picker_committed=0;
        closing=1;
        accepting=accept && kind!=X70_MENU_CODE(0x1c) && kind!=X70_MENU_CODE(0x1e);
        for (i=0;i<used;++i) if (active[i]) {
            const struct x70_qfn_binding *b=bindings[i];
            active[i]=0;
            if (accept && kind!=X70_MENU_CODE(0x1c) && kind!=X70_MENU_CODE(0x1e) &&
                staged[i]!=entry[i] && available(b->setting,staged[i])) {
                b->setting->apply(b->setting->context,staged[i]);
                if (b==picker && notify) notify(b,staged[i]);
                committed=1;
            }
            else restore(i);
            touched[i]=0;
        }
        closing=0;
        accepting=0;
    }
    return committed;
}
int x70_qfn_accepting(void) { return accepting; }
void x70_qfn_snapshot(unsigned int action,unsigned int setting)
{
    unsigned int i;
    if (action!=0x51 || !session) return;
    for (i=0;i<used;++i)
        if (active[i] && (!setting || x70_mod_setting_id_for_owner(bindings[i]->owner)==setting)) restore(i);
}
static int fn_popup_valid(const struct x70_qfn_binding *b)
{
    unsigned int id=b?x70_mod_setting_id_for_owner(b->owner):0;
    return id && b->popup && (unsigned int)b->popup->id_8==id &&
        b->popup->index_0!=QFN_NATIVE_Q_SCENE && b->popup->children_18 && b->popup->records_1c;
}
static int fn_valid(const struct x70_qfn_binding *b)
{
    return b && (b->fn_action || fn_popup_valid(b));
}
static int fn_available(const struct x70_qfn_binding *b)
{
    return fn_valid(b) &&
        (!b->setting->row_status || b->setting->row_status(b->setting->context)<2);
}
/* Frontend-only receiver: the real alias header and backend id remain intact.
 * A cached alias after BACK, an unavailable row or another active popup does
 * not authorize presenting the declaration as a native Fn screen. */
const struct x70_qfn_binding *x70_qfn_fn_active_binding(void)
{
    int i;
    if (!cursor_active() || menu_cursor.node_0 != &x70_qfn_fn_view ||
        x70_qfn_fn_view.index_0 != FN_VIEW_MENU || x70_qfn_fn_view.value_20 != FN_VIEW_MENU)
        return 0;
    i = index_of(x70_qfn_fn_view.id_8);
    return i >= 0 && (!bindings[i]->fn_action || bindings[i]==explicit_picker) && fn_available(bindings[i]) ? bindings[i] : 0;
}
static int assign(unsigned int button,const void *owner,int persist)
{
    const struct x70_qfn_binding *b=for_owner(owner);
    if (button>=X70_QFN_BUTTONS || !function_slot(button) || session || closing || (owner && (!fn_available(b) || !(b->assignments & X70_QFN_ASSIGN_FN)))) return -1;
    assigned[button]=b;
    if (persist) assignment_save(0,button,b?b->name:0);
    return 0;
}
int x70_qfn_assign(unsigned int button,const void *owner) { return assign(button,owner,1); }
int x70_qfn_assign_volatile(unsigned int button,const void *owner) { return assign(button,owner,0); }
const void *x70_qfn_assigned(unsigned int button)
{
    return button<X70_QFN_BUTTONS && assigned[button] ? assigned[button]->owner : 0;
}
int x70_qfn_assign_name(unsigned int button,const char *name)
{
    const struct x70_qfn_binding *b=for_name(name);
    return name && !b ? -1 : x70_qfn_assign(button,b?b->owner:0);
}
const char *x70_qfn_assigned_name(unsigned int button)
{
    return button<X70_QFN_BUTTONS && assigned[button] ? assigned[button]->name : 0;
}

static int can_open_picker(const struct x70_qfn_binding *b)
{
    return !session && !closing && !menu_cursor.active_1368 &&
        b && b->choices && fn_popup_valid(b) && fn_available(b) && for_owner(b->owner) == b;
}

int FM_QFn_beginDirectPicker(const struct x70_qfn_binding *b,
    void (*committed)(const struct x70_qfn_binding *, unsigned int))
{
    if (!can_open_picker(b)) return -1;
    const unsigned int setting = x70_mod_setting_id_for_owner(b->owner);
    explicit_picker = b;
    picker_committed = committed;
    x70_qfn_context(1, FN_VIEW_MENU, X70_MENU_CODE(0x1f), setting, 0);
    if (session == FN_VIEW_MENU + 1) return 0;
    explicit_picker = 0;
    picker_committed = 0;
    return -1;
}

void FM_QFn_endDirectPicker(int accept)
{
    if (session == FN_VIEW_MENU + 1 && explicit_picker)
        x70_qfn_context(2, FN_VIEW_MENU, X70_MENU_CODE(0x1f),
            x70_mod_setting_id_for_owner(explicit_picker->owner), accept);
}

int x70_qfn_open_picker(const struct x70_qfn_binding *b,
    void (*committed)(const struct x70_qfn_binding *, unsigned int))
{
    int result;
    extern int x70_qfn_fn_frontend_prepare(const struct x70_qfn_binding *) __attribute__((weak));
    extern int x70_qfn_native_open_picker(unsigned int) __attribute__((weak));
    if (!can_open_picker(b)) return -1;
    if (FM_QFn_openDirectPicker) return FM_QFn_openDirectPicker(b, committed);
    if (!x70_qfn_native_open_picker) return -95;
    if (x70_qfn_fn_frontend_prepare && x70_qfn_fn_frontend_prepare(b)) return -1;
    explicit_picker = b;
    picker_committed = committed;
    x70_qfn_fn_view = *b->popup;
    x70_qfn_fn_view.index_0 = FN_VIEW_MENU;
    x70_qfn_fn_view.value_20 = FN_VIEW_MENU;
    x70_qfn_fn_view.value_4 = 4;
    x70_qfn_fn_view.parent_14 = 0;
    menu_tree_roots[FN_VIEW_MENU] = &x70_qfn_fn_view;
    result = x70_qfn_native_open_picker(FN_VIEW_MENU);
    if (result < 0) {
        explicit_picker = 0;
        picker_committed = 0;
    }
    return result;
}
int x70_qfn_fn_assignment_read(int setting,int image)
{
    extern int x70_qfn_fn_frontend_prepare(const struct x70_qfn_binding *) __attribute__((weak));
    unsigned int id=0;
    const struct x70_qfn_binding *b=0;
    fn_request_binding=0;
    if (!session) explicit_picker=0;
    if (!image && setting>=QFN_NATIVE_FN_SETTING && setting<QFN_NATIVE_FN_SETTING+QFN_NATIVE_FN_BUTTONS) b=assigned[setting-QFN_NATIVE_FN_SETTING];
    if (!b && !image && replacement_count && setting>=QFN_NATIVE_FN_SETTING &&
        setting<QFN_NATIVE_FN_SETTING+QFN_NATIVE_FN_BUTTONS)
        b=for_stock_fn(ui_setting_get_current_profile_value_forward(setting,image));
    if (fn_available(b) && b->fn_action) {
        fn_request_binding=b;
        return x70_mod_setting_id_for_owner(b->owner);
    }
    if (FM_QFn_openDirectPicker && fn_available(b)) {
        fn_request_binding=b;
        return x70_mod_setting_id_for_owner(b->owner);
    }
    if (fn_available(b) && (!x70_qfn_fn_frontend_prepare || !x70_qfn_fn_frontend_prepare(b))) {
        id=x70_mod_setting_id_for_owner(b->owner);
        x70_qfn_fn_view=*b->popup;
        /* Stock looks the report's index back up in menu_tree_roots. This
         * alias occupies the Fn root, not the ordinary popup's root. */
        x70_qfn_fn_view.index_0=FN_VIEW_MENU;
        x70_qfn_fn_view.value_20=FN_VIEW_MENU; /* stock cursor/report render root */
        /* Ordinary declaration popups are STD (0) and rely on sharing
         * their parent index. A standalone Fn option uses native type 4. */
        x70_qfn_fn_view.value_4=4;
        x70_qfn_fn_view.parent_14=0; /* native Fn roots have no list parent */
        fn_request_binding=b;
    }
    return id ? id : ui_setting_get_current_profile_value_forward(setting,image);
}
void x70_qfn_fn_request(int stock_menu)
{
    const struct x70_qfn_binding *b=fn_request_binding;
    fn_request_binding=0;
    if (b && b->fn_action) {
        /* Consume before the callback. Repeated queries have no effects;
         * the stock activation request is the sole action boundary. */
        if (!session && !closing && fn_available(b)) b->fn_action(b->setting->context);
        return;
    }
    if (b && FM_QFn_openDirectPicker) {
        FM_QFn_openDirectPicker(b, 0);
        return;
    }
    if (b && x70_qfn_fn_view.id_8==x70_mod_setting_id_for_owner(b->owner)) {
        if (cursor_active()) return;
        menu_tree_roots[FN_VIEW_MENU] = &x70_qfn_fn_view;
        stock_menu=FN_VIEW_MENU;
    }
    ui_request_execution1f_kind1_value(stock_menu);
}
/* Eligibility first reads the persisted operation, then converts it to the
 * assignment-list key. Override that lookup with the mod-only appended key;
 * stock retains all common eligibility checks and its generic extended-kind
 * branch. This key is native view data, never a stored operation value. */
int x70_qfn_fn_kind(int table,int value,int from,int to)
{
    unsigned int button=fn_button();
    const struct x70_qfn_binding *b=button<X70_QFN_BUTTONS?assigned[button]:0;
    if (!b && table==QFN_NATIVE_FN_SETTING && from==1 && !to) b=for_stock_fn(value);
    if (table==QFN_NATIVE_FN_SETTING && from==1 && !to && fn_available(b))
        return x70_qfn_fn_key(FN_STOCK_CODE_COUNT,b->owner);
    return uicom_map_setting_code(table,value,from,to);
}
FM_HOOK_CALL(ui_state_008e_event_2a_state_0_00fe1aec_helper_2,uicom_map_setting_code,1,x70_qfn_fn_kind);
/* Stock eligibility/action policy still runs. Its hard-coded switch cannot
 * decode a mod token, so its native option request gets the resolved view. */
FM_HOOK_CALL(ui_apply_setting_from_selector,ui_setting_get_current_profile_value_forward,1,x70_qfn_fn_assignment_read);
FM_HOOK_CALL(ui_apply_selected_record_color_effect,ui_setting_get_current_profile_value_forward,1,x70_qfn_fn_assignment_read);
FM_HOOK_CALL(ui_apply_selected_record_color_effect,ui_request_execution1f_kind1_value,1,x70_qfn_fn_request);
static int child_count(const x70_qfn_node *stock,unsigned int capacity)
{
    unsigned int i;
    if (!stock || !stock->children_18 || !stock->records_1c || !capacity) return -1;
    for (i=0;i<capacity;++i)
        if (stock->children_18[i].key==X70_QFN_CHILD_END_KEY) return i;
    return -1;
}
unsigned int x70_qfn_fn_key(unsigned int code_count,const void *owner)
{
    unsigned int i;
    for (i=0;i<function_count;++i) if (function_bindings[i]->owner==owner) return code_count+i;
    return X70_MOD_VALUE_NONE;
}
static const struct x70_qfn_binding *q_binding(unsigned int index)
{ return index < choice_count ? choice_bindings[index] : 0; }
static unsigned int q_count(void)
{ return choice_count; }
unsigned int x70_qfn_q_key(unsigned int code_count,const void *owner)
{
    unsigned int i;
    const struct x70_qfn_binding *b;
    for (i=0;(b=q_binding(i));++i) if (b->owner==owner) return code_count+i;
    return X70_MOD_VALUE_NONE;
}
/* Stock setting 5 owns the operation-code catalog. Its availability switch
 * cannot classify appended declaration keys; answer only emitted entries. */
int x70_qfn_catalog_availability(unsigned int parent,unsigned int key,int *status)
{
    const struct x70_qfn_binding *binding;
    if (parent!=5) return 0;
    if (key<q_catalog_code_count) {
        binding=replaced_choice(parent,key);
        /* A replacement hidden with its feature gives stock's entry back. */
        if (!binding || (binding->setting->row_status &&
            binding->setting->row_status(binding->setting->context)>=2)) return 0;
        *status=X70_QFN_CHILD_HIDDEN;
        return 1;
    }
    if (key-q_catalog_code_count>=q_catalog_size) return 0;
    binding=q_binding(key-q_catalog_code_count);
    if (!binding) return 0;
    *status=binding->setting->row_status ? binding->setting->row_status(binding->setting->context) : 0;
    return 1;
}
int x70_qfn_q_codes(const struct s4_setting_code_row *stock,unsigned int count,
                    struct s4_setting_code_row *out,unsigned int capacity)
{
    unsigned int i,j,total=q_count();
    if (session || closing || !stock || !out || count+total>=capacity ||
        stock[count].values[0]!=0xffff || stock[count].values[1]!=0xffff ||
        stock[count].values[2]!=0xffff) return -1;
    for (j=0;j<total;++j) {
        unsigned int id=x70_mod_setting_id_for_owner(q_binding(j)->owner);
        for (i=0;i<count;++i)
            if ((unsigned int)stock[i].values[0]==id) return -1;
    }
    for (i=0;i<count;++i) out[i]=stock[i];
    for (j=0;j<total;++j,++i) {
        out[i].values[0]=x70_mod_setting_id_for_owner(q_binding(j)->owner);
        out[i].values[1]=out[i].values[2]=out[i].reserved=X70_MOD_VALUE_NONE;
    }
    out[i]=stock[count];
    return i;
}
int x70_qfn_q_catalog(const x70_qfn_node *stock,unsigned int code_count,
                      x70_qfn_child *children,x70_qfn_record *records,
                      unsigned int capacity)
{
    int count=child_count(stock,capacity);
    unsigned int i,j,total=q_count();
    if (session || closing || !children || !records || count<0 ||
        (unsigned int)count+total>=capacity) return -1;
    for (i=0;i<(unsigned int)count;++i) for (j=0;j<total;++j)
        if ((unsigned int)stock->children_18[i].key==code_count+j) return -1;
    for (i=0;i<(unsigned int)count;++i) {
        const x70_qfn_node *node=stock->children_18[i].node;
        const struct x70_qfn_binding *replacement=node?for_stock(node->id_8):0;
        children[i]=stock->children_18[i];records[i]=stock->records_1c[i];
        /* Q layout stores an operation code, not the child's setting ID.
         * Resolve through the original native catalog and code table. */
        if (replacement) for (j=0;j<replacement_count;++j)
            if (replacement_bindings[j]==replacement) {
                replacement_q_operations[j]=uicom_map_setting_code(5,children[i].key,0,1);
                replacement_q_keys[j]=children[i].key;
            }
    }
    for (j=0;j<total;++j,++i) {
        const struct x70_qfn_binding *b=q_binding(j);
        unsigned int k;
        children[i].key=code_count+j;
        children[i].node=(x70_qfn_node *)b->choices;
        for (k=0;k<8;++k) records[i].word[k]=0;
        records[i].word[0]=records[i].word[1]=b->q_title_resource ? b->q_title_resource : b->label;
    }
    children[i].key=X70_QFN_CHILD_END_KEY;children[i].node=0;
    q_catalog_code_count=code_count;q_catalog_size=total;
    return i;
}
int x70_qfn_q_edit_begin(void)
{
    if (closing || q_assignment_editing || (session && session!=0xadu+1u)) return -1;
    q_assignment_editing=1;
    return 0;
}
void x70_qfn_q_edit_end(void) { q_assignment_editing=0; }
int x70_qfn_q_assign(unsigned int tile,const void *owner)
{
    const struct x70_qfn_binding *b=for_owner(owner);
    if (tile>=X70_QFN_TILES || (session && (!q_assignment_editing || session!=0xadu+1u)) || closing || (owner &&
        (!b || !b->choices || !(b->assignments & X70_QFN_ASSIGN_Q) || (b->setting->row_status && b->setting->row_status(b->setting->context)>=2)))) return -1;
    if (q_assignment_editing && b) {
        int index=index_of(x70_mod_setting_id_for_owner(owner));
        if (index<0) return -1;
        /* Native-only layouts need no receiver until their first mod choice.
         * Keep old entries too: a removed tile can still have a value preview. */
        if (!session) session=0xadu+1u;
        if (!active[index]) {
            entry[index]=staged[index]=b->setting->current(b->setting->context);
            active[index]=1;
            touched[index]=0;
        }
    }
    q_assigned[tile]=b;
    assignment_save(1,tile,b?b->name:0);
    return 0;
}
const void *x70_qfn_q_assigned(unsigned int tile)
{
    return tile<X70_QFN_TILES && q_assigned[tile] ? q_assigned[tile]->owner : 0;
}
int x70_qfn_q_assign_name(unsigned int tile,const char *name)
{
    const struct x70_qfn_binding *b=for_name(name);
    return name && !b ? -1 : x70_qfn_q_assign(tile,b?b->owner:0);
}
const char *x70_qfn_q_assigned_name(unsigned int tile)
{
    return tile<X70_QFN_TILES && q_assigned[tile] ? q_assigned[tile]->name : 0;
}
int x70_qfn_q_layout_read(int setting,int image)
{
    unsigned int id=0,tile;
    if (!image) for (tile=0;tile<X70_QFN_TILES;++tile) if (native_q_slot_settings[tile]==(unsigned int)setting) {
        const struct x70_qfn_binding *binding=q_assigned[tile];
        if (!binding && replacement_count)
            binding=for_stock_q(ui_setting_get_current_profile_value_forward(setting,image));
        if (binding && binding->choices && (!binding->setting->row_status ||
            binding->setting->row_status(binding->setting->context)<2))
            id=x70_mod_setting_id_for_owner(binding->owner);
        break;
    }
    return id ? id : ui_setting_get_current_profile_value_forward(setting,image);
}
FM_HOOK_CALL(ui_rebuild_custom_setting_menu,ui_setting_get_current_profile_value_forward,1,x70_qfn_q_layout_read);

int x70_qfn_choice_records(unsigned int id,x70_qfn_record *records,unsigned int capacity)
{
    int index=index_of(id);
    unsigned int i,j,count;
    const struct x70_mod_setting *s;
    if (session || closing || index<0 || !bindings[index]->choices || !records) return -1;
    s=bindings[index]->setting;
    count=s->count(s->context);
    if (count>capacity) return -1;
    for (i=0;i<count;++i) {
        records[i].word[0]=s->resource(s->context,i);
        for (j=1;j<8;++j) records[i].word[j]=0;
        if (bindings[index]->q_value_extra)
            records[i].word[1]=bindings[index]->q_value_extra(s->context,i);
    }
    return count;
}
static void fn_choice(unsigned int key,const struct x70_qfn_binding *binding,
    x70_qfn_child *child,x70_qfn_record *record)
{
    unsigned int k;
    child->key=key;
    child->node=0;
    for (k=0;k<8;++k) record->word[k]=0;
    /* Fn's stock records use word 0 for the icon, word 1 for the name. */
    record->word[0]=binding->menu_icon;
    record->word[1]=binding->assignment_label ? binding->assignment_label : binding->label;
}
int x70_qfn_fn_choices(const x70_qfn_node *stock,unsigned int code_count,x70_qfn_child *children,
                       x70_qfn_record *records,unsigned int capacity)
{
    int count=child_count(stock,capacity);
    unsigned int i,j,k;
    if (session || closing || !children || !records || count<0 || (unsigned int)count+function_count>=capacity) return -1;
    for (i=0;i<(unsigned int)count;++i) for (j=0;j<function_count;++j)
        if ((unsigned int)stock->children_18[i].key==code_count+j) return -1;
    for (j=0;j<function_count;++j) if (function_bindings[j]->fn_after_key) {
        for (k=0;k<(unsigned int)count;++k)
            if ((unsigned int)stock->children_18[k].key+1==function_bindings[j]->fn_after_key) break;
        if (k==(unsigned int)count) return -1;
    }
    i=0;
    for (k=0;k<(unsigned int)count;++k) {
        children[i]=stock->children_18[k];
        records[i++]=stock->records_1c[k];
        for (j=0;j<function_count;++j) {
            if (function_bindings[j]->fn_after_key!=(unsigned int)stock->children_18[k].key+1) continue;
            fn_choice(code_count+j,function_bindings[j],&children[i],&records[i]);
            ++i;
        }
    }
    for (j=0;j<function_count;++j) if (!function_bindings[j]->fn_after_key) {
        fn_choice(code_count+j,function_bindings[j],&children[i],&records[i]);
        ++i;
    }
    children[i].key=X70_QFN_CHILD_END_KEY;
    children[i].node=0;
    return i;
}

static unsigned int fn_button(void)
{
    unsigned int operation = FM_StockSettingsExr2_fnButton();
    return (unsigned int)ui_map_direction_notification_code(operation) - QFN_NATIVE_FN_SETTING;
}
static unsigned int fn_list_current(void *context)
{
    struct x70_qfn_fn_assignment_view *v=context;
    const void *owner=x70_qfn_assigned(fn_button());
    unsigned int key;
    const struct x70_qfn_binding *replacement;
    if (owner) return x70_qfn_fn_key(v->code_count,owner);
    key=ui_setting_current_value(v->stock->id_8);
    replacement=replaced_fn_choice(v->stock->id_8,key);
    return replacement ?
        x70_qfn_fn_key(v->code_count,replacement->owner) : key;
}
static unsigned int fn_list_count(void *context)
{
    return ((struct x70_qfn_fn_assignment_view *)context)->count;
}
static unsigned int fn_list_key(void *context,unsigned int i)
{
    return ((struct x70_qfn_fn_assignment_view *)context)->children[i].key;
}
static unsigned int fn_list_resource(void *context,unsigned int i)
{
    return ((struct x70_qfn_fn_assignment_view *)context)->records[i].word[1];
}
static int fn_list_status(void *context,unsigned int key)
{
    struct x70_qfn_fn_assignment_view *v=context;
    unsigned int i=key-v->code_count;
    if (key<v->code_count) return replaced_fn_choice(v->stock->id_8,key) ?
        X70_QFN_CHILD_HIDDEN : ui_setting_availability(v->stock->id_8,key);
    if (i>=function_count || !fn_valid(function_bindings[i])) return X70_QFN_CHILD_HIDDEN;
    return function_bindings[i]->setting->row_status ? function_bindings[i]->setting->row_status(function_bindings[i]->setting->context) : 0;
}
static void fn_list_apply(void *context,unsigned int key)
{
    struct x70_qfn_fn_assignment_view *v=context;
    unsigned int i=key-v->code_count,button=fn_button();
    if (button>=X70_QFN_BUTTONS || fn_list_status(context,key)>=2) return;
    if (key>=v->code_count) {
        if (i<function_count) x70_qfn_assign(button,function_bindings[i]->owner);
    } else {
        /* Only native accepted ordinary operations enter stock's converter
         * and writer. A mod assignment never calls either writer. */
        x70_qfn_assign(button,0);
        ui_apply_setting(v->stock->id_8,key);
    }
}
int x70_qfn_fn_assignment_view(struct x70_qfn_fn_assignment_view *v,
    const x70_qfn_node *stock,x70_qfn_node *node,
    x70_qfn_child *children,x70_qfn_record *records,
    unsigned int capacity,unsigned int code_count)
{
    int count;
    if (!v || !node || v->state.setting || session || closing) return -1;
    count=x70_qfn_fn_choices(stock,code_count,children,records,capacity);
    if (count<0) return -1;
    v->stock=stock;v->node=node;v->children=children;v->records=records;
    v->count=count;v->stock_count=count-function_count;v->code_count=code_count;
    v->setting.id=0;
    v->setting.parent_setting=X70_MOD_SETTING_LIMIT;
    v->setting.row_key=X70_MOD_VALUE_NONE;
    v->setting.context=v;
    v->setting.current=fn_list_current;v->setting.count=fn_list_count;
    v->setting.key=fn_list_key;v->setting.resource=fn_list_resource;
    v->setting.value_status=fn_list_status;v->setting.apply=fn_list_apply;
    v->setting.native_transaction=(struct x70_mod_setting_native_transaction){
        .owner=X70_MOD_SETTING_STAGED_STOCK,
        .setting={.value=(unsigned int)stock->id_8},.key_limit={.value=code_count}
    };
    if ((x70_mod_setting_register)(&v->setting,&v->state,v)) return -1;
    *node=*stock;
    node->id_8=x70_mod_setting_id_for_owner(v);
    node->children_18=children;node->records_1c=records;
    return count;
}

/* Q assignment popups use the same settings transaction foundation as Fn.
 * Their private setting IDs cannot enter a stock profile writer. */
static unsigned int q_list_current(void *context)
{
    struct x70_qfn_q_assignment_view *v=context;
    const void *owner=x70_qfn_q_assigned(v->tile);
    unsigned int key;
    const struct x70_qfn_binding *replacement;
    if (owner) return x70_qfn_q_key(v->code_count,owner);
    key=ui_setting_current_value(v->stock->id_8);
    replacement=replaced_choice(v->stock->id_8,key);
    return replacement ?
        x70_qfn_q_key(v->code_count,replacement->owner) : key;
}
const struct x70_qfn_binding *x70_qfn_q_assignment_binding(
    const struct x70_qfn_q_assignment_view *v, unsigned int key)
{
    return key < v->code_count ? replaced_choice(v->stock->id_8, key) :
        q_binding(key - v->code_count);
}
unsigned int x70_qfn_q_assignment_tile_resource(const struct x70_qfn_q_assignment_view *v,unsigned int key)
{
    const struct x70_qfn_binding *b;
    const struct x70_mod_setting *s;
    unsigned int i,current,resource;
    if (key<v->code_count || !(b=q_binding(key-v->code_count))) return 0;
    s=b->setting;
    current=s->current(s->context);
    for (i=0;i<s->count(s->context);++i)
        if (s->key(s->context,i)==current && (resource=s->resource(s->context,i))) return resource;
    return b->menu_icon ? b->menu_icon : b->label;
}
static unsigned int q_list_count(void *context)
{ return ((struct x70_qfn_q_assignment_view *)context)->count; }
static unsigned int q_list_key(void *context,unsigned int i)
{ return ((struct x70_qfn_q_assignment_view *)context)->children[i].key; }
static unsigned int q_list_resource(void *context,unsigned int i)
{ return ((struct x70_qfn_q_assignment_view *)context)->records[i].word[1]; }
static int q_list_status(void *context,unsigned int key)
{
    struct x70_qfn_q_assignment_view *v=context;
    const struct x70_qfn_binding *b;
    if (key<v->code_count) return replaced_choice(v->stock->id_8,key) ?
        X70_QFN_CHILD_HIDDEN : ui_setting_availability(v->stock->id_8,key);
    b=q_binding(key-v->code_count);
    return !b ? X70_QFN_CHILD_HIDDEN : b->setting->row_status ? b->setting->row_status(b->setting->context) : 0;
}
static void q_list_apply(void *context,unsigned int key)
{
    struct x70_qfn_q_assignment_view *v=context;
    const struct x70_qfn_binding *b;
    if (q_list_status(context,key)>=2) return;
    if (key>=v->code_count) {
        b=q_binding(key-v->code_count);
        x70_qfn_q_assign(v->tile,b->owner);
    } else {
        x70_qfn_q_assign(v->tile,0);
        ui_apply_setting(v->stock->id_8,key);
    }
}
int x70_qfn_q_assignment_view(struct x70_qfn_q_assignment_view *v,
    const x70_qfn_node *stock,x70_qfn_node *node,
    x70_qfn_child *children,x70_qfn_record *records,
    unsigned int capacity,unsigned int code_count,unsigned int tile)
{
    int count=child_count(stock,capacity);
    unsigned int i,j,total=q_count();
    if (!v || !node || !children || !records || session || closing ||
        tile>=X70_QFN_TILES || count<0 || (unsigned int)count+total>=capacity) return -1;
    if (v->state.setting && (v->tile!=tile || v->stock!=stock)) return -1;
    for (i=0;i<(unsigned int)count;++i)
        if ((unsigned int)stock->children_18[i].key>=code_count) return -1;
    for (i=0;i<(unsigned int)count;++i) {
        children[i]=stock->children_18[i];records[i]=stock->records_1c[i];
    }
    for (j=0;j<total;++j,++i) {
        const struct x70_qfn_binding *binding=q_binding(j);
        unsigned int k;
        children[i].key=code_count+j;children[i].node=0;
        for (k=0;k<8;++k) records[i].word[k]=0;
        records[i].word[0]=binding->menu_icon;
        records[i].word[1]=binding->assignment_label ? binding->assignment_label : binding->label;
        /* The editor grid reads word 4, independently of the popup's icon
         * and label in words 0/1. Zero is stock's empty white tile. */
        records[i].word[4]=binding->menu_icon ? binding->menu_icon : binding->label;
    }
    children[i].key=X70_QFN_CHILD_END_KEY;children[i].node=0;
    v->stock=stock;v->children=children;v->records=records;
    v->tile=tile;v->count=i;v->code_count=code_count;
    if (!v->state.setting) {
        v->setting=(struct x70_mod_setting){
            .parent_setting=X70_MOD_SETTING_LIMIT,.row_key=X70_MOD_VALUE_NONE,.context=v,
            .current=q_list_current,.count=q_list_count,.key=q_list_key,.resource=q_list_resource,
            .value_status=q_list_status,.apply=q_list_apply,
            .native_transaction={
                .owner=X70_MOD_SETTING_STAGED_STOCK,
                .setting={.value=(unsigned int)stock->id_8},.key_limit={.value=code_count}
            }
        };
        if ((x70_mod_setting_register)(&v->setting,&v->state,v)) return -1;
    }
    *node=*stock;
    node->id_8=x70_mod_setting_id_for_owner(v);
    node->children_18=children;node->records_1c=records;
    return i;
}
