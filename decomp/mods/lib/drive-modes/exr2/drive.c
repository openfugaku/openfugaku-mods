/* Stock DRIVE tree menu_tree_roots[X70_DRIVE_MENU] (X70 [0x80] 00a9584c, X100T [0x77] 00a9f944). Clone leaves
 * before reparenting: the original tree remains immutable. The native owner
 * still previews stock modes and owns its input-image backup and rollback. */
#include "internal.h"
#include "x70_drive_choices.h"
#include "x70_lifetime.h"
#include "x70_stock_actions.h"
#include "fm_event.h"
#include "fm_setting_applied.h"
#include <string.h>
extern unsigned int x70_settings_current_stock(unsigned int);
extern int ui_setting_availability(unsigned int,unsigned int);
extern void x70_settings_input_stock(unsigned int,unsigned int,int,unsigned int);
X70_SHARED const struct x70_drive_mode *x70_drive_modes[X70_DRIVE_MODE_LIMIT];
X70_SHARED unsigned int x70_drive_mode_count;
X70_SHARED struct x70_menu_node x70_drive_root;
X70_SHARED struct x70_menu_child x70_drive_children[X70_DRIVE_ROWS+1];
X70_SHARED static struct x70_menu_node stock_leaves[X70_DRIVE_STOCK_ROWS];
X70_SHARED static struct x70_menu_node mode_leaves[X70_DRIVE_MODE_LIMIT];
X70_SHARED static struct x70_menu_record records[X70_DRIVE_ROWS],
    options[X70_DRIVE_MODE_LIMIT][5];
X70_SHARED static struct x70_menu_child option_children[X70_DRIVE_MODE_LIMIT][6];
X70_SHARED static struct x70_text_resource option_text[X70_DRIVE_MODE_LIMIT][5],
    title[X70_DRIVE_MODE_LIMIT];
X70_SHARED static struct x70_mod_setting_state root_state;
X70_SHARED static unsigned int commits,in_drive,category,installed,virtual_commit;
X70_SHARED static const struct x70_menu_node *stock_tree;
static const struct x70_menu_node *stock_root(void){return stock_tree;}
static const struct x70_drive_mode *mode_for_setting(unsigned int setting)
{
    unsigned int i;
    for(i=0;i<x70_drive_mode_count;i++)if(x70_drive_modes[i]->setting==setting)
        return x70_drive_modes[i];
    return 0;
}
const struct x70_drive_mode *x70_drive_mode_for_key(unsigned int key)
{
    unsigned int index=key-X70_DRIVE_VIRTUAL_KEY;
    return index<x70_drive_mode_count ? x70_drive_modes[index] : 0;
}
const struct x70_drive_mode *x70_drive_selected_mode(void)
{
    unsigned int i;
    for(i=0;i<x70_drive_mode_count;i++)if(x70_drive_modes[i]->selected())
        return x70_drive_modes[i];
    return 0;
}
unsigned int x70_drive_virtual_key(const struct x70_drive_mode *mode)
{
    unsigned int i;
    for(i=0;i<x70_drive_mode_count;i++)if(x70_drive_modes[i]==mode)
        return X70_DRIVE_VIRTUAL_KEY+i;
    return 0;
}
int x70_drive_active(void)
{
    struct x70_menu_node *node=READ(menu_cursor.node_0);
    return READ(menu_cursor.active_1368)!=0 && node &&
        (node==&x70_drive_root || node->parent_14==&x70_drive_root);
}
static unsigned int row_count(void){return X70_DRIVE_STOCK_ROWS+x70_drive_mode_count;}
static unsigned int current(void *context)
{
    unsigned int value=x70_settings_current_stock(X70_DRIVE_SETTING);(void)context;
    const struct x70_drive_mode *selected=x70_drive_selected_mode();
    if(selected)return x70_drive_virtual_key(selected);
    return in_drive ? category : value>=17 && value<=21 ? 1:value;
}
static unsigned int count(void *context){(void)context;return row_count();}
static unsigned int key(void *context,unsigned int index)
{(void)context;return x70_drive_children[index].key;}
static unsigned int resource(void *context,unsigned int index)
{(void)context;return records[index].word[1];}
static int available(void *context,unsigned int value)
{
    int result;
    (void)context;
    if(value>=X70_DRIVE_VIRTUAL_KEY && value<X70_DRIVE_VIRTUAL_KEY+x70_drive_mode_count)
        result=0;
    else result=ui_setting_availability(X70_DRIVE_SETTING,value);
    return result;
}
static const struct x70_mod_setting root_setting={
    .parent_setting=0x7100,.row_key=X70_MOD_VALUE_NONE,.current=current,.count=count,
    .key=key,.resource=resource,.value_status=available,
    .native_transaction={.owner=X70_MOD_SETTING_WRAPPED_STOCK,.setting={X70_DRIVE_SETTING}}
};
static void beginning(unsigned int event,unsigned int menu,int kind,unsigned int id)
{
    (void)kind;
    /* A virtual category commits no stock preview. Restore the native entry
     * image before its shared setting invokes the feature's Apply. */
    if(event==2 && menu==X70_DRIVE_MENU && mode_for_setting(id)) {
        virtual_commit=1;
        x70_settings_input_stock(event,menu,0x1e,X70_DRIVE_SETTING);
    }
}
static void completed(unsigned int event,unsigned int menu,int kind,unsigned int id)
{
    unsigned int i,rows=row_count();
    if(menu!=X70_DRIVE_MENU)return;
    if(event==1){category=current(0);in_drive=1;}
    if(event==0x10 || event==0x11) {
        struct x70_menu_node *node=READ(menu_cursor.node_0);
        for(i=0;i<rows;i++)if((event==0x10 && node==x70_drive_children[i].node) ||
            (event==0x11 && id==(unsigned int)x70_drive_children[i].node->id_8)) {
            category=x70_drive_children[i].key;break;
        }
    }
    if(event!=2)return;
    in_drive=0;
    virtual_commit=0;
    if(kind!=0x1d && kind!=0x1f)return;
    {
        const struct x70_drive_mode *mode=mode_for_setting(id);
        /* A virtual SET keeps that owner and releases every other virtual
         * owner. A stock SET releases all of them. */
        for(i=0;i<x70_drive_mode_count;i++)if(x70_drive_modes[i]!=mode)
            x70_drive_modes[i]->stock_selected();
        if(!mode)++commits;
        else if(mode->plain && mode->activate)mode->activate();
    }
}
/* Stock DRIVE chosen anywhere else (Q, Fn, the SHOOTING MENU) releases every
 * virtual owner, as a stock row of this screen does. */
