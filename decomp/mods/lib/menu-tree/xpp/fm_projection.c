/* The declared menus as rows of the X-Processor Pro and 4 stock menus. Every
 * row is read from the node it stands for and applied through its action. */
#include "target/fm_projection_a7.h"
#include "fm_action.h"
#include "../include/fm_menu_back.h"
#include "../include/fm_mod_menu.h"

#include <string.h>

enum { KEY_BACK = 9 };

/* The engine copies a label before it asks for the next one. */
static struct FM_Text text;
static int back_requested;
/* The command row being run, and what it answers the engine in place of the run's end. */
static const struct x70_menu_item *running;
static int native_answer;
static const struct x70_menu_item *answered_page;

/* The row that opened the shared page `page`, or null while it is closed. */
static const struct x70_menu_item *opener_of(const struct x70_menu_item *page)
{
    const struct x70_menu_item *opener = x70_menu_page_opener();
    return page && opener && opener->open_page == page ? opener : 0;
}

static FM_MenuId node_id(const struct x70_menu_item *item)
{
    const unsigned int place = (item->context & ~FM_PROJECTION_SHARED_PAGE) >> 16;
    FM_MenuId list = FM_Id_make((uint16_t)(item->context & 0xffffu), 0);
    if (item->context & FM_PROJECTION_SHARED_PAGE) {
        const struct x70_menu_item *opener = opener_of(item->parent_item);
        list = opener ? node_id(opener) : FM_MENU_NONE;
    }
    if (!place || list == FM_MENU_NONE)
        return list;
    return FM_ModMenu_computedRow(list, (int)place - 1);
}

/* The engine reads its rows while it builds stock's tables, before any menu
 * is up, so the answer comes from the mod that declares the node. */
static int node_of(const struct x70_menu_item *item, struct FM_MenuNode *out)
{
    const FM_MenuId id = node_id(item);
    return id != FM_MENU_NONE && FM_ModMenu_ownNode(id, out) == FM_Result_DONE;
}

static int action_of(const struct x70_menu_item *item, struct FM_MenuNode *node, struct FM_Action *out)
{
    return node_of(item, node) && node->action != FM_ACTION_NONE &&
        FM_Action_get(node->action, out) == FM_Result_DONE;
}

static unsigned int choice_count(const struct x70_menu_item *item)
{
    struct FM_MenuNode node;
    struct FM_Action action;
    /* Asked while stock's tables are built: no value is read. */
    if (!node_of(item, &node) || node.action == FM_ACTION_NONE ||
        FM_Action_describe(node.action, &action) != FM_Result_DONE || action.count <= 0)
        return 0;
    return (unsigned int)action.count < item->choice_capacity ? (unsigned int)action.count : item->choice_capacity;
}

static int option_at(const struct x70_menu_item *item, unsigned int index, FM_ActionId *id,
                     struct FM_ActionOption *out)
{
    struct FM_MenuNode node;
    if (!node_of(item, &node) || node.action == FM_ACTION_NONE)
        return 0;
    *id = node.action;
    return FM_Action_getOption(node.action, (int)index, out) == FM_Result_DONE;
}

static const char *choice_label(const struct x70_menu_item *item, unsigned int index)
{
    struct FM_ActionOption option;
    FM_ActionId id;
    text.utf8[0] = 0;
    if (option_at(item, index, &id, &option))
        text = option.caption;
    return text.utf8;
}

static int choice_current(const struct x70_menu_item *item)
{
    struct FM_MenuNode node;
    struct FM_Action action;
    if (!action_of(item, &node, &action) || action.current == FM_ACTION_NONE)
        return -1;
    return FM_Action_optionIndex(node.action, action.current);
}

static void choice_apply(const struct x70_menu_item *item, unsigned int index)
{
    struct FM_ActionOption option;
    FM_ActionId id;
    if (option_at(item, index, &id, &option))
        (void)FM_Action_apply(id, option.key);
}

static int choice_allowed(const struct x70_menu_item *item, unsigned int index)
{
    struct FM_ActionOption option;
    struct FM_MenuNode node;
    FM_ActionId id;
    return node_of(item, &node) && node.status == FM_MenuStatus_ENABLED &&
        option_at(item, index, &id, &option) && option.allowed && FM_Action_isEnabled(id);
}

/* A computed row's option may name the caption stock draws for the value. */
unsigned int FM_Projection_choiceResource(const struct x70_menu_item *item, unsigned int index)
{
    struct FM_ActionOption option;
    FM_ActionId id;
    return option_at(item, index, &id, &option) ? option.caption.resource : 0;
}

int FM_Projection_choiceRequiresConfirmation(const struct x70_menu_item *item)
{
    if (!item || (item->dynamic_choices != &FM_Projection_choices &&
                  item->dynamic_choices != &FM_Projection_restoredChoices &&
                  item->dynamic_choices != &FM_Projection_computedChoices)) return 0;
    struct FM_MenuNode node;
    struct FM_Action action;
    return !action_of(item, &node, &action) || action.requires_confirmation;
}

