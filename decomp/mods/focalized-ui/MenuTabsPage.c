/* The root of the menu tree: the rail's tabs, and the rows of the chosen
 * top-level menu beside it. A menu's rows are one list; the body divides
 * it among tabs (menu_tabs.h), and the rail follows the row that is shown.
 * The rail and the rows are focus groups that neighbor each other. */
#include "MenuStack.h"
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
#include "fm_menu_declarations.h"
#include "my_menu_views.h"
#endif

#include "TabRail.h"
#include "TitleBar.h"
#include "input_profile.h"
#include "assets.h"
#include "focal_components.h"
#include "focal_content.h"
#include "focal_focus.h"
#include "focal_gesture.h"
#include "focal_transition.h"
#include "focal_ui.h"
#include "menu_observation.h"
#include "custom_settings_x70_110.h"
#include "menu_tabs.h"
#include "menu_tabs_page.h"

#include <limits.h>

#define WITHIN 5


static enum Focal_AssetRole Focalized_MenuTabsPage_role(const struct FM_Icon *icon)
{
    return icon->kind == FM_IconKind_ARTWORK ? Focalized_x70TabRole(icon->value) : FOCAL_ASSET_NONE;
}

static unsigned char Focalized_MenuTabsPage_accent(enum Focal_AssetRole role)
{
    return role >= FOCAL_ASSET_TAB_PLAYBACK_1 ? FOCAL_ACCENT_GREEN :
        role >= FOCAL_ASSET_TAB_SETUP_1 ? FOCAL_ACCENT_BLUE : FOCAL_ACCENT_RED;
}

/* A page's own accent, when the body names one (the camera's MY MENU is
 * purple and its SET UP blue whatever artwork its table lists). */
static unsigned char Focalized_MenuTabsPage_pageAccent(const struct menu_tab *tab,
                                                       unsigned char fallback)
{
#ifdef FM_MENU_my_menu
    if (tab && tab->page == FM_Id_make(FM_MENU_my_menu, 0)) return FOCAL_ACCENT_MY_MENU;
#endif
    const int accent = tab ? Focalized_pageAccent(tab->page) : -1;
    return accent >= 0 ? (unsigned char)accent : fallback;
}

/* A page the body does not divide is one tab, with the page's own icon. */
__attribute__((weak))
int Focalized_pageTabs(FM_MenuId page, struct Focalized_PageTabs *out)
{
    (void)page;
    (void)out;
    return 0;
}

__attribute__((weak))
FM_MenuId Focalized_pageArrangement(FM_MenuId page)
{
    return page;
}

__attribute__((weak))
FM_MenuId Focalized_arrangementFocus(FM_MenuId page)
{
    (void)page;
    return FM_MENU_NONE;
}

__attribute__((weak))
FM_MenuId Focalized_arrangementPage(FM_MenuId page)
{
    return page;
}

__attribute__((weak))
FM_MenuId Focalized_arrangementRowPage(FM_MenuId page, unsigned int index)
{
    (void)index;
    return page;
}


__attribute__((weak))
int Focalized_pageAccent(FM_MenuId page)
{
    (void)page;
    return -1;
}

__attribute__((weak))
int Focalized_pageCounter(FM_MenuId page, FM_MenuId row, unsigned int *screen,
                          unsigned int *screens)
{
    (void)page;
    (void)row;
    (void)screen;
    (void)screens;
    return 0;
}

/* The title's count follows the focused row where the body counts screens;
 * the title is drawn again only when the count changes. */
static void Focalized_MenuTabsPage_count(struct menu_tabs *tabs)
{
    unsigned int screen = 0, screens = 0;
    if (tabs->chosen == FM_MENU_NONE ||
        !Focalized_pageCounter(tabs->chosen, tabs->focused, &screen, &screens))
        screen = screens = 0;
    if (screens > 255u) screens = 255u;
    if (screen >= screens) screen = screens ? screens - 1u : 0u;
    if (screen == tabs->screen && screens == tabs->screens) return;
    tabs->screen = (unsigned char)screen;
    tabs->screens = (unsigned char)screens;
    if (tabs->chrome) Focal_Content_refresh(tabs->chrome);
}



/* The root's pages that are shown, and the tabs of each. The tabs are made
 * again only when the pages change: a body reads its tables to divide one. */
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
__attribute__((weak))
FM_MenuId Focalized_arrangementSection(FM_MenuId page)
{
    (void)page;
    return FM_MENU_NONE;
}

/* Nonzero when `page` lists its rows in an arrangement other pages' rows share. */
static int Focalized_MenuTabsPage_shared(FM_MenuId page)
{
    return page != FM_MENU_NONE && Focalized_pageArrangement(page) != page &&
        Focalized_arrangementSection(page) != FM_MENU_NONE;
}

/* Nonzero when tab `index` shows its rows in the arrangement the chosen page shows. */
int Focalized_MenuTabsPage_sharesChosen(const struct menu_tabs *tabs, int index)
{
    return index >= 0 && index < tabs->count && Focalized_MenuTabsPage_shared(tabs->chosen) &&
        Focalized_MenuTabsPage_shared(tabs->tabs[index].page) &&
        Focalized_pageArrangement(tabs->tabs[index].page) == Focalized_pageArrangement(tabs->chosen);
}
#endif

