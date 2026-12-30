/* Fn receivers use action ids; their native popup storage follows declarations. */
#include "api.h"
#include "fm_action.h"
#include "x70mod.h"
#include "fm_event.h"
#include "fm_menu_events.h"
#include "fm_action_declarations.h"
#include "x70_mod_setting_choices.h"
#include "x70_qfn.h"
#include "qfn_native_target.h"
#if X70_MENU_NODE_BYTES == 0x24
#include "ui/core/ui_core_frame_state.h"
#else
extern struct x70_menu_node *menu_tree_roots[];
#endif
X70_QFN_TREE_ASSERT_LAYOUT();

#if FM_MOD_ASSIGNABLE_COUNT
struct x70_qfn_action_binding;
struct action_option_text {
    struct x70_text_resource resource;
    struct x70_qfn_action_binding *binding;
    unsigned int index, key, q_artwork;
    struct FM_Text caption;
};
struct x70_qfn_action_binding {
    FM_ActionId id;
    unsigned int capacity, filled, revision;
    unsigned int current_key, current_index, current_valid;
    unsigned int badge;             /* drawn left of every option's Q picture, or 0 */
    struct x70_text_resource label;
    struct x70_text_resource assignment_label;
    struct x70_text_resource q_title;
    struct FM_Text caption;
    struct x70_mod_setting committed;
    struct x70_mod_setting_state state;
    struct x70_qfn_binding binding;
    x70_qfn_node popup;
    x70_qfn_node q_choices;
    x70_qfn_child *children;
    x70_qfn_record *records;
    x70_qfn_record *q_records;
    struct action_option_text *options;
};
#define BINDING_METADATA(name, number, assign, capacity) \
    static const unsigned int metadata_##name[5] \
        __attribute__((used,aligned(4),section(".x70mod.qfn_action_bindings"))) = { \
            (unsigned int)&action_##name, (unsigned int)&action_##name.binding, \
            number, assign, capacity };
#define COMMAND(name, number, assign, after) \
    static X70_SHARED struct x70_qfn_action_binding action_##name = { \
        .id=number, .binding.fn_after_key=after }; \
    BINDING_METADATA(name, number, assign, 0)
#define FN_CHOICES(name, number, assign, limit, after) \
    static X70_SHARED struct action_option_text text_##name[limit]; \
    static X70_SHARED x70_qfn_child children_##name[limit+2]; \
    static X70_SHARED x70_qfn_record records_##name[limit+1]; \
    static const unsigned int rows_##name \
        __attribute__((used,section(".x70mod.qfn_action_rows"))) = limit; \
    static X70_SHARED struct x70_qfn_action_binding action_##name = { \
        .id=number, .capacity=limit, .options=text_##name, \
        .children=children_##name, .records=records_##name, \
        .binding.fn_after_key=after }; \
    BINDING_METADATA(name, number, assign, limit)
#define Q_CHOICES(name, number, assign, limit, after) \
    static X70_SHARED struct action_option_text text_##name[limit]; \
    static X70_SHARED x70_qfn_child children_##name[limit+2]; \
    static X70_SHARED x70_qfn_record q_records_##name[limit+1]; \
    static const unsigned int rows_##name \
        __attribute__((used,section(".x70mod.qfn_action_rows"))) = limit; \
    static X70_SHARED struct x70_qfn_action_binding action_##name = { \
        .id=number, .capacity=limit, .options=text_##name, \
        .children=children_##name, .q_records=q_records_##name, \
        .binding.fn_after_key=after }; \
    BINDING_METADATA(name, number, assign, limit)
#define QFN_CHOICES(name, number, assign, limit, after) \
    static X70_SHARED struct action_option_text text_##name[limit]; \
    static X70_SHARED x70_qfn_child children_##name[limit+2]; \
    static X70_SHARED x70_qfn_record records_##name[limit+1], q_records_##name[limit+1]; \
    static const unsigned int rows_##name \
        __attribute__((used,section(".x70mod.qfn_action_rows"))) = limit; \
    static X70_SHARED struct x70_qfn_action_binding action_##name = { \
        .id=number, .capacity=limit, .options=text_##name, \
        .children=children_##name, .records=records_##name, .q_records=q_records_##name, \
        .binding.fn_after_key=after }; \
    BINDING_METADATA(name, number, assign, limit)
