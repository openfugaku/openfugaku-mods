/* Declared rows as the X-Processor Pro and 4 menu engine reads them: the real
 * tree and action provider behind two values, a command and a computed list. */
#include "target/fm_projection_a7.h"
#include "fm_action_declare.h"
#include "fm_menu_events.h"
#include "fm_mod_menu.h"

#include <assert.h>
#include <string.h>

enum { LEVEL = FM_ID_MOD_FIRST, CLEAR, COUNT_ROW, LIST, HIDDEN, PAGES, EXACT, STOCK };

static volatile int level = 7;
static int changes, clears, locked, rows = 2;
static void level_changed(uint32_t item, int value) { (void)item; (void)value; ++changes; }
static int unlocked(uint32_t item) { (void)item; return !locked; }
static void clear(uint32_t item) { (void)item; ++clears; FM_Menu_back(); }

static const struct FM_ActionChoiceDeclaration levels[] = {{"LOW", -2}, {"HIGH", 7}};
FM_ACTION(level, .label = "LEVEL", .value = &level, FM_CHOICES(levels), .changed = level_changed,
          .enabled = unlocked);
FM_ACTION(wipe, .label = "CLEAR", .run = clear);
static int kept;
static void keep(uint32_t item) { (void)item; kept = level; }
static void put_back(uint32_t item) { (void)item; level = kept; }
FM_ACTION(exact, .label = "EXACT", .value = &level, FM_CHOICES(levels),
          .checkpoint = keep, .restore = put_back, .requires_confirmation = true);
/* Its state comes from stock code, which is not loaded when stock's tables are built. */
static int asked;
static int stock_value(uint32_t item) { (void)item; ++asked; return 7; }
static enum FM_Result stock_write(uint32_t item, int value) { (void)item; (void)value; return FM_Result_DONE; }
static int stock_allows(uint32_t item) { (void)item; ++asked; return 1; }
FM_ACTION(stock, .label = "STOCK", .read = stock_value, .write = stock_write, FM_CHOICES(levels),
          .enabled = stock_allows, .busy = stock_allows);
const struct FM_ActionDecl *const FM_modActions[] = {&FM_actionDecl_level, &FM_actionDecl_wipe,
    &FM_actionDecl_exact, &FM_actionDecl_stock};
const char *const FM_modActionNames[] = {"level", "wipe", "exact", "stock"};
const uint16_t FM_modActionCount = 4;
void FM_MenuChanged_emit(void) {}

static void count_text(struct FM_Text *out) { strcpy(out->utf8, level == 7 ? "12" : ""); }
static int row_count(uint32_t parent) { (void)parent; return rows; }
static void row_node(uint32_t item, struct FM_MenuNode *out)
{
    out->kind = FM_MenuKind_INFO;
    strcpy(out->label.utf8, item == 1 ? "FIRST" : "SECOND");
}
/* A list of a value and a page; the page has a value, a command and a page. */
enum { VALUE_ROW = 1, PAGE_ROW, INNER_VALUE, INNER_COMMAND, INNER_PAGE };
static int pages_count(uint32_t parent) { return parent ? parent == PAGE_ROW ? 3 : 0 : 2; }
static uint32_t pages_item(uint32_t parent, int index)
{ return (uint32_t)index + (parent ? INNER_VALUE : VALUE_ROW); }
static uint32_t pages_parent(uint32_t item) { return item >= INNER_VALUE ? PAGE_ROW : 0; }
static void pages_node(uint32_t item, struct FM_MenuNode *out)
{
    static const char *const labels[] = {"", "VALUE", "PAGE", "INNER", "RUN", "DEEP"};
    strcpy(out->label.utf8, labels[item]);
    out->kind = item == PAGE_ROW || item == INNER_PAGE ? FM_MenuKind_PAGE :
        item == INNER_COMMAND ? FM_MenuKind_COMMAND : FM_MenuKind_VALUE;
    if (out->kind == FM_MenuKind_VALUE) out->action = FM_ID_MOD_FIRST;
    if (out->kind == FM_MenuKind_COMMAND) out->action = FM_ID_MOD_FIRST + 1;
}
static enum FM_MenuStatus hidden(void) { return FM_MenuStatus_HIDDEN; }

