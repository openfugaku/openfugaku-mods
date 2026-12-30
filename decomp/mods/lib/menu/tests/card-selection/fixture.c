/* Research fixture: eight rows and an ordinary popup on a private tree
 * index, independent of lib/menu's registration and input adapters. */
#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "../../cards.h"
#include "x70_resources.h"
#include "x70_mod_settings.h"

extern struct x70_menu_node ui_shooting_menu_node;
extern const struct x70_menu_child ui_shooting_menu_children[];
extern const struct x70_menu_record ui_shooting_menu_records[];
extern struct x70_menu_node *menu_tree_roots[];
extern const unsigned int overlay_event_table[];

#define FIXTURE_INDEX 0xa1
#define FIXTURE_ROWS 8
#define FIXTURE_SETTING 0x7000
X70_SHARED struct x70_menu_child card_selection_root_rows[35];
X70_SHARED struct x70_menu_record card_selection_root_records[34];
X70_SHARED struct x70_menu_child card_selection_rows[FIXTURE_ROWS + 1];
X70_SHARED struct x70_menu_record card_selection_records[FIXTURE_ROWS];
X70_SHARED struct x70_menu_node card_selection_options[FIXTURE_ROWS];
X70_SHARED struct x70_menu_child card_selection_choices[3] = {
    {0, 0}, {1, 0}, {X70_MENU_CHILD_END_KEY, 0}
};
X70_SHARED struct x70_menu_record card_selection_values[2];
X70_SHARED unsigned int card_selection_init_status;
X70_SHARED void (*card_selection_request)(void) = x70_menu_cards_request;
X70_SHARED unsigned int card_selection_committed[FIXTURE_ROWS];
X70_SHARED struct x70_mod_setting card_selection_settings[FIXTURE_ROWS];
X70_SHARED struct x70_menu_node card_selection_page = {
    .index_0 = FIXTURE_INDEX, .id_8 = FIXTURE_SETTING, .value_c = 6,
    .parent_14 = &ui_shooting_menu_node,
    .children_18 = card_selection_rows, .records_1c = card_selection_records,
};
static const struct x70_menu_page page = { "CARD SELECTION" };
static const struct x70_menu_item opener = { .page = &page };
X70_TEXT_RESOURCE(card_selection_label) = {
    .magic = X70_TEXT_RESOURCE_MAGIC, .text = "CARD SELECTION", .row_label = 1,
};
X70_TEXT_RESOURCE(card_selection_names[FIXTURE_ROWS]) = {
    { .magic = X70_TEXT_RESOURCE_MAGIC, .text = "FIRST", .row_label = 1 },
    { .magic = X70_TEXT_RESOURCE_MAGIC, .text = "SECOND", .row_label = 1 },
    { .magic = X70_TEXT_RESOURCE_MAGIC, .text = "THIRD", .row_label = 1 },
    { .magic = X70_TEXT_RESOURCE_MAGIC, .text = "FOURTH", .row_label = 1 },
    { .magic = X70_TEXT_RESOURCE_MAGIC, .text = "FIFTH", .row_label = 1 },
    { .magic = X70_TEXT_RESOURCE_MAGIC, .text = "SIXTH", .row_label = 1 },
    { .magic = X70_TEXT_RESOURCE_MAGIC, .text = "SEVENTH", .row_label = 1 },
    { .magic = X70_TEXT_RESOURCE_MAGIC, .text = "EIGHTH", .row_label = 1 },
};
X70_TEXT_RESOURCE(card_selection_choice_names[2]) = {
    { .magic = X70_TEXT_RESOURCE_MAGIC, .text = "OFF" },
    { .magic = X70_TEXT_RESOURCE_MAGIC, .text = "ON" },
};