FM_MOD_QFN_BINDINGS(COMMAND, FN_CHOICES, Q_CHOICES, QFN_CHOICES)
#undef COMMAND
#undef FN_CHOICES
#undef Q_CHOICES
#undef QFN_CHOICES
#undef BINDING_METADATA
#define COMMAND(name, number, assign, after) &action_##name,
#define FN_CHOICES(name, number, assign, limit, after) &action_##name,
#define Q_CHOICES(name, number, assign, limit, after) &action_##name,
#define QFN_CHOICES(name, number, assign, limit, after) &action_##name,
static struct x70_qfn_action_binding *const bindings[] = {
    FM_MOD_QFN_BINDINGS(COMMAND, FN_CHOICES, Q_CHOICES, QFN_CHOICES)
};
#undef COMMAND
#undef FN_CHOICES
#undef Q_CHOICES
#undef QFN_CHOICES

static X70_SHARED volatile unsigned int action_menu_revision;
static void action_menu_changed(void) { ++action_menu_revision; }
FM_ON(FM_MenuChanged, action_menu_changed);

static const char *text(const struct FM_Text *caption)
{ return caption->resource ? x70_resource_caption(caption->resource,1) : caption->utf8; }
static const char *action_text(struct x70_qfn_action_binding *b)
{
    struct FM_Action action;
    if (FM_Action_get(b->id,&action)!=FM_Result_DONE) return "";
    b->caption=action.label;
    return text(&b->caption);
}
static const char *label_text(const struct x70_text_resource *resource)
{
    struct x70_qfn_action_binding *b=(void *)((char *)resource-__builtin_offsetof(struct x70_qfn_action_binding,label));
    return action_text(b);
}
static const char *assignment_label_text(const struct x70_text_resource *resource)
{
    struct x70_qfn_action_binding *b=(void *)((char *)resource-__builtin_offsetof(struct x70_qfn_action_binding,assignment_label));
    return action_text(b);
}
static const char *q_title_text(const struct x70_text_resource *resource)
{
    struct x70_qfn_action_binding *b=(void *)((char *)resource-__builtin_offsetof(struct x70_qfn_action_binding,q_title));
    return action_text(b);
}
static const char *option_text(const struct x70_text_resource *resource)
{
    struct action_option_text *t=(void *)resource;
    struct FM_ActionOption option;
    if (FM_Action_getOption(t->binding->id,t->index,&option)!=FM_Result_DONE) return "";
    t->caption=option.caption;
    t->resource.icon=option.artwork.value;
    return text(&t->caption);
}
static unsigned int count(void *context)
{
    struct x70_qfn_action_binding *b=context;
    struct FM_Action action;
    if (FM_Action_get(b->id,&action)!=FM_Result_DONE || action.count<0 || (unsigned int)action.count>b->capacity) return 1;
    return (unsigned int)action.count+1;
}
static unsigned int key(void *context,unsigned int index);
/* A Q tile's two pictures: a badge moves the option's own to the right. */
static void q_words(const struct x70_qfn_action_binding *b, x70_qfn_record *record, unsigned int artwork)
{
    record->word[0]=b->badge && artwork ? b->badge : artwork;
    record->word[1]=b->badge ? artwork : 0;
}
static int refresh_options(struct x70_qfn_action_binding *b, unsigned int rows,
                           unsigned int revision)
{
    unsigned int previous=b->filled, i, word;
    for (i=1;i<rows;++i) {
        struct FM_ActionOption option;
        struct action_option_text *t=&b->options[i-1];
        t->binding=b;
        t->index=i-1;
        if (FM_Action_getOption(b->id,(int)(i-1),&option)!=FM_Result_DONE) return X70_MOD_VALUE_NONE;
        t->key=option.key;
        t->q_artwork=option.q_artwork.value;
        t->caption=option.caption;
        t->resource.icon=option.artwork.value;
        if (b->q_records) q_words(b,&b->q_records[i],t->q_artwork);
    }
    if (b->records && previous!=rows) {
        for (i=0;i<rows;++i) {
            unsigned int caption=i ? X70_RESOURCE_ID(b->options[i-1].resource) : 0;
            unsigned int resource=i && b->q_records ? b->options[i-1].q_artwork : caption;
            b->children[i].key=key(b,i);
            b->children[i].node=0;
            b->records[i].word[0]=resource;
            b->records[i].word[1]=caption;
            /* Keep the native Fn presentation fields for existing rows. */
            if (i>=previous) {
                b->records[i].word[5]=resource;
                b->records[i].word[6]=resource;
            }
        }
        b->children[rows].key=X70_MOD_VALUE_NONE;
        b->children[rows].node=0;
    } else if (b->records) {
        /* The resource ids are stable, while their text and artwork are live. */
        for (i=1;i<rows;++i) {
            unsigned int resource=X70_RESOURCE_ID(b->options[i-1].resource);
            b->records[i].word[0]=b->q_records ? b->options[i-1].q_artwork : resource;
            b->records[i].word[1]=resource;
        }
    }
    if (b->q_records && previous!=rows) {
        for (i=0;i<rows;++i) {
            for (word=0;word<8;++word) b->q_records[i].word[word]=0;
            q_words(b,&b->q_records[i],i ? b->options[i-1].q_artwork : 0);
            b->children[i].key=key(b,i);
            b->children[i].node=0;
        }
        b->children[rows].key=X70_QFN_CHILD_END_KEY;
        b->children[rows].node=0;
    }
    b->filled=rows;
    b->revision=revision;
    b->current_valid=0;
    return 0;
}
static unsigned int current(void *context)
{
    struct x70_qfn_action_binding *b=context;
    struct FM_Action action;
    unsigned int revision=action_menu_revision;
    unsigned int rows,i;
    if (FM_Action_get(b->id,&action)!=FM_Result_DONE || action.count<0 ||
        (unsigned int)action.count>b->capacity) {
        b->current_valid=0;
        return X70_MOD_VALUE_NONE;
    }
    rows=(unsigned int)action.count+1;
    if (b->filled!=rows || b->revision!=revision) {
        if (refresh_options(b,rows,revision)) {
            b->current_valid=0;
            return X70_MOD_VALUE_NONE;
        }
    }
    if (action.current==FM_ACTION_NONE) {
        b->current_valid=0;
        return X70_MOD_VALUE_NONE;
    }
    if (b->current_valid && b->current_key==action.current) return b->current_index;
    for (i=0;i<(unsigned int)action.count;++i)
        if (b->options[i].key==action.current) {
            b->current_key=action.current;
            b->current_index=i;
            b->current_valid=1;
            return i;
        }
    b->current_valid=0;
    return X70_MOD_VALUE_NONE;
}
static unsigned int key(void *context,unsigned int index)
{ (void)context; return index ? index-1 : X70_MOD_VALUE_BLANK; }
static unsigned int resource(void *context,unsigned int index)
{
    struct x70_qfn_action_binding *b=context;
    struct FM_ActionOption option;
    if (!index || index>=count(b)) return 0;
    if (!b->q_records) return X70_RESOURCE_ID(b->options[index-1].resource);
    if (FM_Action_getOption(b->id,(int)(index-1),&option)!=FM_Result_DONE) return 0;
    return b->badge && option.q_artwork.value ? b->badge : option.q_artwork.value;
}
/* The picture right of the badge. */
static unsigned int extra_resource(void *context,unsigned int index)
{
    struct x70_qfn_action_binding *b=context;
    return index && index<b->filled ? b->options[index-1].q_artwork : 0;
}
static int status(void *context)
{
    struct FM_Action action;
    return FM_Action_get(((struct x70_qfn_action_binding *)context)->id,&action)==FM_Result_DONE && action.enabled && !action.busy ? 0 : 2;
}
static int allowed(void *context,unsigned int index)
{
    struct FM_ActionOption option;
    if (index==X70_MOD_VALUE_BLANK) return X70_QFN_CHILD_HIDDEN;
    return FM_Action_getOption(((struct x70_qfn_action_binding *)context)->id,index,&option)==FM_Result_DONE && option.allowed ? 0 : 2;
}
static void apply(void *context,unsigned int index)
{
    struct x70_qfn_action_binding *b=context;
    struct FM_ActionOption option;
    if (FM_Action_getOption(b->id,index,&option)==FM_Result_DONE) FM_Action_apply(b->id,option.key);
}
static void preview(void *context,unsigned int index)
{
    struct x70_qfn_action_binding *b=context;
    struct FM_ActionOption option;
    if (FM_Action_getOption(b->id,index,&option)==FM_Result_DONE) FM_Action_preview(b->id,option.key);
}
static void restore(void *context,unsigned int entry)
{ (void)entry; FM_Action_preview(((struct x70_qfn_action_binding *)context)->id,FM_ACTION_NONE); }
static void activate(void *context)
{ FM_Action_apply(((struct x70_qfn_action_binding *)context)->id,FM_ACTION_NONE); }
/* The Fn sidebar shows an option's Q value picture, as it does for stock
 * rows: the caption is the full name, which the sidebar cannot hold. */