static void setting_applied(const struct FM_SettingApplied *applied)
{
    unsigned int i;
    if(virtual_commit ||
       (applied->setting!=X70_DRIVE_SETTING && applied->setting!=X70_DRIVE_ADV_SETTING))return;
    for(i=0;i<x70_drive_mode_count;i++)x70_drive_modes[i]->stock_selected();
}
FM_ON(FM_SettingApplied,setting_applied);
X70_SHARED static struct x70_setting_transaction_observer observer={.beginning=beginning,.completed=completed};
unsigned int x70_drive_commit_generation(void){return commits;}
unsigned int x70_drive_selected_category(void)
{
    struct x70_menu_node *node=READ(menu_cursor.node_0);
    unsigned int i,rows=row_count();
    if(node==&x70_drive_root) {
        unsigned int row=READ(menu_cursor.start_8);
        if(row<rows)return x70_drive_children[row].key;
    }
    for(i=0;i<rows;i++)if(node==x70_drive_children[i].node)return x70_drive_children[i].key;
    /* The cursor can sit on a mod-owned row that shares a clone's setting
     * id without being the clone pointer itself. */
    for(i=0;i<rows;i++)if(x70_drive_children[i].node && node &&
        x70_drive_children[i].node->id_8==node->id_8)return x70_drive_children[i].key;
    return current(0);
}
static int retain(void *context)
{
    struct x70_menu_node *node=READ(menu_cursor.node_0);(void)context;
    return READ(menu_cursor.active_1368) && node &&
        (node==&x70_drive_root || node->parent_14==&x70_drive_root) ? X70_LIFETIME_BUSY:0;
}
static void setup_mode(unsigned int index)
{
    const struct x70_drive_mode *mode=x70_drive_modes[index];
    struct x70_menu_node *leaf=&mode_leaves[index];
    unsigned int i;
    *leaf=*stock_root()->children_18[0].node;
    leaf->parent_14=&x70_drive_root;
    leaf->id_8=(int)mode->setting;
    leaf->children_18=option_children[index];
    leaf->records_1c=options[index];
    title[index]=(struct x70_text_resource){.magic=X70_TEXT_RESOURCE_MAGIC,.text=mode->label};
    for(i=0;i<mode->count;i++) {
        option_children[index][i]=(struct x70_menu_child){mode->first_key+i,0};
        option_text[index][i]=(struct x70_text_resource){.magic=X70_TEXT_RESOURCE_MAGIC,.text=mode->labels[i]};
        memset(&options[index][i],0,sizeof options[index][i]);
        options[index][i].word[1]=(unsigned int)&option_text[index][i];
    }
    option_children[index][i].key=X70_MENU_CHILD_END_KEY;
    option_children[index][i].node=0;
}
static void rebuild_rows(void)
{
    const struct x70_menu_node *stock=stock_root();
    unsigned int i,m,row=0;
    for(i=0;i<X70_DRIVE_STOCK_ROWS;i++) {
        unsigned int stock_key=stock->children_18[i].key;
        stock_leaves[i]=*stock->children_18[i].node;
        stock_leaves[i].parent_14=&x70_drive_root;
        x70_drive_children[row]=(struct x70_menu_child){stock_key,&stock_leaves[i]};
        records[row]=stock->records_1c[i];
        ++row;
        for(m=0;m<x70_drive_mode_count;m++)if(x70_drive_modes[m]->after==stock_key) {
            x70_drive_children[row]=(struct x70_menu_child){
                X70_DRIVE_VIRTUAL_KEY+m,&mode_leaves[m]};
            memset(&records[row],0,sizeof records[row]);
            records[row].word[1]=(unsigned int)&title[m];
            ++row;
        }
    }
    x70_drive_children[row].key=X70_MENU_CHILD_END_KEY;
    x70_drive_children[row].node=0;
    x70_drive_root.value_c=(int)row;
}
int x70_drive_mode_register(const struct x70_drive_mode *mode)
{
    const struct x70_menu_node *stock;
    unsigned int i,j;int status,known=0;
    /* The first registration keeps stock's own DRIVE tree, before the clone replaces it. */
    if(!stock_tree) {
        stock=(const void *)READ(menu_tree_roots[X70_DRIVE_MENU]);
        if(!stock || stock==&x70_drive_root)return -16;
        stock_tree=stock;
    }
    stock=stock_root();
    if(!mode || !mode->icon || !mode->label || !mode->count || mode->count>5 ||
       !mode->labels || (x70_drive_mode_offered(mode) &&
       (!mode->value_names || !mode->tile_value || !mode->request_stock)) ||
       !mode->selected || !mode->stock_selected || (mode->plain && !mode->activate) ||
       !x70_mod_setting_is_registered(mode->setting))return -22;
    for(i=0;i<x70_drive_mode_count;i++)if(x70_drive_modes[i]==mode)return 0;
    for(i=0;i<X70_DRIVE_STOCK_ROWS;i++)if((unsigned int)stock->children_18[i].key==mode->after)
        known=1;
    if(!known)return -22;
    if(x70_drive_mode_count>=X70_DRIVE_MODE_LIMIT)return -16;
    if(x70_drive_mode_offered(mode)) {
        /* Fn and Quick Menu reserve rows for this many added choices. */
        if(x70_drive_choice_count(x70_drive_modes,x70_drive_mode_count)+mode->count>X70_STOCK_DRIVE_EXTRA_CHOICES)
            return -28;
        status=x70_drive_actions_register();
        if(status)return status;
    }
    if(!installed) {
        status=(x70_mod_setting_register)(&root_setting,&root_state,&root_setting);
        if(status)return status;
        x70_drive_root=*stock;x70_drive_root.id_8=root_state.id;
        x70_drive_root.children_18=x70_drive_children;x70_drive_root.records_1c=records;
    }
    j=x70_drive_mode_count++;
    x70_drive_modes[j]=mode;
    setup_mode(j);
    rebuild_rows();
    if(installed)return 0;
    installed=1;
    status=x70_lifetime_hold(retain,0);
    if(status<0)return status;
    status=x70_setting_transaction_observe(&observer);
    if(!status)status=x70_stock_store(&menu_tree_roots[X70_DRIVE_MENU],(unsigned int)&x70_drive_root);
    return status;
}
void x70_drive_mode_unregister(const struct x70_drive_mode *mode)
{
    unsigned int i;
    for(i=0;i<x70_drive_mode_count;i++)if(x70_drive_modes[i]==mode)break;
    if(i==x70_drive_mode_count)return;
    for(--x70_drive_mode_count;i<x70_drive_mode_count;i++) {
        x70_drive_modes[i]=x70_drive_modes[i+1];
        setup_mode(i);
    }
    rebuild_rows();
}