static void Focalized_MenuTabsPage_read(struct menu_tabs *tabs)
{
    struct FM_MenuNode root, child;
    /* The pages shown: each one's id and icon. */
    struct { FM_MenuId id; struct FM_Icon icon; } shown[FOCAL_TABS];
    const int capacity = (int)Focalized_MenuTabsRail_pages();
    int index, count = 0, same;
    if (FM_Menu_getNode(tabs->props.id, &root) != FM_Result_DONE) root.child_count = 0;
    for (index = 0; index < root.child_count && count < capacity && count < FOCAL_TABS; ++index)
        if (FM_Menu_getChildNode(tabs->props.id, index, &child) == FM_Result_DONE &&
            child.kind == FM_MenuKind_PAGE && child.status != FM_MenuStatus_HIDDEN) {
            shown[count].id = child.id;
            shown[count++].icon = child.icon;
        }
    same = count == tabs->page_count;
    for (index = 0; same && index < count; ++index)
        same = shown[index].id == tabs->pages[index];
    same = Focalized_MenuTabsRail_current(tabs) && same;
    if (same && tabs->opened) return;
    tabs->page_count = (unsigned char)count;
    tabs->count = 0;
    for (index = 0; index < count; ++index) {
        struct Focalized_PageTabs division = {0};
        int part, parts = 1;
        const unsigned int page_vector = shown[index].icon.kind == FM_IconKind_ARTWORK ?
            shown[index].icon.value : 0;
        tabs->pages[index] = shown[index].id;
        if (Focalized_pageTabs(shown[index].id, &division) && division.count)
            parts = division.count;
        else
            division.rows = 0;
        for (part = 0; part < parts && tabs->count < FOCAL_TABS; ++part)
            tabs->tabs[tabs->count++] = (struct menu_tab){
                .page = shown[index].id, .part = (unsigned char)part,
                .parts = (unsigned char)parts, .rows = division.rows,
                .artwork = division.rows ? division.artwork[part] :
                    Focalized_MenuTabsPage_role(&shown[index].icon),
                .first_row = division.rows ? division.first_row[part] : 0,
                .row_count = division.rows ? division.row_count[part] : 0,
                .vector = division.rows ? division.vector[part] : page_vector,
                .badge = division.rows ? division.badge[part] : 0,
                .dimmed = division.dimmed,
            };
    }
    Focalized_MenuTabsRail_read(tabs);
}

/* The tab that listed row `row` of `page` is under; the page's first tab
 * for no row, and the first tab when the page is gone. */
static int Focalized_MenuTabsPage_tabOf(const struct menu_tabs *tabs, FM_MenuId page, int row)
{
    int index;
    for (index = 0; index < tabs->count; ++index) {
        const struct menu_tab *tab = &tabs->tabs[index];
        int part;
        if (tab->page != page) continue;
        if (Focalized_pageArrangement(page) != page || tabs->rail_count) {
            part = 0;
            while (row > 0 && part + 1 < tab->parts && row >= tabs->tabs[index + part + 1].first_row)
                ++part;
        } else {
            part = tab->rows && row > 0 ? row / tab->rows : 0;
        }
        return index + (part < tab->parts ? part : tab->parts - 1);
    }
    return 0;
}

/* Focus is in the chosen tab's page, with no row of it focused yet. */
static void Focalized_MenuTabsPage_report(struct menu_tabs *tabs)
{
    if (tabs->props.focus && tabs->chosen != FM_MENU_NONE)
        tabs->props.focus(tabs->props.context, FM_MENU_NONE, &tabs->chosen, 1, 0);
}

static void Focalized_MenuTabsPage_enterRows(struct menu_tabs *tabs)
{
    tabs->rail_pending = 0;
    if (tabs->in_rail) {
        tabs->in_rail = 0;
        if (tabs->props.rail_focused)
            tabs->props.rail_focused(tabs->props.context, 0);
    }
    if (tabs->rows) (void)Focal_focusEnter(tabs->rows);
    if (tabs->chrome) Focal_Content_refresh(tabs->chrome);
    Focal_relayout(tabs);
}

/* Moving along the rail chooses each tab: its page shows the tab's rows,
 * with the first of them focused. A stock rail slot that names no tree page
 * hands the whole menu to the body's own screen for that tab. */
static void Focalized_MenuTabsPage_railFocused(void *context, unsigned int index)
{
    struct menu_tabs *tabs = context;
    const struct menu_tab *tab;
    const int chosen = Focalized_MenuTabsRail_focusTab(tabs, index);
    if (chosen < 0) return;
    index = (unsigned int)chosen;
    if (index >= tabs->count) return;
    tab = &tabs->tabs[index];
    tabs->in_rail = 1;
    if (tabs->props.rail_focused)
        tabs->props.rail_focused(tabs->props.context, 1);
    if (index != tabs->tab || tab->page != tabs->chosen) {
        tabs->tab = (unsigned char)index;
        tabs->section_first = tab->part * tab->rows;
        tabs->section_end = tab->rows && tab->part + 1 < tab->parts ?
            tabs->section_first + tab->rows : INT_MAX;
        ++tabs->section_serial;
        tabs->section_opened = 1;
        if (tab->page != tabs->chosen) {
            tabs->chosen = tab->page;
            tabs->focused = FM_MENU_NONE;
            tabs->requested = FM_MENU_NONE; /* a row of the page left */
            Focalized_MenuTabsPage_count(tabs);
        }
    }
    if (tabs->chrome) Focal_Content_refresh(tabs->chrome);
    Focalized_MenuTabsPage_report(tabs);
    Focal_relayout(tabs);
}

