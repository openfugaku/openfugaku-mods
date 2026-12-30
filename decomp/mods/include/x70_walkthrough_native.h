#ifndef X70_WALKTHROUGH_NATIVE_H
#define X70_WALKTHROUGH_NATIVE_H

/* Immutable, unloaded observation declarations for the existing stock UI.
 * Owners emit these alongside the same tables they actually patch.
 * None of these records participates in camera execution. */
struct walkthrough_native_setting {
    const void *owner, *canonical;
    unsigned int node, setting;
    const unsigned int *children;
    unsigned int static_count, dynamic_count, dynamic_key_first, dynamic_value_first;
    unsigned int value_address;
    unsigned int surface, parent, key;
    const unsigned int *static_values; /* null: native values equal their choice keys */
};

#define NATIVE_OFFSET(field) __builtin_offsetof(struct walkthrough_native_setting, field)
#define NATIVE_LAYOUT \
    static const unsigned int native_walkthrough_layout[] \
    __attribute__((used, aligned(4), section(".x70mod.walkthrough_native_layout"))) = { \
        0x7857544e, 3, sizeof(struct walkthrough_native_setting), \
        NATIVE_OFFSET(owner), NATIVE_OFFSET(canonical), NATIVE_OFFSET(node), NATIVE_OFFSET(setting), \
        NATIVE_OFFSET(children), NATIVE_OFFSET(static_count), NATIVE_OFFSET(dynamic_count), \
        NATIVE_OFFSET(dynamic_key_first), NATIVE_OFFSET(dynamic_value_first), NATIVE_OFFSET(value_address), \
        NATIVE_OFFSET(surface), NATIVE_OFFSET(parent), NATIVE_OFFSET(key), \
        NATIVE_OFFSET(static_values) }
#define NATIVE_SETTING(name,canonical_owner,node_value,setting_value,children_value,values,static_choices,card_choices,first_key,first_value,live_value,ui_surface,parent_value,row_key) \
    const unsigned int name = node_value; \
    static const struct walkthrough_native_setting native_##name \
    __attribute__((used, aligned(4), section(".x70mod.walkthrough_native_settings"))) = { \
        &name, &canonical_owner, node_value, setting_value, children_value, static_choices, card_choices, \
        first_key, first_value, live_value, ui_surface, parent_value, row_key, values }

/* A full native row replacement can be justified by the same binding that
 * constructs normalized rows. This metadata is observational and unloaded. */
struct walkthrough_menu_binding {
    const struct x70_menu_binding *binding;
    const void *constructor;
    unsigned int children_bytes, items_bytes;
};
#define WALKTHROUGH_MENU_BINDING_LAYOUT \
static const unsigned int walkthrough_menu_binding_layout[] \
__attribute__((used, aligned(4), section(".x70mod.walkthrough_menu_binding_layout"))) = { \
    0x78575452u, 1, sizeof(struct x70_menu_binding), \
    __builtin_offsetof(struct x70_menu_binding, node), \
    __builtin_offsetof(struct x70_menu_binding, stock_children), \
    __builtin_offsetof(struct x70_menu_binding, stock_rows), \
    __builtin_offsetof(struct x70_menu_binding, children), \
    __builtin_offsetof(struct x70_menu_binding, capacity), \
    __builtin_offsetof(struct x70_menu_binding, items), \
    sizeof(struct x70_menu_child) }
#define WALKTHROUGH_MENU_BINDING(name,constructor_) \
static const struct walkthrough_menu_binding name##_walkthrough_binding \
__attribute__((used, aligned(4), section(".x70mod.walkthrough_menu_bindings"))) = { \
    &name, (const void *)&constructor_, sizeof name##_children, sizeof name##_items }

/* A selected provider declares the same native key/value interval it registers.
 * The base library declares stock choices; omitted providers add no coverage. */
#define NATIVE_CHOICE_RANGE(name,canonical_owner,first_key,first_value,count) \
static const unsigned int native_choices_##name[] \
__attribute__((used, aligned(4), section(".x70mod.walkthrough_native_choice_ranges"))) = { \
    0x78575443u, (unsigned int)&canonical_owner, first_key, first_value, count }

/* A Q/Fn container uses the same output array and constructor as its hook. */
#define WALKTHROUGH_QFN_CONTAINER(name,node,children,role,constructor) \
static const unsigned int name[] \
__attribute__((used, aligned(4), section(".x70mod.walkthrough_qfn_containers"))) = { \
    (unsigned int)(node), (unsigned int)(children), sizeof(children), role, \
    (unsigned int)&constructor }

#endif
