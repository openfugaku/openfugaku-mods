#include "menu_state.h"
#include "confirmation.h"
#include "fm_menu_declarations.h"
#include "tap_navigation.h"
#include "focal_lazy_list.h"
#include "focal_presentation.h"
#include "OptionList.h"
#include "TabRail.h"
#include <string.h>
#include "iq_provider.h"
#include "../MenuStack.h"
#include "../assets.h"
#include "../custom_settings_x70_110.h"
#include "x70mod.h"
#include "../menu_rows.h"
#include "../menu_tabs.h"
#ifdef FM_MENU_my_menu
#include "../my_menu_views.h"
#endif
#include "x70_action_resources.h"
#include "focal_components.h"
#include "fm_mod_menu.h"
#include "fm_xpp_menu_rows.h"
#include "target/fm_projection_a7.h"
#include "fm_setup.h"
#include "xpp_focal_menu.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_lists.h"
#include "../menu_editor.h"
#include "../menu_live_picker.h"
#include "../menu_observation.h"
#include "live_picker.h"
#include "menu_arrangement.h"
#include "sections.h"
#include "fn_setting.h"
#if XPP_FOCAL_HAS_MY_MENU
#include "xpp_menu_my_menu.h"
#include "fm_action.h"
#endif

extern unsigned int FM_XppFocal_menuTab(void);
extern unsigned int FM_XppFocal_menuFocus(void);
extern unsigned int FM_XppFocal_menuTop(void);
extern int FM_XppFocal_menuRailFocused(void);
extern void FM_XppFocal_menuStatesInvalidate(void);
extern void FM_XppFocal_menuSectionRefresh(void);
extern void FM_XppFocal_menuInvalidate(void);
extern unsigned int FM_XppFocal_menuEditorRow(FM_MenuId id);
extern int FM_XppFocal_menuChecklistPage(FM_MenuId page);
extern int FM_XppFocal_editorForTable(unsigned int table_id,
                                        const struct Focal_Editor **out);
extern const char *FM_XppFocal_editorCaption(unsigned int resource);

/* Stock's row of a declared tree this tab lists itself. The declared page has its own views and
 * questions; stock's copy of it is a plain list. */
static int declared_tree_row(FM_MenuId id)
{
    unsigned int tab, row;
    if (!FM_XppMenu_rowOf(id, &tab, &row)) return 0;
    const struct xpp_menu_item *const item = xpp_menu_item_of_row_key(FM_XppMenu_rowKey(tab, row));
    return item && item->visible == FM_Projection_visible &&
        FM_Menu_getParentId(FM_Id_make((uint16_t)item->context, 0)) == FM_XppMenu_pageId(tab);
}

const char FM_SetupPage_backupDefaultName[] = FM_INTERNAL_BACKUP_PREFIX "_001.IMG";

#ifdef FM_MENU_fujimod_setup__dev_tools
extern const struct xpp_menu_item fujimod_set_up_item __attribute__((weak));
extern const struct xpp_menu_item fujimod_page_item __attribute__((weak));

static int native_setup_row(FM_MenuId id)
{
    unsigned int tab, row;
    return &fujimod_set_up_item && FM_XppMenu_rowOf(id, &tab, &row) &&
        FM_XppMenu_tabKey(tab) == XPP_FOCAL_SETUP_TAB_KEY &&
        xpp_menu_item_of_row_key(FM_XppMenu_rowKey(tab, row)) == &fujimod_set_up_item;
}

/* DEV TOOLS is a row of the shared Setup page here, so the page that holds it in stock's menu is
 * not listed beside it. */
int FM_ModMenu_rootShown(FM_MenuId root)
{
#ifdef FM_MENU_fujimod_set_up
    if (root == FM_Id_make(FM_MENU_fujimod_set_up, 0)) return 0;
#endif
    (void)root;
    return 1;
}

/* The declared page uses the native tools list and its existing stock handoffs. */
FM_MenuId FM_ModMenu_bodyPage(FM_MenuId page)
{
    if (page != FM_Id_make(FM_MENU_fujimod_setup__dev_tools, 0) || !&fujimod_page_item)
        return FM_MENU_NONE;
    const int tab = FM_XppMenu_tabOfKey(XPP_FOCAL_SETUP_TAB_KEY);
    if (tab < 0) return FM_MENU_NONE;
    for (unsigned int row = 0, count = FM_XppMenu_rowCount((unsigned int)tab); row < count; ++row) {
        const FM_MenuId setup = FM_XppMenu_rowId((unsigned int)tab, row);
        if (!native_setup_row(setup)) continue;
        const struct menu_table *table = xpp_menu_item_page_table(&fujimod_set_up_item);
        for (unsigned int raw = 0; raw < FM_XppStock_tableRows(table); ++raw)
            if (xpp_menu_item_of_row_key(table->rows[raw].key) == &fujimod_page_item)
                return FM_XppMenu_sectionRow(setup, raw);
        break;
    }
    return FM_MENU_NONE;
}
#endif