/* RIGHT past the tabs enters the rows, the rail's neighbor. */
static int Focalized_MenuTabsPage_railLeave(void *context, uint8_t direction)
{
#ifdef FM_MENU_my_menu
    struct menu_tabs *tabs = context;
    if (direction == FOCAL_LEFT && tabs->chosen == FM_Id_make(FM_MENU_my_menu, 0)) {
        Focalized_myMenuCycle();
        return 1;
    }
#endif
    if (direction != FOCAL_RIGHT) return 0;
    Focalized_MenuTabsPage_enterRows(context);
    return 1;
}

static void Focalized_MenuTabsPage_railSelected(void *context, unsigned int tab)
{
    if (Focalized_MenuTabsRail_choose(context, tab)) return;
    Focalized_MenuTabsPage_enterRows(context);
}

static const struct Focal_TabRailDelegate Focalized_MenuTabsPage_rail = {
    .focused = Focalized_MenuTabsPage_railFocused,
    .leave = Focalized_MenuTabsPage_railLeave,
    .selected = Focalized_MenuTabsPage_railSelected,
};

/* LEFT at the rows' edge moves to the rail, on the chosen tab. */
static int Focalized_MenuTabsPage_rowsLeave(void *context, uint8_t direction)
{
    struct menu_tabs *tabs = context;
    if (direction != FOCAL_LEFT || !tabs->count) return 0;
    tabs->in_rail = 1;
    if (tabs->props.rail_focused)
        tabs->props.rail_focused(tabs->props.context, 1);
    const unsigned int slot = Focalized_MenuTabsRail_slot(tabs);
    Focal_focus(tabs->rail, Focal_TabRail_member(tabs->rail, slot));
    if (tabs->chrome) Focal_Content_refresh(tabs->chrome);
    Focalized_MenuTabsPage_report(tabs);
    Focal_relayout(tabs);
    return 1;
}

static void Focalized_MenuTabsPage_changeTab(struct menu_tabs *tabs, int direction);
int Focalized_frontDialScreens(void);

/* The first row of page `page` on the body's screen `screen`
 * (Focalized_rowScreen) that focus can land on, or FM_MENU_NONE. A row
 * stock dims or hides takes no focus (MenuRows), so asking for one would
 * leave the focus where it is and every later turn would ask for it again:
 * the dial stopped there, before the next tab, while the stick went on. */
static FM_MenuId Focalized_MenuTabsPage_screenRow(FM_MenuId page, unsigned int screen)
{
    struct FM_MenuNode node;
    if (FM_Menu_getNode(page, &node) != FM_Result_DONE) return FM_MENU_NONE;
    for (int index = 0; index < node.child_count; ++index) {
        const FM_MenuId row = FM_Menu_getChildId(page, index);
        struct FM_MenuNode child;
        unsigned int at = 0;
        if (row == FM_MENU_NONE || !Focalized_rowScreen(page, row, &at) || at != screen ||
            FM_Menu_getNode(row, &child) != FM_Result_DONE || child.status != FM_MenuStatus_ENABLED ||
            (child.kind != FM_MenuKind_PAGE && child.kind != FM_MenuKind_VALUE &&
             child.kind != FM_MenuKind_COMMAND))
            continue;
        return row;
    }
    return FM_MENU_NONE;
}

/* The tab `direction` from the chosen one, past dimmed tabs, wrapping. */
static unsigned int Focalized_MenuTabsPage_neighbor(const struct menu_tabs *tabs, int direction)
{
    unsigned int next = tabs->tab;
    do {
        next = direction < 0 ? (next ? next - 1u : tabs->count - 1u) :
            (next + 1u == tabs->count ? 0u : next + 1u);
    } while (tabs->tabs[next].dimmed && next != tabs->tab);
    return next;
}

static void Focalized_MenuTabsPage_railFocused(void *context, unsigned int index);

/* A screen key, as the body's stock menu turns its front dial: the first
 * row of the next or previous screen of the chosen tab; past the tab's
 * last screen the next tab's first row, before its first screen the first
 * row of the previous tab's last screen. */
static void Focalized_MenuTabsPage_screen(struct menu_tabs *tabs, int direction)
{
    unsigned int screen = 0, screens = 0;
    FM_MenuId row = FM_MENU_NONE;
    if (!tabs->count) return;
    /* A screen whose rows all take no focus is passed by. */
    if (Focalized_pageCounter(tabs->chosen, tabs->focused, &screen, &screens) && screens) {
        if (direction > 0)
            while (row == FM_MENU_NONE && screen + 1u < screens)
                row = Focalized_MenuTabsPage_screenRow(tabs->chosen, ++screen);
        else
            while (row == FM_MENU_NONE && screen > 0u)
                row = Focalized_MenuTabsPage_screenRow(tabs->chosen, --screen);
    }
    if (row != FM_MENU_NONE) {
        tabs->requested = row;
        Focal_relayout(tabs);
        return;
    }
    if (direction > 0) {
        Focalized_MenuTabsPage_changeTab(tabs, 1);
        return;
    }
    if (tabs->count < 2) return;
    Focalized_MenuTabsPage_railFocused(tabs, Focalized_MenuTabsPage_neighbor(tabs, -1));
    if (Focalized_pageCounter(tabs->chosen, FM_MENU_NONE, &screen, &screens) && screens > 1u) {
        for (screen = screens; row == FM_MENU_NONE && screen-- > 0u;)
            row = Focalized_MenuTabsPage_screenRow(tabs->chosen, screen);
        tabs->focused = row;
    }
    Focalized_MenuTabsPage_enterRows(tabs);
}

