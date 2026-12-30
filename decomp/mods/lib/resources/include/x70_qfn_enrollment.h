/* Registration shared by the selected native menu implementations. */
#ifndef X70_QFN_ENROLLMENT_H
#define X70_QFN_ENROLLMENT_H
/* Caller-owned adapter/records, permanent for the linked declaration. Q/Fn
 * effects use declaration callbacks; direct commits bypass receiver recursion.
 * Context-independent choices or direct Fn actions may enroll. A shared
 * card's context-dependent picker may not. */
struct x70_qfn_menu_binding {
    const struct x70_menu_item *item;
    struct x70_mod_setting committed;
    struct x70_qfn_binding binding;
    struct x70_menu_node q_choices;
    struct x70_menu_node standalone_popup;
    /* Logical count + 1 the standalone popup's Q records were filled for. */
    unsigned int standalone_filled;
#ifndef XPP_TARGET
    /* Fn/Q assignment-list label when the item has no menu artwork caption. */
    struct x70_text_resource assignment;
#endif
};
/* Register after the menu binding has constructed item. Records capacity is
 * logical choice capacity + 1, including the hidden blank. Target catalog
 * binding and RAM/name assignment stay with the Q/Fn backend/caller.
 * For an action-only item, pass NO_TILE, null q_records and zero capacity;
 * no node or popup is required and only Fn assignment exposes it.
 * item->fn_action overrides only Fn activation; Q retains its choice menu.
 * item->fn_column_resource is carried separately to Fn word 5; word 6
 * retains the ordinary full choice resource. Callback keys are logical
 * indices (plus X70_MOD_VALUE_BLANK), never runtime ids or row ordinals. */
int x70_qfn_menu_register(struct x70_qfn_menu_binding *adapter,
    const struct x70_menu_item *item, x70_action_t action, unsigned int tile, unsigned int label,
    x70_qfn_record *q_records, unsigned int records_capacity, unsigned int assignments);
/* Include a mod's actions.def with ACTION mapped to this expression. The
 * same declarations generate the public action enum and JSON vocabulary. */
#ifdef FM_DECLARATIONS_READ
#define X70_QFN_ACTION_WITH_TILE(id,adapter,item,tile,label,records,capacity,assignments) \
    FM_READ_LEGACY_ACTION(id)
#define X70_QFN_ACTION(id,adapter,item,label,records,capacity,assignments) \
    FM_READ_LEGACY_ACTION(id)
#else
#define X70_QFN_ACTION_WITH_TILE(id,adapter,item,tile,label,records,capacity,assignments) \
    ({ static const unsigned int walkthrough_item[2] \
        __attribute__((used, aligned(4), section(".x70mod.walkthrough_actions"))) = { \
            (unsigned int)&(item), (assignments) }; \
    static const unsigned int walkthrough_action_value[2] \
        __attribute__((used, aligned(4), section(".x70mod.walkthrough_action_values"))) = { \
            (unsigned int)&(item), X70_ACTION_##id }; \
    x70_qfn_menu_register(&(adapter),&(item),X70_ACTION_##id,(tile), \
        X70_RESOURCE_ID(label),(x70_qfn_record *)(records),(capacity),(assignments)); })
#define X70_QFN_ACTION(id,adapter,item,label,records,capacity,assignments) \
    X70_QFN_ACTION_WITH_TILE(id,adapter,item,X70_QFN_NO_TILE,label,records,capacity,assignments)
#endif
/* File-scope walkthrough metadata for an enrollment a generated table makes
 * at runtime: the records X70_QFN_ACTION writes, and the same identity for
 * the declarations read. */
#ifdef FM_DECLARATIONS_READ
#define X70_QFN_ACTION_METADATA(id,item,assignments) FM_READ_LEGACY_ACTION(id)
#else
#define X70_QFN_ACTION_METADATA(id,item,assignments) \
    static const unsigned int x70_qfn_walkthrough_item_##item[2] \
        __attribute__((used, aligned(4), section(".x70mod.walkthrough_actions"))) = { \
            (unsigned int)&(item), (assignments) }; \
    static const unsigned int x70_qfn_walkthrough_action_##item[2] \
        __attribute__((used, aligned(4), section(".x70mod.walkthrough_action_values"))) = { \
            (unsigned int)&(item), X70_ACTION_##id };
#endif
#endif