unsigned int Focalized_nativeMenuTop(void)
{
    return FM_XppFocal_menuTop();
}

void FM_XppMenu_changed(void)
{
    FM_XppFocal_menuStatesInvalidate();
    FM_XppFocal_menuSectionRefresh();
    Focalized_MenuStack_changed();
}

extern unsigned int FM_XppFocal_menuSectionPath(FM_MenuId *path, FM_MenuId *focused);
extern int FM_XppFocal_treePush(void *context, FM_MenuId page, FM_MenuId target, FM_MenuId *focused);
extern void FM_XppFocal_treePop(void *context, FM_MenuId page, FM_MenuId target, unsigned int levels);

extern void FM_XppFocal_treeRailFollow(int rail);
extern int FM_XppFocal_menuPageTitle(char *out, unsigned int capacity);
extern int FM_XppFocal_menuPageRow(unsigned int row, struct Focal_Row *out);

static void mirror_back(void *context)
{
    (void)context;
    FM_XppFocal_tapBack();
}

#if XPP_FOCAL_HAS_MY_MENU
static void mirror_group(struct MenuPageProps page, unsigned int group)
{
    FM_MenuId tabs[XPP_FOCAL_MENU_FIXED_TABS];
    struct Focalized_RailEntry entries[FOCALIZED_RAIL_ENTRIES];
    struct Focal_TabRailProps rail = {
        .rail_count = XPP_FOCAL_MENU_FIXED_TABS, .tab = (unsigned char)group,
        .focus_scope = page.preview ? FOCAL_FOCUS_SCOPE_TABS : FOCAL_FOCUS_SCOPE_ROWS,
    };
    if (Focalized_pageRail(FM_XppMenu_pageId(0), entries) < XPP_FOCAL_MENU_FIXED_TABS) {
        MenuListPage(page);
        return;
    }
    for (unsigned int tab = 0; tab < XPP_FOCAL_MENU_FIXED_TABS; ++tab) {
        tabs[tab] = FM_XppMenu_pageId(tab);
        rail.rail_entry[tab] = (unsigned char)tab;
        rail.rail_glyph[tab] = entries[tab].glyph;
        rail.rail_icon[tab] = entries[tab].icon;
        rail.rail_accent[tab] = entries[tab].accent;
        rail.rail_divider[tab] = entries[tab].divider;
    }
    CLAY(FOCAL_ID("my-menu-groups"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_LEFT_TO_RIGHT},
    }) {
        CLAY(FOCAL_ID("my-menu-group-rail"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(Focalized_pageRailWidth()), CLAY_SIZING_GROW(0)}},
        }) {
            Focal_TabRail(rail);
        }
        MenuListPage(page);
    }
    Focalized_MenuObservation_tabs(tabs, XPP_FOCAL_MENU_FIXED_TABS, (int)group, page.preview);
}
#endif

/* The element the mirrored list's focused row is drawn in, or 0. */
static uint32_t mirror_cell;

static void mirror_focus(void *context, FM_MenuId row, const FM_MenuId *within, int count,
                         uint32_t cell)
{
    (void)context;
    (void)row;
    (void)within;
    (void)count;
    mirror_cell = cell;
}

uint32_t FM_XppFocal_treeMirrorCell(void) { return mirror_cell; }

void FM_XppFocal_treeMirror(void)
{
    char title[FOCAL_TEXT_BYTES];
    if (!FM_XppFocal_menuPageTitle(title, sizeof title)) return;
    const volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    const int preview = state->child_key == XPP_FOCAL_MY_MENU_ADD_TABLE;
    FM_XppMenu_register();
    const struct MenuPageProps page = {
        .id = FM_XppMenu_mirrorPage(title, state->rows,
                                  FM_XppFocal_menuPageRow, preview ? 0 : FM_XppFocal_tapRow),
        .focused = FM_XppMenu_mirrorRow(state->row), .focus = mirror_focus, .back = mirror_back,
        .follow_page_focus = 1, .preview = preview,
    };
    FOCAL_KEYED(state->child_key) {
#if XPP_FOCAL_HAS_MY_MENU
        /* Stock selects the category and retains control of both focus scopes. */
        const unsigned int group = preview ? xpp_menu_current_visible_cursor() :
            (unsigned int)xpp_menu_my_menu_add_group(xpp_menu_current_table());
        if (group < XPP_FOCAL_MENU_FIXED_TABS)
            mirror_group(page, group);
        else
#endif
            MenuListPage(page);
    }
}