static void Focalized_MenuTabsPage_stepTab(struct menu_tabs *tabs, int delta)
{
    const int was_in_rail = tabs->in_rail;
    const FM_MenuId old_arrangement = Focalized_pageArrangement(tabs->chosen);
    int slot;
    if (!delta || !tabs->count) return;
    slot = Focalized_MenuTabsRail_step(tabs, delta);
    if (slot >= 0) {
        Focalized_MenuTabsPage_railFocused(tabs, (unsigned int)slot);
    } else {
        int steps = delta < 0 ? -delta : delta;
        const int dir = delta < 0 ? -1 : 1;
        unsigned int next = tabs->tab;
        if (tabs->count < 2) return;
        while (steps--) {
            unsigned int candidate = next;
            do {
                candidate = dir < 0 ? (candidate ? candidate - 1u : tabs->count - 1u) :
                    (candidate + 1u == tabs->count ? 0u : candidate + 1u);
            } while (tabs->tabs[candidate].dimmed && candidate != next);
            next = candidate;
        }
        Focalized_MenuTabsPage_railFocused(tabs, next);
        slot = (int)tabs->tab;
    }
    if (was_in_rail) {
        Focal_focus(tabs->rail, Focal_TabRail_member(tabs->rail, (unsigned int)slot));
        return;
    }
    tabs->in_rail = 0;
    if (tabs->props.rail_focused)
        tabs->props.rail_focused(tabs->props.context, 0);
    if (Focalized_pageArrangement(tabs->chosen) != old_arrangement) {
        tabs->rows_pending = 1;
    } else if (tabs->rows) {
        (void)Focal_focusEnter(tabs->rows);
    }
    if (tabs->chrome) Focal_Content_refresh(tabs->chrome);
}

/* BACK on the rail goes back into the rows; anywhere else it is the
 * stack's. A screen key (the front dial where it turns screens) shows the
 * next or previous screen while the tabs are the stack's only page. */
static int Focalized_MenuTabsPage_respond(void *state, uint16_t layer,
                                          const struct Focal_Event *event)
{
    struct menu_tabs *tabs = state;
    (void)layer;
    if (event->kind == FOCAL_KEY &&
        (event->key == FOCALIZED_KEY_TAB_NEXT || event->key == FOCALIZED_KEY_TAB_PREVIOUS)) {
        const int magnitude = event->amount > 0 ? event->amount : 1;
        if (Focalized_MenuStack_depth() != 1) return 0;
        Focalized_MenuTabsPage_stepTab(tabs,
            event->key == FOCALIZED_KEY_TAB_NEXT ? magnitude : -magnitude);
        return 1;
    }
    if (event->kind == FOCAL_KEY &&
        (event->key == FOCALIZED_KEY_SCREEN_NEXT || event->key == FOCALIZED_KEY_SCREEN_PREVIOUS)) {
        if (!Focalized_frontDialScreens() || Focalized_MenuStack_depth() != 1) return 0;
        Focalized_MenuTabsPage_screen(tabs, event->key == FOCALIZED_KEY_SCREEN_NEXT ? 1 : -1);
        return 1;
    }
    if (event->kind == FOCAL_BACK && tabs->rail_count) return 0;
    if (event->kind != FOCAL_BACK || !tabs->in_rail) return 0;
    Focalized_MenuTabsPage_enterRows(tabs);
    return 1;
}

/* A swipe across the rows shows the next top-level menu: its tab, then its
 * rows, as the rail's own move does. The last tab wraps to the first, as
 * stock's root does. A page presented over this one (a value's options, a
 * question, a screen) takes its own gestures: the stack is deeper than the
 * root alone. */
static void Focalized_MenuTabsPage_changeTab(struct menu_tabs *tabs, int direction)
{
    unsigned int next;
    const int slot = Focalized_MenuTabsRail_step(tabs, direction);
    if (slot >= 0) {
        Focalized_MenuTabsPage_railFocused(tabs, (unsigned int)slot);
        return;
    }
    if (tabs->count < 2) return;
    next = Focalized_MenuTabsPage_neighbor(tabs, direction);
    Focalized_MenuTabsPage_railFocused(tabs, next);
    Focalized_MenuTabsPage_enterRows(tabs);
}

