/* X70 1.10: the views of Focalized UI that stock's rows name. */
#include "MenuQuickSlots.h"
#include "MenuStack.h"
#include "api.h"
#include "direct_actions.h"
#include "fm_action_declare.h"
#include "fm_menu_declarations.h"
#include "fm_stock_menu_native.h"
#include "menu_tabs.h"
#include "menu_live_picker.h"
#include "playback_operation.h"
#include "rows_x70_110.h"
#include "target_facts.generated.h"
#include "stock_screen_facts.h"
#include "ui/menus/selection_renderer_views.h"
#include "x70_menu_rows.h"
#include "x70_menu_types.h"

extern int Focalized_recipeEditorStockView(const struct x70_menu_row *,
                                           struct FM_MenuNode *) __attribute__((weak));
extern int Focalized_framingGuidelineStockView(const struct x70_menu_node *,
                                              struct FM_MenuNode *) __attribute__((weak));

/* Stock's own table of menu roots holds the shooting menu at role 1. */
#define SHOOTING_ROOT 1

#ifdef FOCALIZED_SETP_PLAY_DISPMODE
int Focalized_directPlaybackAspect(unsigned int key);

static const struct FM_ActionChoiceDeclaration playback_aspects[] = {
    {.caption = "16:9", .value = 0},
    {.caption = "3:2", .value = 1},
};

static int playback_aspect_current(uint32_t item)
{
    (void)item;
    return (int)ui_setting_current_value(FOCALIZED_SETP_PLAY_DISPMODE);
}

static enum FM_Result playback_aspect_apply(uint32_t item, int key)
{
    (void)item;
    return Focalized_directPlaybackAspect((unsigned int)key) == FOCALIZED_DIRECT_DONE ?
        FM_Result_DONE : FM_Result_REJECTED;
}

FM_ACTION(playback_display_aspect, .label = "DISP ASPECT", .read = playback_aspect_current,
    .write = playback_aspect_apply, FM_CHOICES(playback_aspects));
#endif

/* The row's declaration. A leaf row of an action table opens no node of its
 * own: its declaration is the one keyed under its parent. */
static const struct Focalized_RowDeclaration *Focalized_menuDeclaration(
    const struct x70_menu_row *row)
{
    return row->parent ? Focalized_RowDeclaration_x70_110(row->parent,
        row->node ? row->node : row->child, (int)row->key) : 0;
}

/* Whether row `id` is listed on a top-level menu, stock's or the
 * arrangement shown for it, past the groups that head its sections. */
static int Focalized_topLevelRow(FM_MenuId id)
{
    static const FM_StockMenuPlace tops[] = {FM_STOCK_MENU_PLACE_SHOOTING, FM_STOCK_MENU_PLACE_PLAYBACK, FM_STOCK_MENU_PLACE_SETUP};
    struct FM_MenuNode node;
    FM_MenuId page = FM_Menu_getParentId(id);
    unsigned int at;
    while (page != FM_MENU_NONE && Focalized_resolveNode(page, &node) &&
           node.kind == FM_MenuKind_GROUP)
        page = FM_Menu_getParentId(page);
    for (at = 0; page != FM_MENU_NONE && at < sizeof tops / sizeof tops[0]; ++at) {
        const FM_MenuId top = FM_Menu_placeId(tops[at]);
        if (page == top || page == Focalized_pageArrangement(top)) return 1;
    }
    return 0;
}

/* Stock draws its RIGHT arrow on the focused row of a top-level menu, a row a
 * mod declares there included, and of a list unless its predicate hides it
 * there (ERASE's operations, LENS 2-4 of MOUNT ADAPTOR SETTING). A row a mod
 * declares in a list keeps its kind's arrow. */
int Focalized_rowDisclosure(FM_MenuId id)
{
    const struct x70_menu_node *parent;
    struct x70_menu_row row;
    unsigned int raw;
    if (Focalized_topLevelRow(id)) return 1;
    if (!FM_StockMenu_nativeRow(id, &parent, &raw) ||
        x70_menu_node_raw_row(parent, raw, &row) < 0 || row.item) return -1;
    const struct ov48u_selection_value_request request = {
        .event = parent->index_0, .setting = parent->id_8, .value = (int)row.key,
    };
    return !overlay_alternate_choice_is_enabled(&request);
}

int Focalized_titledByFocus(const struct FM_MenuNode *node)
{
    return node->detail_view == FM_VIEW_MenuQuickSlots;
}

unsigned int ui_translate_setting_value(int phase, unsigned int menu_key, int setting);