/* The grouped preference arranges native rows across the shooting tabs.
 * The tree reads the arrangement as a list of headings and native rows. */
static unsigned int grouped_list_index(unsigned int row)
{
    unsigned int index = row;
    for (unsigned int at = 0; at <= row; ++at)
        if (FM_XppFocal_shootingHeading(at)) ++index;
    return index;
}

static unsigned int grouped_native_index(unsigned int index, const char **heading)
{
    for (unsigned int row = 0, count = FM_XppFocal_menuGroupedRows(); row < count; ++row) {
        const char *title = FM_XppFocal_shootingHeading(row);
        if (title) {
            if (!index) {
                *heading = title;
                return row;
            }
            --index;
        }
        if (!index) return row;
        --index;
    }
    return ~0u;
}

static int grouped_row(unsigned int index, struct Focal_Row *out)
{
    const char *heading = 0;
    const unsigned int row = grouped_native_index(index, &heading);
    if (heading) {
        *out = (struct Focal_Row){.action_kind = FOCAL_ITEM_HEADING};
        Focal_textSet(&out->label, heading);
        return 1;
    }
    const struct FM_XppFocalShootingRow *native = FM_XppFocal_shootingRow(row);
    return native && FM_XppMenu_rowRead(native->tab, native->row, out);
}

static void grouped_activate(unsigned int index)
{
    const char *heading = 0;
    const unsigned int row = grouped_native_index(index, &heading);
    if (!heading && row != ~0u) {
        const struct FM_XppFocalShootingRow *native = FM_XppFocal_shootingRow(row);
        struct Focal_Row info;
        xpp_focal_confirm_named(native && FM_XppMenu_rowRead(native->tab, native->row, &info) ? &info : 0);
        FM_XppFocal_tapRow(row);
    }
}

static int is_grouped_page(FM_MenuId page)
{
    const int tab = FM_XppMenu_pageIndex(page);
    return FM_XppFocal_menuGroupedRows() && tab >= 0 && (unsigned int)tab < XPP_FOCAL_SHOOTING_TABS;
}

FM_MenuId Focalized_pageArrangement(FM_MenuId page)
{
    if (!is_grouped_page(page)) return page;
    const unsigned int rows = FM_XppFocal_menuGroupedRows();
    return FM_XppMenu_mirrorPage("SHOOTING MENU", grouped_list_index(rows - 1u) + 1u,
                                grouped_row, grouped_activate);
}

FM_MenuId Focalized_arrangementFocus(FM_MenuId page)
{
    if (!is_grouped_page(page)) return FM_MENU_NONE;
    return FM_XppMenu_mirrorRow(grouped_list_index(FM_XppFocal_menuFocus()));
}

FM_MenuId Focalized_arrangementPage(FM_MenuId page)
{
    if (!is_grouped_page(page)) return page;
    return FM_XppMenu_pageId(FM_XppFocal_menuTab());
}

/* The page of the rail tab beside listed row `index`: a heading's is its
 * section's. */
FM_MenuId Focalized_arrangementRowPage(FM_MenuId page, unsigned int index)
{
    const char *heading = 0;
    if (!is_grouped_page(page)) return page;
    const struct FM_XppFocalShootingRow *row = FM_XppFocal_shootingRow(grouped_native_index(index, &heading));
    return row ? FM_XppMenu_pageId(row->rail) : page;
}

int FM_XppFocal_groupedNativeRow(FM_MenuId id, unsigned int *row)
{
    const unsigned int index = FM_Id_item(id);
    if (id == FM_MENU_NONE || id != FM_XppMenu_mirrorRow(index)) return 0;
    const char *heading = 0;
    *row = grouped_native_index(index, &heading);
    return !heading && *row != ~0u;
}

static void follow_rail(void *context, FM_MenuId row, uint32_t option, int rail)
{
    FM_XppFocal_treeRailFollow(rail);
#ifdef FM_MENU_my_menu
    Focalized_myMenuSelected(row, rail);
#endif
}