const struct FM_ModMenuNode FM_modMenuNodes[] = {
    {.kind = FM_MenuKind_VALUE, .ref = FM_ID_MOD_FIRST},
    {.kind = FM_MenuKind_COMMAND, .ref = FM_ID_MOD_FIRST + 1},
    {.kind = FM_MenuKind_INFO, .label = "FRAMES"},
    {.kind = FM_MOD_MENU_ROWS},
    {.kind = FM_MenuKind_INFO, .label = "HIDDEN"},
    {.kind = FM_MOD_MENU_ROWS},
    {.kind = FM_MenuKind_VALUE, .ref = FM_ID_MOD_FIRST + 2},
    {.kind = FM_MenuKind_VALUE, .ref = FM_ID_MOD_FIRST + 3},
};
const uint16_t FM_modMenuNodeCount = 8;
const struct FM_ModMenuAttachment FM_modMenuAttachments[] = {{0}};
const uint16_t FM_modMenuAttachmentCount = 0;
const struct FM_ModMenuText FM_modMenuTexts[] = {{COUNT_ROW, count_text, 0}};
const uint16_t FM_modMenuTextCount = 1;
const struct FM_ModMenuRows FM_modMenuRows[] = {{LIST, row_count, row_node, 0, 0},
    {PAGES, pages_count, pages_node, pages_item, pages_parent}};
const uint16_t FM_modMenuRowsCount = 2;
const struct FM_ModMenuHooks FM_modMenuHooks[] = {{.node = HIDDEN, .status = hidden}};
const uint16_t FM_modMenuHookCount = 1;
const struct FM_ModMenuViews FM_modMenuViews[] = {{0}};
const uint16_t FM_modMenuViewsCount = 0;
FM_MenuViewFunction *const *const FM_menuViews[] = {0};
const uint16_t FM_menuViewCount = 0;

static const struct x70_menu_item level_item = {.dynamic_choices = &FM_Projection_choices,
    .choice_capacity = 2, .context = FM_PROJECTION_NODE(LEVEL)};
static const struct x70_menu_item clear_item = {.context = FM_PROJECTION_NODE(CLEAR)};
static const struct x70_menu_item count_item = {.context = FM_PROJECTION_NODE(COUNT_ROW)};
static const struct x70_menu_item hidden_item = {.context = FM_PROJECTION_NODE(HIDDEN)};
static const struct x70_menu_item list_items[] = {
    {.context = FM_PROJECTION_COMPUTED(LIST, 0u)}, {.context = FM_PROJECTION_COMPUTED(LIST, 1u)},
    {.context = FM_PROJECTION_COMPUTED(LIST, 2u)}};

/* The two records of each place, and the page the places share. */
static const struct x70_menu_item shared_page;
static const struct x70_menu_item places[] = {
    {.context = FM_PROJECTION_COMPUTED(PAGES, 0u), .choice_capacity = 2},
    {.context = FM_PROJECTION_COMPUTED(PAGES, 1u), .choice_capacity = 2}};
static const struct x70_menu_item openers[] = {
    {.context = FM_PROJECTION_COMPUTED(PAGES, 0u), .open_page = &shared_page},
    {.context = FM_PROJECTION_COMPUTED(PAGES, 1u), .open_page = &shared_page}};
static const struct x70_menu_item page_items[] = {
    {.context = FM_PROJECTION_PAGE_ROW(PAGES, 0u), .parent_item = &shared_page, .choice_capacity = 2},
    {.context = FM_PROJECTION_PAGE_ROW(PAGES, 1u), .parent_item = &shared_page, .choice_capacity = 2},
    {.context = FM_PROJECTION_PAGE_ROW(PAGES, 2u), .parent_item = &shared_page, .choice_capacity = 2}};
static const struct x70_menu_item *page_opener, *refreshed;
const struct xpp_menu_item *x70_menu_page_opener(void) { return page_opener; }
void xpp_menu_refresh_committed_page(const struct xpp_menu_item *page) { refreshed = page; }

static void computed_pages(void)
{
    const struct x70_menu_choices *choices = &FM_Projection_computedChoices;
    /* A value opens its chooser, whose choices are its action's. */
    assert(FM_Projection_visible(&places[0]) && !FM_Projection_visible(&openers[0]));
    assert(choices->opens(&places[0]) && choices->count(&places[0]) == 2 && choices->current(&places[0]) == 1);
    choices->apply(&places[0], 0);
    assert(level == -2);
    level = 7;
    /* A page opens the shared page, which lists nothing while it is closed. */
    assert(!FM_Projection_visible(&places[1]) && FM_Projection_visible(&openers[1]));
    assert(!FM_Projection_visible(&page_items[0]) && !choices->count(&page_items[0]));
    assert(!strcmp(FM_Projection_pageTitle(&shared_page), ""));
    page_opener = &openers[1];
    assert(!strcmp(FM_Projection_pageTitle(&shared_page), "PAGE"));
    assert(FM_Projection_visible(&page_items[0]) && !strcmp(FM_Projection_labelText(&page_items[0]), "INNER"));
    assert(choices->opens(&page_items[0]) && !strcmp(choices->label(&page_items[0], 1), "HIGH"));
    /* A command acts in place; a page inside the page is left out. */
    clears = 0;
    assert(FM_Projection_visible(&page_items[1]) && !choices->opens(&page_items[1]));
    assert(!choices->count(&page_items[1]));
    (void)FM_Projection_activate(&page_items[1], 0x10);
    assert(clears == 1 && !FM_Projection_visible(&page_items[2]));
    /* Accepting a value on the page lists its rows again. */
    choices->commit(&places[0], 0);
    assert(!refreshed);
    choices->commit(&page_items[0], 0);
    assert(refreshed == &shared_page);
    page_opener = 0;
}

