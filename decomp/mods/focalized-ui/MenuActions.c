/* A page of operations (PROTECT: FRAME, SET ALL, RESET ALL) or of check
 * boxes (DISP. CUSTOM SETTING), shown as the toolkit's option list over the
 * row that opens it. Choosing an operation opens it in the list's place; a
 * page of check boxes is a window over the page beneath whose OK flips the
 * focused box and stays. */
#include "MenuStack.h"

#include "OptionList.h"
#include "fm_action.h"
#include "fm_menu_declare.h"
#include "focal_components.h"
#include "focal_ui.h"
#include "menu_observation.h"
#include <string.h>

/* As many rows as the observation describes: DISP. CUSTOM SETTING lists 22
 * on the X70 and 23 on the X-E2S. */
#define ACTIONS FOCALIZED_MENU_OBSERVED_ROWS

struct menu_actions {
    struct MenuOverlay overlay;
    struct Focal_OptionListSource source;
    struct Focal_OptionListDelegate delegate;
    struct Focal_FocusRequest focus;
    struct Focal_Row title;
    FM_MenuId page;
    FM_MenuId shown[ACTIONS];   /* the page's children that are shown */
    int count, focused, checklist;
};

/* Whether page "page" is stock's window of check boxes. */
static int Focalized_MenuActions_checklist(FM_MenuId page_id)
{
    struct FM_MenuNode page;
    return FM_Menu_getNode(page_id, &page) == FM_Result_DONE &&
        FM_MenuView_function(page.detail_view) == MenuChecklist;
}

/* The shown children of page "page", in order: up to "capacity" of them in
 * "shown". Returns how many it listed. */
static int Focalized_MenuActions_list(FM_MenuId page_id, FM_MenuId *shown, int capacity)
{
    struct FM_MenuNode page, child;
    int index, count = 0;
    if (FM_Menu_getNode(page_id, &page) != FM_Result_DONE) return 0;
    for (index = 0; index < page.child_count && count < capacity; ++index) {
        const FM_MenuId id = FM_Menu_getChildId(page_id, index);
        if (!Focalized_resolveNode(id, &child) || child.status == FM_MenuStatus_HIDDEN)
            continue;
        shown[count++] = id;
    }
    return count;
}

/* Shown child "index" of "page", with how many rows it lists. FM_MENU_NONE
 * when index is past the end. */
static FM_MenuId Focalized_MenuActions_child(FM_MenuId page_id, int index, int *count)
{
    struct FM_MenuNode page, child;
    FM_MenuId found = FM_MENU_NONE;
    int at, listed = 0;
    if (FM_Menu_getNode(page_id, &page) == FM_Result_DONE) {
        for (at = 0; at < page.child_count; ++at) {
            const FM_MenuId id = FM_Menu_getChildId(page_id, at);
            if (!Focalized_resolveNode(id, &child) ||
                child.status == FM_MenuStatus_HIDDEN) continue;
            if (listed++ == index) found = id;
        }
    }
    if (count) *count = listed;
    return found;
}

/* The page's shown children, read again on every pass. */
static void Focalized_MenuActions_read(struct menu_actions *actions)
{
    actions->count = Focalized_MenuActions_list(actions->page, actions->shown, ACTIONS);
}

/* The key a stock DISP. CUSTOM SETTING row holds while its item is shown.
 * Stock's overlay_draw_choice_marker draws the checked box for 0. */
#define DISPLAY_ITEM_SHOWN 0u

/* Whether the box of "action" is checked. A TOGGLE's options are off (0) and
 * on (1); a stock row's own two-key table is a display item's. */
static int Focalized_MenuActions_checked(const struct FM_Action *action)
{
    return action->kind == FM_ActionKind_TOGGLE ? action->current != 0 :
        action->current == DISPLAY_ITEM_SHOWN;
}

/* A check box row shows its label and the box its ON/OFF choice holds; the
 * value text and the stock artwork are the box's. A body whose box is a
 * plain row that toggles itself keeps the kind its own row reader gave it. */
static void Focalized_MenuActions_box(FM_MenuId id, struct Focal_Row *row)
{
    struct FM_MenuNode node;
    struct FM_Action action;
    if (!Focalized_resolveNode(id, &node) ||
        FM_Action_get(node.action, &action) != FM_Result_DONE) return;
    if (action.current != FM_ACTION_NONE)
        row->kind = Focalized_MenuActions_checked(&action) ?
            FOCAL_ROW_KIND_CHECKBOX_ON : FOCAL_ROW_KIND_CHECKBOX_OFF;
    row->opens = 0;
    row->value.utf8[0] = 0;
    row->icon_role = FOCAL_ASSET_NONE;
    row->icon_vector = row->icon_glyph = 0;
    row->value_icon_role = FOCAL_ASSET_NONE;
    row->value_vector = 0;
    row->value_vector_role = FOCAL_ASSET_NONE;
}