/* Seed the shared stack from the body's current tab and row. */
void FM_XppFocal_tree(void (*closed)(void *), void *context, int suspended)
{
    FM_XppMenu_register();
#ifdef FM_MENU_my_menu
    Focalized_myMenuConfigure();
#endif
    /* The X-T20 screen's own position: the row the tree first focuses and
     * whether its rail had focus (returning from another tab). */
    FM_MenuId focused = FM_MENU_NONE;
    FM_MenuId path[1u + XPP_FOCAL_LEVEL_MAX];
    unsigned char path_levels[1u + XPP_FOCAL_LEVEL_MAX] = {0};
    const unsigned int tab = FM_XppFocal_menuTab();
    path[0] = FM_XppMenu_pageId(tab);
    const unsigned int row = FM_XppFocal_menuFocus();
#ifdef FM_MENU_my_menu
    if (tab == XPP_FOCAL_MENU_MY_TAB) {
        /* OPEN MENU TO's last position on MY MENU (root.c). */
        extern FM_MenuId FM_XppFocal_openMyRow __attribute__((weak));
        path[0] = FM_Id_make(FM_MENU_my_menu, 0);
        /* The stack reads its focus once, as it mounts: the row seeds this
         * opening only. */
        if (&FM_XppFocal_openMyRow) {
            focused = FM_XppFocal_openMyRow;
            FM_XppFocal_openMyRow = FM_MENU_NONE;
        }
    } else
#endif
    if (row < FM_XppMenu_rowCount(tab)) focused = FM_XppMenu_rowId(tab, row);
    const unsigned int depth = FM_XppFocal_menuSectionPath(path + 1, &focused);
    for (unsigned int i = 1; i <= depth; ++i) path_levels[i] = 1;
#ifdef FM_MENU_fujimod_setup__dev_tools
    const FM_MenuId tools = FM_Id_make(FM_MENU_fujimod_setup__dev_tools, 0);
    if (depth >= 2 && native_setup_row(path[1]) && path[2] == FM_ModMenu_bodyPage(tools)) {
        path[1] = FM_Id_make(FM_MENU_fujimod_setup, 0);
        path[2] = tools;
        path_levels[1] = 0;
        path_levels[2] = 2;
    }
#endif
    MENU_STACK(.root = FM_Id_make(FM_XPP_STOCK_ROOT, 0xffffu), .option = FM_ACTION_NONE, .focused = focused,
               .path = path, .path_levels = path_levels, .path_count = path[0] == FM_MENU_NONE ? 0 : (int)(1u + depth),
               .push_page = FM_XppFocal_treePush, .pop_page = FM_XppFocal_treePop,
               .selected = follow_rail,
#ifdef FM_MENU_my_menu
               .app_key = Focalized_myMenuKey,
#endif
               .rail = (unsigned char)FM_XppFocal_menuRailFocused(),
               .closed = closed, .context = context, .suspended = (unsigned char)suspended);
}

extern void FM_XppFocal_treeSelectTab(unsigned int tab);

/* The stock resource captions the shared pages show (a page's title, an
 * action's text): the X-T20's own stock readers answer them. */
const char *x70_action_resource_caption(unsigned int resource, int form)
{
    static char text[FOCAL_TEXT_BYTES];
    const char *own;
    (void)form;
    if (!resource) return 0;
    own = Focalized_xt20LiveCaption(resource);
    if (own) return own;
    if (FM_XppStock_rowText(resource, text)) return text;
    own = FM_XppFocal_editorCaption(resource);
    return own;
}

/* The shared MenuEditor page presents the stock value editor descriptors. */
const struct Focal_Editor *Focalized_menuEditor(FM_MenuId row)
{
    const struct Focal_Editor *editor = 0;
    const unsigned int table = FM_XppFocal_menuEditorRow(row);
    return table && FM_XppFocal_editorForTable(table, &editor) ? editor : 0;
}

/* An accepted editor wrote stock settings: the page behind it shows them. */
void Focalized_menuEditorApplied(FM_MenuId row)
{
    (void)row;
    FM_XppFocal_menuInvalidate();
}

const struct Focalized_MenuLivePickerBody *FM_XppFocal_aspectPicker(FM_MenuId row)
{
#if XPP_FOCAL_HAS_IQ_PICKER
    extern const struct xpp_menu_item shape_aspect_item __attribute__((weak));
    static const struct Focalized_MenuLivePickerBody picker = {
        .preview_underlay = FM_XppFocal_liveSurround,
    };
    unsigned int tab, index;
    if (&shape_aspect_item && FM_XppMenu_rowOf(row, &tab, &index) &&
        xpp_menu_item_of_row_key(FM_XppMenu_rowKey(tab, index)) == &shape_aspect_item)
        return &picker;
#endif
    return 0;
}