static int Focalized_MenuTabsPage_pan(void *context, const struct Focal_Gesture *gesture)
{
    struct menu_tabs *tabs = context;
    if (tabs->count < 2 || Focalized_MenuStack_depth() != 1) return 0;
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE:
        return 1;
    case FOCAL_GESTURE_SHOULD_BEGIN:
        return Focal_TransitionPan_begins(gesture);
    case FOCAL_GESTURE_ENDED:
        if (gesture->swipe == 1u + FOCAL_LEFT) Focalized_MenuTabsPage_changeTab(tabs, 1);
        else if (gesture->swipe == 1u + FOCAL_RIGHT) Focalized_MenuTabsPage_changeTab(tabs, -1);
        return 1;
    default:
        return 1;
    }
}

static void Focalized_MenuTabsPage_open(void *context, struct FM_MenuRef row, uint32_t anchor)
{
    struct menu_tabs *tabs = context;
    tabs->props.open(tabs->props.context, row, anchor);
}

/* The rows report their focus: it is inside the chosen tab's page. */
static void Focalized_MenuTabsPage_rowsFocus(void *context, FM_MenuId row,
                                             const FM_MenuId *within, int count,
                                             uint32_t cell)
{
    struct menu_tabs *tabs = context;
    FM_MenuId inside[WITHIN];
    int index;
    if (tabs->chosen == FM_MENU_NONE) return;
    tabs->section_opened = 0;
    tabs->focused = row;
    if (row == tabs->requested) tabs->requested = FM_MENU_NONE;
    inside[0] = tabs->chosen;
    for (index = 0; index < count && index + 1 < WITHIN; ++index) inside[index + 1] = within[index];
    if (tabs->props.focus)
        tabs->props.focus(tabs->props.context, row, inside, index + 1, cell);
    if (Focalized_pageArrangement(tabs->chosen) != tabs->chosen) {
        const FM_MenuId current = Focalized_arrangementPage(tabs->chosen);
        if (current != FM_MENU_NONE && current != tabs->chosen) {
            tabs->chosen = current;
            tabs->tab = (unsigned char)Focalized_MenuTabsPage_tabOf(tabs, current, 0);
            if (tabs->chrome) Focal_Content_refresh(tabs->chrome);
        }
    }
    Focalized_MenuTabsPage_count(tabs);
}

/* Grouped tabs keep their native artwork. Their row extents come from the
 * arranged list once hidden rows and variable-height headings are known. */
static void Focalized_MenuTabsPage_sectionRows(void *context, const int *boundaries,
                                               unsigned int parts)
{
    struct menu_tabs *tabs = context;
    int changed = 0;
    for (unsigned int i = 0; i < tabs->count; ++i) {
        struct menu_tab *tab = &tabs->tabs[i];
        if (tab->page != tabs->chosen || tab->part >= parts) continue;
        const unsigned short first = (unsigned short)boundaries[tab->part];
        const unsigned short count = (unsigned short)(boundaries[tab->part + 1u] - first);
        if (tab->first_row == first && tab->row_count == count) continue;
        tab->first_row = first;
        tab->row_count = count;
        changed = 1;
    }
    if (changed) Focal_Content_refresh(tabs->chrome);
}

#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
/* The pages that share the chosen page's arrangement, in tab order: each one's group in
 * section_groups, and the place of the chosen page's tab among them in `*part`. Returns how many. */
static unsigned int Focalized_MenuTabsPage_sharedParts(struct menu_tabs *tabs, unsigned char *part)
{
    unsigned int parts = 0;
    *part = 0;
    for (int index = 0; index < tabs->count && parts < FOCAL_TABS; ++index) {
        if (!Focalized_MenuTabsPage_sharesChosen(tabs, index) || tabs->tabs[index].part) continue;
        if (index == tabs->tab) *part = (unsigned char)parts;
        tabs->section_groups[parts++] = Focalized_arrangementSection(tabs->tabs[index].page);
    }
    return parts;
}

/* The arranged rows each sharing page's group holds, as the rows laid them out. */
static void Focalized_MenuTabsPage_sharedRows(void *context, const int *boundaries, unsigned int parts)
{
    struct menu_tabs *tabs = context;
    unsigned int part = 0;
    int changed = 0;
    for (int index = 0; index < tabs->count && part < parts; ++index) {
        struct menu_tab *tab = &tabs->tabs[index];
        if (!Focalized_MenuTabsPage_sharesChosen(tabs, index) || tab->part) continue;
        const unsigned short first = (unsigned short)boundaries[part];
        const unsigned short count = (unsigned short)(boundaries[part + 1u] - first);
        ++part;
        if (tab->first_row == first && tab->row_count == count) continue;
        tab->first_row = first;
        tab->row_count = count;
        changed = 1;
    }
    if (changed) Focal_Content_refresh(tabs->chrome);
}

/* The rail follows the rows: the tab of the row they show. Over a shared arrangement that is the
 * tab of the last page whose rows start at or above the row, and its page becomes the chosen one. */