int Focalized_MenuActions_describe(FM_MenuId page, int index, struct Focal_Row *out)
{
    int count = 0;
    const FM_MenuId id = Focalized_MenuActions_child(page, index, &count);
    if (!out || index < 0 || index >= count || !Focalized_MenuRows_describe(id, out))
        return 0;
    out->opens = 0;
    if (Focalized_MenuActions_checklist(page)) Focalized_MenuActions_box(id, out);
    return 1;
}

static int Focalized_MenuActions_row(const void *context, unsigned int index, struct Focal_Row *out)
{
    const struct menu_actions *actions = context;
    if (index >= (unsigned int)actions->count ||
        !Focalized_MenuRows_describe(actions->shown[index], out)) return 0;
    /* Stock's popup of operations draws no arrow (ERASE: BACK, FRAME,
     * SELECTED FRAMES, ALL FRAMES). */
    out->opens = 0;
    if (actions->checklist) {
        Focalized_MenuActions_box(actions->shown[index], out);
        if (out->kind == FOCAL_ROW_KIND_CHECKBOX_ON || out->kind == FOCAL_ROW_KIND_CHECKBOX_OFF)
            Focalized_MenuObservation_optionBox((int)index, actions->shown[index],
                                                out->kind == FOCAL_ROW_KIND_CHECKBOX_ON);
    }
    return 1;
}

static int Focalized_MenuActions_allowed(const void *context, uint32_t index)
{
    const struct menu_actions *actions = context;
    struct FM_MenuNode node;
    return index < (uint32_t)actions->count &&
        Focalized_resolveNode(actions->shown[index], &node) &&
        node.status == FM_MenuStatus_ENABLED && node.kind != FM_MenuKind_INFO;
}

__attribute__((weak)) FM_MenuId Focalized_openingRow(FM_MenuId page)
{
    (void)page;
    return FM_MENU_NONE;
}

static int Focalized_MenuActions_current(const void *context)
{
    (void)context;
    return -1;
}

static void Focalized_MenuActions_observe(const struct menu_actions *actions)
{
    int index;
    Focalized_MenuObservation_beginOptions(
        actions->checklist ? FOCALIZED_MENU_OPTIONS_CHECKLIST : FOCALIZED_MENU_OPTIONS_OPERATIONS,
        actions->page, FM_ACTION_NONE, FM_ACTION_NONE);
    for (index = 0; index < actions->count; ++index) {
        struct FM_MenuNode node;
        const int known = Focalized_resolveNode(actions->shown[index], &node);
        if (index == actions->focused)
            Focalized_MenuObservation_optionText(known ? node.label.utf8 : "");
        Focalized_MenuObservation_operation(actions->shown[index],
            known && node.status == FM_MenuStatus_ENABLED && node.kind != FM_MenuKind_INFO,
            known && (node.kind == FM_MenuKind_COMMAND ||
                      (node.kind == FM_MenuKind_PAGE &&
                       FM_MenuView_function(node.detail_view) == MenuConfirmation)));
    }
    Focalized_MenuObservation_endOptions(
        actions->focused >= 0 && actions->focused < actions->count ?
            actions->shown[actions->focused] : FM_ACTION_NONE,
        actions->count, actions->focused);
}

/* The operation it opens on: the one it was asked for, else the one stock
 * opens on (SLIDE SHOW's last style, RESIZE's last size), when it can be
 * chosen; else the first that can. */
static int Focalized_MenuActions_opening(const struct menu_actions *actions,
                                         FM_MenuId focused)
{
    int index;
    if (focused == FM_MENU_NONE) focused = Focalized_openingRow(actions->page);
    if (focused != FM_MENU_NONE) {
        for (index = 0; index < actions->count; ++index)
            if (actions->shown[index] == focused &&
                Focalized_MenuActions_allowed(actions, (uint32_t)index)) return index;
    }
    for (index = 0; index < actions->count; ++index)
        if (Focalized_MenuActions_allowed(actions, (uint32_t)index)) return index;
    return 0;
}

static void Focalized_MenuActions_focused(void *context, unsigned int index)
{
    struct menu_actions *actions = context;
    actions->focused = (int)index;
    Focalized_MenuActions_observe(actions);
}

/* OK on a check box applies the page row's other ON/OFF choice. A box the
 * body toggles itself runs the row's own command instead (the X-T20's DISP.
 * CUSTOM SETTING rows write their stock property there). Returns 1 for a
 * check box, which stays in the window. */