/* Small library interface supplied by this independent fixture. */
const struct x70_menu_item *x70_menu_page_opener(void)
{
    struct x70_menu_node *node = READ(menu_cursor.node_0);
    return node && (node == &card_selection_page || node->parent_14 == &card_selection_page) ? &opener : 0;
}
struct x70_menu_node *x70_menu_item_node(const struct x70_menu_item *item)
{
    return item == &opener ? &card_selection_page : 0;
}
void x70_menu_card_render(int index, int variant)
{
    overlay_render_menu_item_variant_with_primary_state(index, variant);
}
static unsigned int current(void *context) { return *(unsigned int *)context; }
static unsigned int count(void *context) { (void)context; return 2; }
static unsigned int key(void *context, unsigned int index) { (void)context; return index; }
static unsigned int resource(void *context, unsigned int index)
{
    (void)context;
    return X70_RESOURCE_ID(card_selection_choice_names[index]);
}
static void apply(void *context, unsigned int value) { *(unsigned int *)context = value; }
static unsigned int page_current(void *context) { (void)context; return 0; }
static unsigned int page_count(void *context) { (void)context; return FIXTURE_ROWS; }
static unsigned int page_resource(void *context, unsigned int index)
{
    (void)context;
    return X70_RESOURCE_ID(card_selection_names[index]);
}
static const struct x70_mod_setting card_selection_page_setting = {
    .id = FIXTURE_SETTING, .parent_setting = 5, .row_key = 0x180,
    .current = page_current, .count = page_count, .key = key, .resource = page_resource,
};
int card_selection_report_destination(void)
{
    if (READ(menu_cursor.node_0) == &card_selection_page) return 1;
    return ui_menu_classify_report_destination();
}
void card_selection_init(void)
{
    unsigned int i;
    if (!READ(card_selection_request)) card_selection_init_status |= 2;
    if (x70_mod_setting_register(&card_selection_page_setting)) card_selection_init_status |= 4;
    for (i = 0; i < 33; ++i) {
        card_selection_root_rows[i] = ui_shooting_menu_children[i];
        card_selection_root_records[i] = ui_shooting_menu_records[i];
    }
    card_selection_root_rows[33] = (struct x70_menu_child){0x180, &card_selection_page};
    card_selection_root_rows[34] = (struct x70_menu_child){X70_MENU_CHILD_END_KEY, 0};
    card_selection_root_records[33].word[0] = card_selection_root_records[33].word[1] = X70_RESOURCE_ID(card_selection_label);
    for (i = 0; i < FIXTURE_ROWS; ++i) {
        card_selection_rows[i] = (struct x70_menu_child){(int)i, &card_selection_options[i]};
        card_selection_records[i].word[0] = card_selection_records[i].word[1] = X70_RESOURCE_ID(card_selection_names[i]);
        card_selection_options[i] = (struct x70_menu_node){
            .index_0 = FIXTURE_INDEX, .id_8 = FIXTURE_SETTING + 1 + (int)i, .value_c = 6,
            .parent_14 = &card_selection_page, .children_18 = card_selection_choices,
            .records_1c = card_selection_values,
        };
        card_selection_settings[i] = (struct x70_mod_setting){
            .id = FIXTURE_SETTING + 1 + i, .parent_setting = FIXTURE_SETTING, .row_key = i,
            .context = &card_selection_committed[i], .current = current, .count = count,
            .key = key, .resource = resource, .apply = apply,
        };
    }
    /* A separate registration expression gives each declaration permanent
     * state with the current API, and also builds against its original ABI. */
#define REGISTER_ROW(i) if (x70_mod_setting_register(&card_selection_settings[i])) card_selection_init_status |= 1
    REGISTER_ROW(0); REGISTER_ROW(1); REGISTER_ROW(2); REGISTER_ROW(3);
    REGISTER_ROW(4); REGISTER_ROW(5); REGISTER_ROW(6); REGISTER_ROW(7);
#undef REGISTER_ROW
    card_selection_rows[FIXTURE_ROWS].key = X70_MENU_CHILD_END_KEY;
    for (i = 0; i < 2; ++i) card_selection_values[i].word[1] = X70_RESOURCE_ID(card_selection_choice_names[i]);
}
FM_ON(FM_BootSettings, card_selection_init);
FM_HOOK_WORD((unsigned int)&ui_shooting_menu_node + 0x18, card_selection_root_rows, ui_shooting_menu_children, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)&ui_shooting_menu_node + 0x1c, card_selection_root_records, ui_shooting_menu_records, FM_PHASE_MAIN);
FM_HOOK_WORD((unsigned int)&menu_tree_roots[FIXTURE_INDEX], &card_selection_page, 0, FM_PHASE_STARTUP);
/* 0x10714ec = the presentation lookup, not any eligibility lookup earlier
 * in this large routine. Stock BL word 0xebe0bf5e, target 0x8a126c. */
FM_HOOK_BL((unsigned int)&ui_handle_menu_execution_event + 0xecc, x70_menu_cards_select_index);
/* Event 0x188's ordinary card draw; preserve its stock controller/style.
 * Expected table word 0x19ed14c at 0x1b46344. */
FM_HOOK_WORD((unsigned int)&overlay_event_table + (X70_MENU_CARD_SCREEN - 1) * 28 + 8,
              x70_menu_cards_draw, overlay_dispatch_category_2e, FM_PHASE_OVERLAYS);
FM_HOOK_CALL(ui_menu_collect_current_report, ui_menu_classify_report_destination, 1, card_selection_report_destination);
FM_HOOK_CALL(ui_menu_snapshot_current_report, ui_menu_classify_report_destination, 1, card_selection_report_destination);