static unsigned int column(void *context,unsigned int key)
{
    struct x70_qfn_action_binding *b=context;
    return key+1<b->filled ? b->options[key].q_artwork : 0;
}
static const char *value_name(void *context,unsigned int index)
{
    struct FM_ActionOption option;
    if (FM_Action_getOption(((struct x70_qfn_action_binding *)context)->id,index,&option)!=FM_Result_DONE) return 0;
    return option.name;
}
#endif

X70_SHARED unsigned int x70_qfn_actions_status;
void x70_qfn_actions_enroll(void)
{
#if FM_MOD_ASSIGNABLE_COUNT
    unsigned int i,j;
    FM_ActionId id=FM_ACTION_NONE;
    while ((id=FM_Action_nextAssignable(id,FM_ASSIGN_FN|FM_ASSIGN_Q))!=FM_ACTION_NONE) {
        struct FM_Action action;
        struct x70_qfn_action_binding *b=0;
        if (FM_Action_get(id,&action)!=FM_Result_DONE) { x70_qfn_actions_status=1; return; }
        for (i=0;i<FM_MOD_ASSIGNABLE_COUNT;++i) if (bindings[i]->id==id) { b=bindings[i]; break; }
        if (!b || b->state.setting) { x70_qfn_actions_status=2; return; }
        b->label=(struct x70_text_resource){.magic=X70_TEXT_RESOURCE_MAGIC,.text_fn=label_text};
        /* The Fn and Q assignment lists draw each stock row as one string,
         * its icon glyph then the name. A row label takes that form (icon
         * slot, name one icon advance right); a plain resource would take the
         * value-popup inset and put the icon over the name. */
        b->assignment_label=(struct x70_text_resource){.magic=X70_TEXT_RESOURCE_MAGIC,
            .text_fn=assignment_label_text,.icon=action.icon.value,.row_label=X70_TEXT_ROW_LIST};
        b->q_title=(struct x70_text_resource){.magic=X70_TEXT_RESOURCE_MAGIC,.text_fn=q_title_text,
            .icon=action.q_icon.value,.indent=action.q_icon.value ? 49 : 0,.fit_width=600};
        b->badge=action.q_badge.value;
        b->committed=(struct x70_mod_setting){.context=b,.current=current,.count=count,.key=key,
            .resource=resource,.row_status=status,.value_status=allowed,.apply=apply};
        for (j=0;j<b->capacity;++j)
            b->options[j]=(struct action_option_text){
                .resource={.magic=X70_TEXT_RESOURCE_MAGIC,.text_fn=option_text},
                .binding=b,.index=j};
        if ((x70_mod_setting_register)(&b->committed,&b->state,b)) { x70_qfn_actions_status=3; return; }
        if (b->capacity && (action.assign & FM_ASSIGN_FN)) {
            b->popup=(x70_qfn_node){.id_8=b->state.id,.value_c=7,
                .children_18=b->children,.records_1c=b->records};
            current(b);
        }
        if (b->capacity && (action.assign & FM_ASSIGN_Q)) {
            b->q_choices=(x70_qfn_node){.index_0=QFN_NATIVE_Q_SCENE,.id_8=b->state.id,.value_c=7,
                .value_4=11,.parent_14=menu_tree_roots[QFN_NATIVE_Q_SCENE],
                .children_18=b->children,.records_1c=b->q_records};
        }
        b->binding.owner=b; b->binding.name=action.name; b->binding.setting=&b->committed;
        if (b->badge) b->binding.q_value_extra=extra_resource;
        b->binding.tile=X70_QFN_NO_TILE; b->binding.label=X70_RESOURCE_ID(b->label);
        b->binding.assignment_label=X70_RESOURCE_ID(b->assignment_label);
        b->binding.menu_icon=action.icon.value; b->binding.short_label=action.short_label;
        b->binding.assignments=action.assign & (FM_ASSIGN_FN|FM_ASSIGN_Q);
        b->binding.q_title_resource=X70_RESOURCE_ID(b->q_title);
        if (b->capacity) {
            if (action.assign & FM_ASSIGN_Q) b->binding.choices=&b->q_choices;
            else b->binding.choices=&b->popup;
            if (action.assign & FM_ASSIGN_FN) {
                b->binding.popup=&b->popup;
                b->binding.fn_column_resource=column;
            }
            b->binding.preview=preview; b->binding.restore=restore; b->binding.value_name=value_name;
        } else if (action.kind==FM_ActionKind_COMMAND && (action.assign & FM_ASSIGN_FN))
            b->binding.fn_action=activate;
        if (x70_qfn_register_declared(&b->binding)) { x70_qfn_actions_status=4; return; }
        if (b->capacity && !(action.assign & FM_ASSIGN_FN)) current(b);
    }
#endif
}
/* The actions dependency registers its provider first in ScreenOn link order;
 * receivers precede Background native binding. */
FM_ON(FM_BootScreenOn,x70_qfn_actions_enroll);