/* What the menu engine asks of every row while it builds stock's tables. */
static void building_reads_no_value(void)
{
    static const struct x70_menu_item item = {.dynamic_choices = &FM_Projection_choices,
        .choice_capacity = 2, .context = FM_PROJECTION_NODE(STOCK)};
    const struct x70_menu_choices *choices = item.dynamic_choices;
    assert(FM_Projection_visible(&item) && choices->count(&item) == 2);
    assert(!strcmp(FM_Projection_labelText(&item), "STOCK") && !strcmp(choices->label(&item, 1), "HIGH"));
    assert(!asked);
    assert(choices->current(&item) == 1 && asked);
}

static void values(void)
{
    const struct x70_menu_choices *choices = level_item.dynamic_choices;
    assert(choices->count(&level_item) == 2 && choices->current(&level_item) == 1);
    assert(!strcmp(choices->label(&level_item, 0), "LOW"));
    assert(choices->allowed(&level_item, 0) && !choices->allowed(&level_item, 2));
    /* The cursor moves to LOW, and DISP/BACK puts HIGH back. */
    choices->apply(&level_item, 0);
    assert(level == -2 && changes == 1 && choices->current(&level_item) == 0);
    choices->apply(&level_item, 1);
    assert(level == 7 && changes == 2);
    locked = 1;
    choices->apply(&level_item, 0);
    assert(!choices->allowed(&level_item, 0) && level == 7 && changes == 2);
    locked = 0;
    /* A value that is none of the choices shows none. */
    level = 3;
    assert(choices->current(&level_item) == -1);
    level = 7;
}

/* A distance between two listed ones survives a look through the list. */
static void restored_value(void)
{
    static const struct x70_menu_item exact_item = {.dynamic_choices = &FM_Projection_restoredChoices,
        .choice_capacity = 2, .context = FM_PROJECTION_NODE(EXACT)};
    const struct x70_menu_choices *choices = exact_item.dynamic_choices;
    assert(FM_Projection_choiceRequiresConfirmation(&exact_item));
    assert(!FM_Projection_choiceRequiresConfirmation(&level_item));
    assert(!FM_Projection_choiceRequiresConfirmation(&clear_item));
    assert(FM_Action_keepChoiceOnExit(7, (uint32_t)-2, true, false, false));
    assert(!FM_Action_keepChoiceOnExit(7, (uint32_t)-2, true,
                                        FM_Projection_choiceRequiresConfirmation(&exact_item), false));
    assert(!FM_Action_keepChoiceOnExit(FM_ACTION_NONE, 1, true, false, false));
    assert(!FM_Action_keepChoiceOnExit(7, 7, true, false, false));
    assert(!FM_Action_keepChoiceOnExit(7, 1, false, false, false));
    assert(!FM_Action_keepChoiceOnExit(7, 1, true, false, true));
    level = 3;
    assert(choices->current(&exact_item) == -1);
    choices->checkpoint(&exact_item);
    choices->apply(&exact_item, 0);
    assert(level == -2);
    choices->restore(&exact_item);
    assert(level == 3);
    level = 7;
}

static void rows_and_commands(void)
{
    FM_PROJECTION_TEXT(text);
    assert(FM_Projection_visible(&level_item) && !FM_Projection_visible(&hidden_item));
    assert(FM_Projection_activate(&clear_item, 0x10) == X70_MENU_KEY_TO_STOCK(9) && clears == 1);
    assert(FM_Projection_activate(&count_item, 0x10) == 0 && clears == 1);
    FM_Projection_fnRun(&(struct x70_menu_item){.context = FM_ID_MOD_FIRST + 1});
    assert(clears == 2);
    assert(FM_Projection_valueText(&count_item, &text) && !strcmp(text.utf8, "12"));
    level = -2;
    assert(!FM_Projection_valueText(&count_item, &text));
    level = 7;

    assert(!strcmp(FM_Projection_labelText(&list_items[1]), "SECOND"));
    assert(FM_Projection_visible(&list_items[1]) && !FM_Projection_visible(&list_items[2]));
    rows = 1;
    assert(!FM_Projection_visible(&list_items[1]) && FM_Projection_visible(&list_items[0]));
}

int main(void)
{
    building_reads_no_value();
    values();
    restored_value();
    rows_and_commands();
    computed_pages();
    return 0;
}