static int Focalized_MenuActions_flip(FM_MenuId id)
{
    struct FM_MenuNode node;
    struct FM_Action action;
    struct FM_ActionOption option;
    uint32_t other = FM_ACTION_NONE;
    int index;
    if (!Focalized_resolveNode(id, &node)) return 0;
    if (node.kind != FM_MenuKind_VALUE ||
        FM_Action_get(node.action, &action) != FM_Result_DONE) {
        (void)FM_Action_apply(node.action, FM_ACTION_NONE);
        return 1;
    }
    for (index = 0; index < action.count; ++index)
        if (FM_Action_getOption(node.action, index, &option) == FM_Result_DONE &&
            option.key != action.current) {
            if (option.allowed) other = option.key;
            break;
        }
    if (other != FM_ACTION_NONE &&
        FM_Action_apply(node.action, other) == FM_Result_DONE)
        Focalized_MenuObservation_applied(id, node.action, other);
    return 1;
}

static void Focalized_MenuActions_chosen(void *context, unsigned int index)
{
    struct menu_actions *actions = context;
    struct FM_MenuNode node;
    if (!Focalized_MenuActions_allowed(actions, index)) return;
    if (actions->checklist && Focalized_MenuActions_flip(actions->shown[index])) {
        Focal_relayout(actions);
        return;
    }
    /* Stock's BACK row links to the page this one opens from: it leaves the
     * page rather than opening a second copy of the page beneath. */
    if (Focalized_resolveNode(actions->shown[index], &node) &&
        node.id == FM_Menu_getParentId(actions->page)) {
        actions->overlay.dismiss(actions->overlay.context);
        return;
    }
    actions->overlay.open(actions->overlay.context, actions->shown[index]);
}

static void Focalized_MenuActions_dismissed(void *context)
{
    struct menu_actions *actions = context;
    /* A window of check boxes closes at once, as stock's does: the page
     * beneath is back on the frame BACK is read. */
    if (actions->checklist) {
        actions->overlay.dismiss(actions->overlay.context);
        actions->overlay.dismissed(actions->overlay.context);
        return;
    }
    actions->overlay.dismiss(actions->overlay.context);
}

static void Focalized_MenuActions_movedOut(void *context)
{
    struct menu_actions *actions = context;
    actions->overlay.dismissed(actions->overlay.context);
}

/* The window a page of operations or of check boxes opens. */
static void Focalized_MenuListOverlay(const struct FM_MenuView *view, int checklist)
{
    FOCAL_COMPONENT(MenuActions) {
        struct menu_actions *actions = FOCAL_STATE(struct menu_actions);
        const struct MenuOverlay *overlay = Focalized_MenuStack_overlay();
        if (!actions || !view || !overlay) return;
        Focalized_MenuObservation_pickerList(FOCAL_ID("operations").id);
        actions->overlay = *overlay;
        actions->page = view->id;
        Focalized_MenuActions_read(actions);
        actions->checklist = checklist;
        if (!actions->focus.serial) {
            actions->focused = Focalized_MenuActions_opening(actions, overlay->focused);
            actions->focus.index = (uint32_t)actions->focused;
            actions->focus.serial = 1;
            Focalized_MenuActions_observe(actions);
        }
        actions->source = (struct Focal_OptionListSource){
            .row = Focalized_MenuActions_row,
            .allowed = Focalized_MenuActions_allowed,
            .current = Focalized_MenuActions_current,
        };
        actions->delegate = (struct Focal_OptionListDelegate){
            .focused = Focalized_MenuActions_focused,
            .chosen = Focalized_MenuActions_chosen,
            .dismissed = Focalized_MenuActions_dismissed,
            .moved_out = Focalized_MenuActions_movedOut,
        };
        memset(&actions->title, 0, sizeof actions->title);
        Focal_textSet(&actions->title.label, view->node->label.utf8);
        FOCAL_OPTION_LIST(
            .id = FOCAL_ID("operations").id,
            .source = &actions->source,
            .delegate = &actions->delegate,
            .context = actions,
            .count = (unsigned int)actions->count,
            .current = -1,
            .focus = actions->focus,
            /* A page of check boxes is always the window over its row. */
            .title = actions->checklist || !overlay->anchor ? &actions->title : 0,
            .anchor = actions->checklist ? 0 : overlay->anchor,
            .underneath = overlay->underneath,
            .presented = overlay->presented,
            .accent = FOCAL_ACCENT_BLUE,
        );
    }
}

void MenuActions(const struct FM_MenuView *view) { Focalized_MenuListOverlay(view, 0); }
void MenuChecklist(const struct FM_MenuView *view) { Focalized_MenuListOverlay(view, 1); }
FM_MENU_VIEW(MenuActions);
FM_MENU_VIEW(MenuChecklist);