#ifdef XPP_CONTROLS_DIAL_PAGE
extern const struct x70_menu_item controls_item __attribute__((weak));     /* DIAL SETTING (controls/menu.c) */
static int dial_setting_row(FM_MenuId id)
{
    const struct menu_table *table;
    unsigned int raw;
    return &controls_item && FM_XppMenu_sectionRowOf(id, 0, &table, &raw) && table &&
        raw < FM_XppStock_tableRows(table) &&
        (const void *)xpp_menu_item_of_row_key((unsigned int)table->rows[raw].key) == (const void *)&controls_item;
}
#endif

#if XPP_FOCAL_HAS_IQ_PICKER
/* The name of a mod's row on a tab or on one of its pages, or 0. */
static int mod_row_key(FM_MenuId id, unsigned int *key)
{
    const struct menu_table *section;
    unsigned int tab, row;
    if (FM_Id_number(id) < FM_XPP_MOD_ROW_FIRST) return 0;
    if (FM_XppMenu_sectionRowOf(id, 0, &section, &row)) {
        *key = (unsigned int)section->rows[row].key;
        return 1;
    }
    if (!FM_XppMenu_rowOf(id, &tab, &row)) return 0;
    *key = FM_XppMenu_rowKey(tab, row);
    return 1;
}

static const char *mod_row_name(FM_MenuId id)
{
    unsigned int key;
    return mod_row_key(id, &key) ? xpp_menu_row_identity(key) : 0;
}

/* The live image shows this row's effect now. A LUT takes its place there. */
static int live_effect_row(const char *name)
{
    extern volatile unsigned char ui_mode;
    extern int lut_engine_active(void) __attribute__((weak));
    extern int FM_LiveEffects_showsRow(const char *identity) __attribute__((weak));
    return name && FM_LiveEffects_showsRow && ui_mode == XPP_UI_MODE_REC &&
        FM_LiveEffects_showsRow(name) && (!lut_engine_active || !lut_engine_active());
}
#endif

#if XPP_FOCAL_HAS_IQ_PICKER
/* The effect rows' wheel (tester, 2026-12-16: a previewed effect should open
 * over the live image like FILM SIMULATION). The rows are lib/menu value
 * items whose choices are the item's own dynamic choices, as in lib/menu's
 * popup: every move applies its choice, and leaving without OK restores what
 * the row held when the wheel opened. */
enum { EFFECT_PICKER_ROWS = 8 };
static struct {
    const struct xpp_menu_item *item[EFFECT_PICKER_ROWS];
    unsigned char previewing, opening, registered;
} effect_picker;

static void effect_picker_text(char *to, unsigned int size, const char *from)
{
    unsigned int i = 0;
    while (from && from[i] && i + 1 < size) {
        to[i] = from[i];
        ++i;
    }
    to[i] = 0;
}

static const struct xpp_menu_item *effect_picker_item(FM_ActionId id, const struct xpp_menu_choices **out)
{
    const unsigned int slot = FM_Id_item(id);
    const struct xpp_menu_item *item;
    if (FM_Id_number(id) != FM_ID_FOCAL_EFFECT_PICKER || slot >= EFFECT_PICKER_ROWS) return 0;
    item = effect_picker.item[slot];
    if (!item || !item->dynamic_choices || !item->dynamic_choices->count ||
        !item->dynamic_choices->apply) return 0;
    *out = item->dynamic_choices;
    return item;
}

static enum FM_Result effect_picker_get(void *self, FM_ActionId id, struct FM_Action *out);
static enum FM_Result effect_picker_option(void *self, FM_ActionId id, int index,
                                           struct FM_ActionOption *out);
static enum FM_Result effect_picker_preview(void *self, FM_ActionId id, uint32_t key);
static enum FM_Result effect_picker_apply(void *self, FM_ActionId id, uint32_t key);
static const struct FM_ActionProvider effect_picker_provider = {
    effect_picker_get, effect_picker_option, effect_picker_preview, effect_picker_apply,
};

/* The action for an effect row, or FM_ACTION_NONE. The provider registers
 * when the first effect row is described, before any wheel can open on one. */