/* Stock enters a page on the key ui_translate_setting_value answers for its
 * descent (phase 0x10), as ui_menu_rebuild_visible_rows does. */
FM_MenuId Focalized_openingRow(FM_MenuId page)
{
    const struct x70_menu_node *node = FM_StockMenu_node(page);
    unsigned int raw, key;
    if (!node || !node->children_18) return FM_MENU_NONE;
    key = ui_translate_setting_value(0x10, (unsigned int)node->index_0, node->id_8);
    for (raw = 0; node->children_18[raw].key != X70_MENU_CHILD_END_KEY; ++raw)
        if ((unsigned int)node->children_18[raw].key == key) return FM_StockMenu_rowId(node, raw);
    return FM_MENU_NONE;
}

void FM_StockMenu_views(const struct x70_menu_row *row, struct FM_MenuNode *node)
{
#ifdef FOCALIZED_SETP_PLAY_DISPMODE
    if (row->setting == FOCALIZED_SETP_PLAY_DISPMODE) {
        node->kind = FM_MenuKind_VALUE;
        node->action = FM_ACTION_playback_display_aspect;
        node->target = FM_MENU_NONE;
        return;
    }
#endif
    const struct Focalized_RowDeclaration *declaration =
        Focalized_menuDeclaration(row);
    if (declaration && declaration->behavior == FOCALIZED_ROW_RANGE) {
        /* The page anchor also identifies its opening row's stock action. */
        node->kind = FM_MenuKind_VALUE;
        node->action = node->id;
        node->child_count = 0;
        node->target = FM_MENU_NONE;
        return;
    }
#ifdef FOCALIZED_NETWORK_PARAMETERS_POINTER
    if (node->kind == FM_MenuKind_PAGE && declaration &&
        (declaration->flags & FOCALIZED_ROW_NETWORK_DETAILS)) {
        node->detail_view = FM_VIEW_MenuNetworkDetails;
        return;
    }
#endif
    /* A button beside the FUNCTION (Fn) SETTING diagram shows the icon of
     * the function it holds. */
    if (Focalized_fnButtonsPage_x70_110(row->parent)) node->item_view = FM_VIEW_MenuFnButtonRow;
    if (node->kind == FM_MenuKind_PAGE && Focalized_fnButtonsPage_x70_110(row->node)) {
        /* FUNCTION (Fn) SETTING draws stock's body diagram beside its
         * buttons. */
        node->detail_view = FM_VIEW_MenuFnButtons;
        return;
    }
    if (node->kind == FM_MenuKind_PAGE && Focalized_MenuQuickSlots_page(row->node)) {
        /* EDIT/SAVE QUICK MENU's sixteen slots are tiles of their own. */
        node->detail_view = FM_VIEW_MenuQuickSlots;
        return;
    }
    if (node->kind == FM_MenuKind_PAGE && Focalized_MenuQuickSlots_slot(row)) {
        /* A slot holds the function assigned to it; its options are the
         * catalog of assignable functions. */
        Focalized_MenuQuickSlots_node(row, node);
        return;
    }
#ifdef FOCALIZED_ROTATE_SETTING
    if (node->kind == FM_MenuKind_PAGE && row->setting == FOCALIZED_ROTATE_SETTING) {
        node->detail_view = FM_VIEW_MenuRotate;
        return;
    }
#endif
#ifdef FOCALIZED_CROP_SETTING
    if (node->kind == FM_MenuKind_PAGE && row->setting == FOCALIZED_CROP_SETTING) {
        node->detail_view = FM_VIEW_MenuCrop;
        return;
    }
#endif
#ifdef FOCALIZED_RESIZE_SETTING
    if (node->kind == FM_MenuKind_PAGE &&
        x70_menu_node_setting(row->parent) == FOCALIZED_RESIZE_SETTING) {
        node->detail_view = FM_VIEW_MenuResize;
        return;
    }
#endif
#ifdef FOCALIZED_SLIDE_SHOW_SETTING
    if (node->kind == FM_MenuKind_PAGE &&
        x70_menu_node_setting(row->parent) == FOCALIZED_SLIDE_SHOW_SETTING) {
        node->detail_view = FM_VIEW_MenuSlideShow;
        return;
    }
#endif
#ifdef FOCALIZED_PRINT_ORDER_SETTING
    if (node->kind == FM_MenuKind_PAGE &&
        x70_menu_node_setting(row->parent) == FOCALIZED_PRINT_ORDER_SETTING) {
        node->detail_view = FM_VIEW_MenuPrintOrder;
        return;
    }
#endif
#ifdef FOCALIZED_DATE_SEARCH_SETTING
    if (node->kind == FM_MenuKind_PAGE && row->key == 0 &&
        x70_menu_node_setting(row->parent) == FOCALIZED_DATE_SEARCH_SETTING) {
        node->detail_view = FM_VIEW_MenuDateSearch;
        return;
    }
    if (node->kind == FM_MenuKind_PAGE &&
        row->key >= FOCALIZED_SEARCH_BY_UPLOAD_KEY && row->key <= FOCALIZED_SEARCH_BY_FAVORITES_KEY &&
        x70_menu_node_setting(row->parent) == FOCALIZED_DATE_SEARCH_SETTING) {
        node->detail_view = FM_VIEW_MenuImageSearchFilter;
        return;
    }
#endif
#ifdef FOCALIZED_PHOTOBOOK_CHOOSER_SCENE
    if (node->kind == FM_MenuKind_PAGE && row->key == 0 &&
        row->parent == menu_tree_roots[FOCALIZED_PHOTOBOOK_MAKE_ROLE]) {
        node->detail_view = FM_VIEW_MenuPhotobook;
        return;
    }
#endif
#ifdef FOCALIZED_RAW_EDIT_BUFFER_ADDRESS
    if (node->kind == FM_MenuKind_PAGE &&
        x70_menu_node_setting(row->child) == FOCALIZED_RAW_FIRST_SETTING + 5u) {
        node->detail_view = FM_VIEW_MenuRawWhiteBalanceShift;
        node->child_count = 0;
        return;
    }
#endif
    if ((node->kind == FM_MenuKind_PAGE || node->kind == FM_MenuKind_VALUE) && declaration &&
        declaration->behavior == FOCALIZED_ROW_STOCK_FLOW) {
        /* A row kept on stock's own flow shows stock's screen even when
         * stock's table lists rows under it: WIRELESS COMMUNICATION, SET-UP's
         * WIRELESS PC SAVE and PC SAVE, and RAW CONVERSION. */
        node->detail_view = FM_VIEW_StockScreen;
        return;
    }
    if ((node->kind == FM_MenuKind_VALUE || node->kind == FM_MenuKind_PAGE) &&
        Focalized_recipeEditorStockView && Focalized_recipeEditorStockView(row, node)) return;
    if (node->kind == FM_MenuKind_PAGE && node->child_count && declaration &&
        declaration->editor) {
        /* Stock lists the editor's fields as rows of its page (PRINTER
         * CONNECTION SETTING's SSID digits): the editor shows them. */
        node->detail_view = FM_VIEW_MenuEditor;
        node->child_count = 0;
        return;
    }
    if (node->kind == FM_MenuKind_VALUE) {
        /* A button's FUNCTION (Fn) SETTING assignment is stock's sheet over
         * the button: its own title and SET and CANCEL hints. */
        if (declaration && (declaration->flags & FOCALIZED_ROW_FN_ASSIGNMENT)) {
            node->detail_view = FM_VIEW_MenuFnAssignment;
            return;
        }
        if (row->parent != menu_tree_roots[SHOOTING_ROOT]) return;
        if (declaration && declaration->picker) {
            node->detail_view = FM_VIEW_MenuLivePicker;
            if (declaration->picker->variants && ui_setting_current_value(row->setting) == 0)
                Focalized_autoWbSummary(node);
        }
    } else if (node->kind == FM_MenuKind_PAGE && !node->child_count &&
               (FM_Id_item(node->id) || row->kind == X70_MENU_ROW_NATIVE)) {
        /* A native screen can be named by its row position or by an anchor. */
        node->detail_view = declaration && declaration->editor ?
            FM_VIEW_MenuEditor : declaration && declaration->frames ?
            FM_VIEW_MenuFrames : declaration && declaration->direct_confirmation ?
            FM_VIEW_MenuConfirmation : FM_VIEW_StockScreen;
    } else if (node->kind == FM_MenuKind_PAGE && node->child_count &&
               row->kind == X70_MENU_ROW_ACTIONS) {
        /* A page of operations is stock's popup over its row. */
        node->detail_view = FM_VIEW_MenuActions;
    } else if (node->kind == FM_MenuKind_PAGE && node->child_count &&
               row->kind == X70_MENU_ROW_CHECKLIST) {
        /* A page of check boxes is stock's window over it. */
        node->detail_view = FM_VIEW_MenuChecklist;
    }
}