static int choice_opens(const struct x70_menu_item *item)
{
    struct FM_MenuNode node;
    return node_of(item, &node) && node.kind == FM_MenuKind_VALUE;
}

/* A value on a shared page can change which rows the page lists. */
static void choice_commit(const struct x70_menu_item *item, unsigned int index)
{
    (void)index;
    if (item->context & FM_PROJECTION_SHARED_PAGE)
        xpp_menu_refresh_committed_page(item->parent_item);
}

const struct x70_menu_choices FM_Projection_choices = {
    .count = choice_count,
    .label = choice_label,
    .current = choice_current,
    .apply = choice_apply,
    .allowed = choice_allowed,
};

static void choice_checkpoint(const struct x70_menu_item *item)
{
    struct FM_MenuNode node;
    if (node_of(item, &node))
        FM_Action_checkpoint(node.action);
}

static void choice_restore(const struct x70_menu_item *item)
{
    struct FM_MenuNode node;
    if (node_of(item, &node))
        FM_Action_restore(node.action);
}

const struct x70_menu_choices FM_Projection_restoredChoices = {
    .count = choice_count,
    .label = choice_label,
    .current = choice_current,
    .apply = choice_apply,
    .allowed = choice_allowed,
    .checkpoint = choice_checkpoint,
    .restore = choice_restore,
};

const struct x70_menu_choices FM_Projection_computedChoices = {
    .count = choice_count,
    .label = choice_label,
    .current = choice_current,
    .apply = choice_apply,
    .allowed = choice_allowed,
    .commit = choice_commit,
    .opens = choice_opens,
};

FM_MenuId FM_Projection_rowNode(const struct x70_menu_item *item)
{
    return item && item->visible == FM_Projection_visible ? node_id(item) : FM_MENU_NONE;
}

int FM_Projection_rowOwn(const struct x70_menu_item *item)
{
    if (item->visible != FM_Projection_visible) return 1;
    return item->context >> 16 ? -1 : 0;
}

int FM_Projection_visible(const struct x70_menu_item *item)
{
    struct FM_MenuNode node;
    if (!node_of(item, &node) || node.status == FM_MenuStatus_HIDDEN)
        return 0;
    /* A computed list has two records at each place: one opens the shared
     * page and the other shows every other kind of row. A page inside that
     * page has none. */
    return !(item->context >> 16) || (node.kind == FM_MenuKind_PAGE) == (item->open_page != 0);
}

void FM_Projection_run(const struct x70_menu_item *item)
{
    struct FM_MenuNode node;
    struct FM_Action action;
    if (action_of(item, &node, &action) && node.status == FM_MenuStatus_ENABLED && action.enabled)
        (void)FM_Action_apply(node.action, FM_ACTION_NONE);
}

void FM_Projection_fnRun(const struct x70_menu_item *item)
{
    (void)FM_Action_apply(FM_Id_make((uint16_t)item->context, 0), FM_ACTION_NONE);
}

/* A command runs in place; one that asks to leave its page answers with BACK. */
int FM_Projection_activate(const struct x70_menu_item *item, int event)
{
    (void)event;
    back_requested = 0;
    native_answer = 0;
    running = item;
    FM_Projection_run(item);
    running = 0;
    if (native_answer) {
        answered_page = item->parent_item;
        return native_answer;
    }
    return back_requested ? X70_MENU_KEY_TO_STOCK(KEY_BACK) : 0;
}

int FM_Projection_answer(int answer)
{
    if (!running)
        return 0;
    native_answer = answer;
    return 1;
}

void FM_Projection_returnToRow(void)
{
    if (answered_page)
        xpp_menu_refresh_committed_page(answered_page);
}

/* A row that only shows text takes the key and does nothing. */
int FM_Projection_show(const struct x70_menu_item *item, int event)
{
    (void)item;
    (void)event;
    return 0;
}

/* The command's row answers with BACK (FM_Projection_activate). */
static void request_back(void)
{
    back_requested = 1;
}
FM_ON(FM_MenuBack, request_back);

/* Stock's menu cannot be closed from a command here. */
enum FM_Result FM_Menu_close(void)
{
    return FM_Result_REJECTED;
}

const char *FM_Projection_labelText(const struct x70_menu_item *item)
{
    struct FM_MenuNode node;
    text.utf8[0] = 0;
    if (node_of(item, &node))
        text = node.label;
    return text.utf8;
}

const char *FM_Projection_pageTitle(const struct x70_menu_item *page)
{
    const struct x70_menu_item *opener = opener_of(page);
    text.utf8[0] = 0;
    return opener ? FM_Projection_labelText(opener) : text.utf8;
}

unsigned int FM_Projection_valueText(const struct x70_menu_item *item, struct FM_ProjectionText *out)
{
    struct FM_MenuNode node;
    out->utf8[0] = 0;
    if (node_of(item, &node))
        memcpy(out->utf8, node.value.utf8, sizeof out->utf8);
    /* An empty text keeps the caption stock would draw. */
    return out->utf8[0] ? XPP_MENU_TEXT_WORD(out->resource) : 0;
}