#else
/* The rail follows the rows: the tab of the row they show. */
#endif
static void Focalized_MenuTabsPage_rowShown(void *context, int row)
{
    struct menu_tabs *tabs = context;
    /* An arrangement that follows the body's model mixes the rows of its pages, so a row names its page. */
    const int follows = Focalized_arrangementFocus(tabs->chosen) != FM_MENU_NONE;
    if (tabs->in_rail && row >= 0 && follows) {
        /* A finger scrolls the arranged list: focus leaves the rail for the
         * rows, and the rail follows them. */
        tabs->in_rail = 0;
        tabs->rail_pending = 0;
        if (tabs->props.rail_focused) tabs->props.rail_focused(tabs->props.context, 0);
        if (tabs->rows) Focal_focus(tabs->rows, tabs->rows);
        if (tabs->chrome) Focal_Content_refresh(tabs->chrome);
        Focal_relayout(tabs);
    }
    if (!tabs->in_rail && row >= 0 && follows) {
        /* Tabs arranged in one list: the shown row's tab is another page. */
        const FM_MenuId shown = Focalized_arrangementRowPage(tabs->chosen, (unsigned int)row);
        if (shown != FM_MENU_NONE && shown != tabs->chosen) {
            tabs->chosen = shown;
            tabs->tab = (unsigned char)Focalized_MenuTabsPage_tabOf(tabs, shown, 0);
            if (tabs->chrome) Focal_Content_refresh(tabs->chrome);
            return;
        }
    }
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    int tab = Focalized_MenuTabsPage_tabOf(tabs, tabs->chosen, row);
    if (Focalized_MenuTabsPage_shared(tabs->chosen))
        for (int index = 0; index < tabs->count; ++index)
            if (Focalized_MenuTabsPage_sharesChosen(tabs, index) && !tabs->tabs[index].part &&
                row >= tabs->tabs[index].first_row)
                tab = index;
#else
    const int tab = Focalized_MenuTabsPage_tabOf(tabs, tabs->chosen, row);
#endif
    if (tabs->in_rail || tab == tabs->tab) return;
    tabs->tab = (unsigned char)tab;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    tabs->chosen = tabs->tabs[tab].page;
#endif
    Focal_Content_refresh(tabs->chrome);
}

/* 1 where the front command dial changes the tab, as in the body's stock
 * menu (a FOCALIZED_KEY_SCREEN_NEXT or _PREVIOUS key from the input profile);
 * 0 leaves those keys unanswered. */
__attribute__((weak))
int Focalized_frontDialScreens(void)
{
    return 0;
}

/* The line the body's stock menu writes under a tab's rows (BACK EXIT), in
 * the theme's footer band (menu_footer_height): 1 with its text (pictures
 * of the body's font kept), size and ink, read when the tabs are laid out;
 * 0: the band stays empty. */
__attribute__((weak))
int Focalized_menuFooter(struct Focal_Text *text, unsigned int *size, Clay_Color *ink)
{
    (void)text;
    (void)size;
    (void)ink;
    return 0;
}

/* 1 where a title too wide for the bar condenses into the space before the
 * page counter (Focal_TitleBarProps.fit_title); 0 draws it at its width. */
__attribute__((weak))
int Focalized_titleFits(void)
{
    return 0;
}

static void Focalized_MenuTabsPage_railContent(const void *context)
{
    struct menu_tabs *tabs = (void *)context;
    struct Focal_TabRailProps rail = {
        .id = tabs->rail, .tab_count = tabs->count, .tab = tabs->tab,
        .focus_scope = tabs->in_rail ? FOCAL_FOCUS_SCOPE_TABS : FOCAL_FOCUS_SCOPE_ROWS,
        .delegate = &Focalized_MenuTabsPage_rail, .context = tabs,
    };
    FM_MenuId shown[FOCAL_TABS];
    struct Focalized_MenuTabShape shapes[FOCAL_TABS];
    for (int index = 0; index < tabs->count; ++index) {
        const struct menu_tab *tab = &tabs->tabs[index];
        rail.tabs[index] = tab->artwork;
        shown[index] = tab->page;
        shapes[index] = (struct Focalized_MenuTabShape){
            .first_row = tab->first_row,
            .row_count = Focalized_pageArrangement(tab->page) != tab->page ||
                tab->part + 1 < tab->parts ? tab->row_count : 0,
            .vector = tab->vector, .badge = tab->badge,
        };
    }
    Focalized_MenuTabsRail_props(tabs, &rail, shown, shapes);
    Focal_TabRail(rail);
}

static void Focalized_MenuTabsPage_titleContent(const void *context)
{
    const struct menu_tabs *tabs = context;
    const struct menu_tab *tab = tabs->count ? &tabs->tabs[tabs->tab] : 0;
    struct FM_MenuNode node;
    struct Focal_TitleBarProps title = {.pages = 1, .accent = tabs->props.accent};
    title.custom_slot = (unsigned char)Focalized_customBadge_x70_110(&title.custom_glyph);
    const FM_MenuId title_page = !tab ? FM_MENU_NONE :
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
        Focalized_arrangementFocus(tab->page) != FM_MENU_NONE || Focalized_MenuTabsPage_shared(tab->page) ?
#else
        Focalized_arrangementFocus(tab->page) != FM_MENU_NONE ?
#endif
            Focalized_pageArrangement(tab->page) : tab->page;
    if (FM_Menu_getNode(title_page, &node) == FM_Result_DONE) {
#ifdef FM_MENU_my_menu
        if (title_page == FM_Id_make(FM_MENU_my_menu, 0)) Focalized_myMenuTitle(&node.label);
#endif
        Focal_textSet(&title.title, node.label.utf8);
        Focalized_MenuObservation_title(node.label.utf8);
        title.accent = Focalized_MenuTabsPage_pageAccent(tab,
            Focalized_MenuTabsPage_accent(tab->artwork));
        title.badge_glyph = Focalized_x70TabBadgeGlyph(node.label.resource);
        title.page = tab->part;
        title.pages = tab->parts;
        /* The body's count of screens, where it keeps one. */
        if (tabs->screens) {
            title.page = tabs->screen;
            title.pages = tabs->screens;
        }
        if (title_page != tab->page) {
            title.pages = 0;
            for (unsigned int index = 0; index < tabs->page_count; ++index) {
                if (Focalized_pageArrangement(tabs->pages[index]) != title_page) continue;
                if (tabs->pages[index] == tab->page) title.page = title.pages;
                ++title.pages;
            }
        }
    }
    title.fit_title = (unsigned char)Focalized_titleFits();
#ifdef FM_MENU_my_menu
    if (Focalized_myMenuFeedback()) return;
#endif
    Focal_TitleBar(title);
}