static FM_ActionId effect_picker_action(FM_MenuId row)
{
    const struct xpp_menu_item *item;
    unsigned int key, slot;
    if (!effect_picker.registered)
        effect_picker.registered = FM_Action_registerProvider(&effect_picker_provider,
            FM_ID_FOCAL_EFFECT_PICKER, FM_ID_FOCAL_EFFECT_PICKER) == FM_Result_DONE;
    if (!effect_picker.registered) return FM_ACTION_NONE;
    if (!mod_row_key(row, &key) || !(item = xpp_menu_item_of_row_key(key)) ||
        !item->dynamic_choices) return FM_ACTION_NONE;
    for (slot = 0; slot < EFFECT_PICKER_ROWS; ++slot)
        if (effect_picker.item[slot] == item || !effect_picker.item[slot]) break;
    if (slot == EFFECT_PICKER_ROWS) return FM_ACTION_NONE;
    effect_picker.item[slot] = item;
    return FM_Id_make(FM_ID_FOCAL_EFFECT_PICKER, (uint16_t)slot);
}

static enum FM_Result effect_picker_get(void *self, FM_ActionId id, struct FM_Action *out)
{
    const struct xpp_menu_choices *choices;
    const struct xpp_menu_item *item = effect_picker_item(id, &choices);
    unsigned int count;
    int current;
    (void)self;
    if (!item || !(count = choices->count(item))) return FM_Result_REJECTED;
    memset(out, 0, sizeof *out);
    out->kind = FM_ActionKind_CHOICE;
    out->enabled = true;
    out->count = (int)count;
    current = choices->current ? choices->current(item) : -1;
    out->current = current < 0 || (unsigned int)current >= count ? FM_ACTION_NONE : (uint32_t)current;
    effect_picker_text(out->label.utf8, sizeof out->label.utf8, item->label);
    out->short_label = item->short_label;
    return FM_Result_DONE;
}

static enum FM_Result effect_picker_option(void *self, FM_ActionId id, int index,
                                           struct FM_ActionOption *out)
{
    const struct xpp_menu_choices *choices;
    const struct xpp_menu_item *item = effect_picker_item(id, &choices);
    const char *label;
    (void)self;
    if (!item || index < 0 || (unsigned int)index >= choices->count(item)) return FM_Result_REJECTED;
    memset(out, 0, sizeof *out);
    out->key = (uint32_t)index;
    out->allowed = !choices->allowed || choices->allowed(item, (unsigned int)index);
    label = choices->label ? choices->label(item, (unsigned int)index) : 0;
    effect_picker_text(out->caption.utf8, sizeof out->caption.utf8, label);
    return FM_Result_DONE;
}

static int effect_picker_choosable(const struct xpp_menu_item *item,
                                   const struct xpp_menu_choices *choices, uint32_t key)
{
    return key < choices->count(item) && (!choices->allowed || choices->allowed(item, key));
}

static enum FM_Result effect_picker_preview(void *self, FM_ActionId id, uint32_t key)
{
    const struct xpp_menu_choices *choices;
    const struct xpp_menu_item *item = effect_picker_item(id, &choices);
    (void)self;
    if (!item) return FM_Result_REJECTED;
    if (key == FM_ACTION_NONE) {
        if (!effect_picker.previewing) return FM_Result_DONE;
        effect_picker.previewing = 0;
        if (choices->restore) choices->restore(item);
        else choices->apply(item, effect_picker.opening);
        return FM_Result_DONE;
    }
    if (!effect_picker_choosable(item, choices, key)) return FM_Result_REJECTED;
    if (!effect_picker.previewing) {
        const int current = choices->current ? choices->current(item) : 0;
        effect_picker.opening = (unsigned char)(current < 0 ? 0 : current);
        if (choices->checkpoint) choices->checkpoint(item);
        effect_picker.previewing = 1;
    }
    choices->apply(item, key);
    return FM_Result_DONE;
}

static enum FM_Result effect_picker_apply(void *self, FM_ActionId id, uint32_t key)
{
    const struct xpp_menu_choices *choices;
    const struct xpp_menu_item *item = effect_picker_item(id, &choices);
    (void)self;
    if (!item || !effect_picker_choosable(item, choices, key)) return FM_Result_REJECTED;
    effect_picker.previewing = 0;
    choices->apply(item, key);
    if (choices->commit) choices->commit(item, key);
    return FM_Result_DONE;
}

#endif

const struct Focalized_MenuLivePickerBody *FM_XppFocal_effectPicker(FM_MenuId row)
{
#if XPP_FOCAL_HAS_IQ_PICKER
    static const struct Focalized_MenuLivePickerBody picker = {0};
    if (live_effect_row(mod_row_name(row))) return &picker;
#endif
    return 0;
}