/* The footer band under the rows (the theme's menu_footer_height): the
 * body's key guide line at its right, as its stock menu writes it. */
static void Focalized_MenuTabsPage_footer(const struct Focal_Theme *theme)
{
    struct Focal_Text text = {0};
    unsigned int size = theme->title_total_size;
    Clay_Color ink = theme->text_disabled;
    const int shown = Focalized_menuFooter(&text, &size, &ink);
    CLAY(FOCAL_ID("footer-space"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
    }) {}
    FOCAL_LAYER(FOCAL_ID("footer"),
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->menu_footer_height)},
                   .padding = {.right = theme->title_padding_right},
                   .childAlignment = {.x = CLAY_ALIGN_X_RIGHT, .y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = theme->menu_title ? theme->menu_title->background : theme->title_background,
    ) {
        const Clay_String line = Focal_modelString(&text);
        if (shown && line.length)
            CLAY_TEXT(Focal_text(line.chars, (unsigned int)line.length), CLAY_TEXT_CONFIG({
                .fontSize = (uint16_t)size, .textColor = ink, .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

/* Rail and title follow the shown row together, without declaring its list. */
static void Focalized_MenuTabsPage_chrome(const void *context)
{
    const struct Focal_Theme *theme = Focal_theme();
    CLAY(FOCAL_ID("chrome"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_LEFT_TO_RIGHT},
    }) {
        FOCAL_LAYER(FOCAL_ID("rail"),
            .layout = {.sizing = {CLAY_SIZING_FIXED(Focalized_MenuTabsRail_width((const struct menu_tabs *)context)),
                                  CLAY_SIZING_GROW(0)}},
        ) { Focalized_MenuTabsPage_railContent(context); }
        CLAY(FOCAL_ID("column"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
        }) {
            FOCAL_LAYER(FOCAL_ID("header"),
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->title_height)}},
            ) { Focalized_MenuTabsPage_titleContent(context); }
            if (theme->menu_footer_height) Focalized_MenuTabsPage_footer(theme);
        }
    }
}

void MenuTabsPage(struct MenuPageProps props)
{
    FOCAL_COMPONENT(MenuTabsPage) {
        struct menu_tabs *tabs = FOCAL_STATE(struct menu_tabs);
        const struct menu_tab *tab;
        if (!tabs) return;
        tabs->props = props;
        Focalized_MenuTabsPage_read(tabs);
        if (!tabs->opened) {
            tabs->opened = 1;
            tabs->chosen = props.first;
            tabs->focused = props.focused;
            tabs->requested = FM_MENU_NONE;
            tabs->tab = (unsigned char)Focalized_MenuTabsPage_tabOf(tabs, tabs->chosen, 0);
            tabs->in_rail = props.rail != 0;
            tabs->rail_pending = tabs->in_rail;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
            /* Opened on a page of a shared arrangement: the rows show its group. */
            if (props.focused == FM_MENU_NONE && Focalized_MenuTabsPage_shared(tabs->chosen))
                ++tabs->section_serial;
#endif
            if (tabs->in_rail) {
                if (tabs->props.rail_focused)
                    tabs->props.rail_focused(tabs->props.context, 1);
                Focalized_MenuTabsPage_report(tabs);
            }
        }
        if (tabs->tab >= tabs->count || tabs->tabs[tabs->tab].page != tabs->chosen) {
            /* The chosen page is gone, or none was named: the first tab's. */
            tabs->tab = (unsigned char)Focalized_MenuTabsPage_tabOf(tabs, tabs->chosen, 0);
            tabs->chosen = tabs->count ? tabs->tabs[tabs->tab].page : FM_MENU_NONE;
        }
        tab = tabs->count ? &tabs->tabs[tabs->tab] : 0;
        const struct Focal_Theme *theme = Focal_theme();
        const FM_MenuId arrangement = Focalized_pageArrangement(tabs->chosen);
        const FM_MenuId arranged_focus = Focalized_arrangementFocus(tabs->chosen);
        const int partitioned = arrangement != tabs->chosen && theme->grouped_menu.heading_height;
        int grouped = partitioned;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
        unsigned char shared_part = 0;
        const unsigned int shared_parts = partitioned && Focalized_MenuTabsPage_shared(tabs->chosen) ?
            Focalized_MenuTabsPage_sharedParts(tabs, &shared_part) : 0;
#endif
#ifdef FM_MENU_my_menu
        if (tabs->chosen == FM_Id_make(FM_MENU_my_menu, 0) && Focalized_MenuTabsRail_groupsMyMenu())
            grouped = 1;
#endif
        const unsigned char accent = tab ? Focalized_MenuTabsPage_pageAccent(tab,
            Focalized_MenuTabsPage_accent(tab->artwork)) : props.accent;
        tabs->rail = FOCAL_ID("tabs").id;
        const Clay_ElementId chrome = FOCAL_ID("chrome");
        tabs->chrome = chrome.id;
        if (!tabs->counted) {
            tabs->counted = 1;
            Focalized_MenuTabsPage_count(tabs);
        }
        /* The stock screen does not lay out the tree's rail. On handoff
         * request its member even before its layer exists in this frame. */
        if (tabs->rail_pending && Focalized_MenuTabsRail_focusPending(tabs))
            tabs->rail_pending = 0;
        if (tabs->rail_pending && tabs->count && Focal_focusEnter(tabs->rail))
            tabs->rail_pending = 0;
        const Clay_ElementId whole = FOCAL_ID("page");
        Focal_own(whole.id, Focalized_MenuTabsPage_respond, 0, 0, tabs);
        FOCAL_LAYER(whole,
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_LEFT_TO_RIGHT},
            .backgroundColor = Focalized_MenuTabsRail_background(theme)) {
            CLAY(FOCAL_ID("rail-space"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(Focalized_MenuTabsRail_width(tabs)), CLAY_SIZING_GROW(0)}},
            }) {}
            CLAY(FOCAL_ID("column"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM},
            }) {
                CLAY(FOCAL_ID("title-space"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                          CLAY_SIZING_FIXED(theme->title_height)}},
                }) {}
                const struct Focal_FocusGroupProps group = {
                    .preferred = tabs->rows,
                    .leave = Focalized_MenuTabsPage_rowsLeave,
                    .context = tabs,
                };
                FOCAL_FOCUS_GROUP(FOCAL_ID("rows-group"), &group,
                                  .sizing = {CLAY_SIZING_GROW(0), theme->menu_footer_height ?
                                      CLAY_SIZING_FIXED(Focal_screenSize().height - theme->title_height -
                                                        theme->menu_footer_height) :
                                      CLAY_SIZING_GROW(0)}) {
                    /* Each top-level menu's rows are their own list. */
                    if (tab) {
                        const struct MenuPageProps page = {
                            .id = arrangement,
                            .focused = arranged_focus != FM_MENU_NONE ? arranged_focus :
                                tabs->requested != FM_MENU_NONE ? tabs->requested : tabs->focused,
                            .open = Focalized_MenuTabsPage_open,
                            .focus = Focalized_MenuTabsPage_rowsFocus,
                            .context = tabs, .accent = accent,
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
                            .no_step_from_none = tabs->props.no_step_from_none,
                            .no_prefetch = tabs->props.no_prefetch,
#endif
                        };
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
                        /* Pages that share an arrangement share its rows: moving between
                         * them keeps the list. */
                        FOCAL_KEYED(shared_parts || arranged_focus != FM_MENU_NONE ? arrangement : tabs->chosen)
#else
                        FOCAL_KEYED(tabs->chosen)
#endif
                            MENU_ROWS(.page = page, .target = &tabs->rows,
                                      .rail_focused = tabs->in_rail, .grouped = grouped,
                                      .rail_scrolls = arranged_focus == FM_MENU_NONE && tab->parts > 1,
                                      .follow_page_focus = arranged_focus != FM_MENU_NONE ||
                                          tabs->requested != FM_MENU_NONE,
                                      .section_opened = arranged_focus != FM_MENU_NONE &&
                                          tabs->section_opened,
                                      .section_first = tabs->section_first,
                                      .section_end = tabs->section_end,
                                      .section_serial = arranged_focus != FM_MENU_NONE ?
                                          0u : tabs->section_serial,
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
                                      .section_part = shared_parts ? shared_part :
                                          partitioned ? tab->part : 0,
                                      .section_parts = shared_parts ? (unsigned char)shared_parts :
                                          partitioned ? tab->parts : 0,
                                      .section_groups = shared_parts ? tabs->section_groups : 0,
                                      .section_rows = shared_parts ? Focalized_MenuTabsPage_sharedRows :
                                          partitioned && arranged_focus == FM_MENU_NONE ?
#else
                                      .section_part = partitioned ? tab->part : 0,
                                      .section_parts = partitioned ? tab->parts : 0,
                                      .section_rows = partitioned && arranged_focus == FM_MENU_NONE ?
#endif
                                          Focalized_MenuTabsPage_sectionRows : 0,
                                      .row_shown = Focalized_MenuTabsPage_rowShown);
                        if (tabs->rows_pending && tabs->rows) {
                            tabs->rows_pending = 0;
                            if (!Focal_focusEnter(tabs->rows))
                                Focal_focus(tabs->rows, tabs->rows);
                        }
                    }
                }
            }
            Focal_Content(chrome, Focalized_MenuTabsPage_chrome, tabs,
                (Clay_ElementDeclaration){
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = 1},
                });
        }
        Focal_Gesture_attach(whole.id, FOCAL_GESTURE_PAN, 0,
                             Focalized_MenuTabsPage_pan, tabs);
    }
}