void FM_XppMenu_views(FM_MenuId id, struct FM_MenuNode *node)
{
    int effect = 0;
#if XPP_FOCAL_HAS_IQ_PICKER
    /* The native table also serves the original, non-Focal interface. */
    const char *const name = mod_row_name(id);
    if (name && !strcmp(name, "awb_priority_item")) {
        node->status = FM_MenuStatus_HIDDEN;
        return;
    }
    /* BOOT SETUP is FUJIMOD SET-UP's own group where the build can change the
     * boot (lib/fujimod-setup-page); the legacy page stays for stock's menu. */
    if (name && FM_Setup_hasBootSetup() && !strcmp(name, "xt20_autostart_menu")) {
        node->status = FM_MenuStatus_HIDDEN;
        return;
    }
    effect = live_effect_row(name);
#endif
#ifdef FM_MENU_my_menu
    extern int FM_XppMenu_legacyMyMenuSetting(FM_MenuId id);
    if (FM_XppMenu_legacyMyMenuSetting(id)) {
        node->status = FM_MenuStatus_HIDDEN;
        return;
    }
#endif
    if (declared_tree_row(id)) {
        node->status = FM_MenuStatus_HIDDEN;
        return;
    }
    if (FM_XppFocal_menuChecklistPage(id)) {
        /* DISP. CUSTOM SETTING: stock's page of 22 check boxes, drawn by the
         * shared checklist as a window over SET UP. Each box writes its own
         * stock property where it is (menu_model.c's display checkbox). */
        node->detail_view = FM_VIEW_MenuChecklist;
        return;
    }
#ifdef XPP_CONTROLS_DIAL_PAGE
    if (dial_setting_row(id)) {
        /* The controls mod's DIAL SETTING: one drawn page with its own keys.
         * Its plain rows remain for the original interface. */
        node->detail_view = FM_VIEW_MenuDialSetting;
        node->kind = FM_MenuKind_VALUE;
        node->child_count = 0;
        return;
    }
#endif
    if (FM_XppFocal_fnButtonsPage(id)) {
        /* FUNCTION (Fn) SETTING draws stock's camera body beside its
         * buttons, as the X70's page does. */
        node->detail_view = FM_VIEW_MenuFnButtons;
        node->kind = FM_MenuKind_PAGE;
        node->child_count += FM_XppMenu_addedRow(id, 0) != FM_MENU_NONE;
    } else if (FM_XppFocal_fnButtonRow(id)) {
        /* A button shows the icon of the function it holds; OK opens the
         * assignment sheet over its row. */
        node->item_view = FM_VIEW_MenuFnButtonRow;
        node->detail_view = FM_VIEW_MenuFnAssignment;
        node->kind = FM_MenuKind_VALUE;
        node->child_count = 0;
    } else if (FM_XppFocal_menuEditorRow(id)) {
        /* The row opens a value editor: the shared editor draws it as a value
         * with a detail view of its own, over the page that lists the row. */
        node->detail_view = FM_VIEW_MenuEditor;
        node->kind = FM_MenuKind_VALUE;
        node->child_count = 0;
        return;
    }
    unsigned int setting;
    const int live = Focalized_xt20LivePickerRow(id, &setting);
    if (live || effect || FM_XppFocal_aspectPicker(id)) {
#if XPP_FOCAL_HAS_IQ_PICKER
        if (live && setting == (unsigned int)Focalized_xt20ImageQualitySetting(XPP_LIVE_WB_PROPERTY) &&
            xpp_menu_effective_key(XPP_LIVE_WB_PROPERTY) == 0)
            Focalized_autoWbSummary(node);
#endif
        /* These I.Q. choices use the shared wheel over the live image. */
#if XPP_FOCAL_HAS_IQ_PICKER
        if (effect) {
            const FM_ActionId action = effect_picker_action(id);
            if (action == FM_ACTION_NONE) return;
            node->action = action;
        }
#endif
        node->detail_view = FM_VIEW_MenuLivePicker;
        node->kind = FM_MenuKind_VALUE;
        node->child_count = 0;
    }
}

int Focalized_pageRailSelected(unsigned int tab)
{
    FM_XppFocal_treeSelectTab(tab);
    return 0;
}

FM_MenuId Focalized_extraRows(FM_MenuId id) { return FM_MENU_NONE; }
extern unsigned int recipes_current_mark(unsigned int *glyph) __attribute__((weak));

unsigned int Focalized_customBadge_x70_110(unsigned int *glyph)
{
    return recipes_current_mark ? recipes_current_mark(glyph) : 0u;
}
unsigned int Focalized_x70TabBadgeGlyph(unsigned int title) { return 0; }
enum Focal_AssetRole Focalized_x70AssetRole(unsigned int artwork) { return FOCAL_ASSET_NONE; }
enum Focal_AssetRole Focalized_x70TabRole(unsigned int artwork) { return FOCAL_ASSET_NONE; }
int Focalized_x70AssetResolve(enum Focal_AssetRole role, struct Focal_ResolvedAsset *out) { return 0; }
int Focalized_menuIconGlyph(unsigned int glyph) { return 0; }
void Focalized_menuRowIcon(struct Focal_Row *row, unsigned int icon)
{
    row->icon_vector = icon;
}
void Focalized_menuOptionLabel(struct Focal_Row *row, const char *caption, unsigned int icon)
{
    Focal_textSet(&row->label, caption);
    row->icon_vector = icon;
}
void StockScreen(const struct FM_MenuView *view) {}
void MenuConfirmation(const struct FM_MenuView *view) {}
void MenuModal(struct MenuModalProps props) {}
void Focalized_MenuRowQuery_answer(void) {}

#if !XPP_FOCAL_HAS_IQ_PICKER
const struct Focalized_MenuLivePickerBody *Focalized_menuLivePicker(FM_MenuId row)
{
    (void)row;
    return 0;
}
#endif

extern int FM_XppFocal_menuOptionRow(unsigned int row, struct Focal_Row *out);
extern void FM_XppFocal_menuFinishOptionExit(void);

/* ---- The value list over the page --------------------------------------- */

/* Stock's value captions; the value word repeats the caption, so it is left
 * out (a list of choices shows each once). */
static int option_row(const void *context, unsigned int index, struct Focal_Row *out)
{
    (void)context;
    if (!FM_XppFocal_menuOptionRow(index, out)) return 0;
    memset(&out->value, 0, sizeof out->value);
    out->opens = 0;
    return 1;
}

static uint32_t option_revision(const void *context)
{
    (void)context;
    return FM_XppFocal_menuState.option_key;
}

static int option_allowed(const void *context, uint32_t index)
{
    struct Focal_Row row;
    (void)context;
    return FM_XppFocal_menuOptionRow(index, &row) && !row.disabled;
}

static void option_chosen(void *context, unsigned int index)
{
    (void)context;
    FM_XppFocal_tapOption(index);
}

static void option_dismissed(void *context)
{
    (void)context;
    FM_XppFocal_tapBack();
}

static void option_moved_out(void *context)
{
    (void)context;
    FM_XppFocal_menuFinishOptionExit();
}

/* Debug: the option list's own focused row (FOCAL_LAZY_NO_FOCUS when none). */
volatile unsigned int FM_XppFocal_optionFocus = ~0u;

/* Stock keeps the keys and applies the value: the list shows its focus. It
 * points at `anchor`, the element of the row it was opened from. */
void FM_XppFocal_treeOptions(uint32_t anchor, uint32_t underneath)
{
    const volatile struct FM_XppFocalMenuState *state = &FM_XppFocal_menuState;
    if (!anchor) return;
    const uint32_t id = FOCAL_ID("xt20-options").id;
    Clay_BoundingBox panel;
    /* A canceled list may still be waiting for its anchor's first layout.
     * Without a panel there is no exit animation to finish. */
    if (FM_XppFocal_menuOptionLeaving() &&
        !Focal_Layer_bounds(Focal_Presentation_panelID(id), &panel)) {
        FM_XppFocal_menuFinishOptionExit();
        return;
    }
    static const struct Focal_OptionListSource source = {
        .row = option_row, .allowed = option_allowed, .revision = option_revision,
    };
    static const struct Focal_OptionListDelegate delegate = {
        .chosen = option_chosen, .dismissed = option_dismissed,
        .moved_out = option_moved_out,
    };
    FOCAL_OPTION_LIST(
        .id = id,
        .source = &source,
        .delegate = &delegate,
        .count = state->option_rows,
        .current = -1,
        .focus = {.index = state->option_row, .serial = state->option_serial},
        .anchor = anchor,
        .underneath = underneath,
        .presented = !FM_XppFocal_menuOptionLeaving() && !FM_XppFocal_tapDismissing(),
        .accent = fm_xpp_stock_menu.tabs[state->tab].accent,
    );
    FM_XppFocal_optionFocus = Focal_OptionList_focused(id);
}
