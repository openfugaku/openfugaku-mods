/* The root's rail where it shows the page tabs themselves (the X70, the X-E2S, X-Processor 5):
 * each tab's icon, or the picture of the body's font its stock tab draws, MY MENU's own tab,
 * and the chosen tab's screens marked on its box where the body's stock rail marks them
 * (menu_tabs_page.h). */
#include "MenuStack.h"
#include "menu_tabs.h"
#include "menu_tabs_page.h"
#include "focal_components.h"
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
#include "fm_menu_declarations.h"
#include "my_menu_views.h"
#endif

/* 1 where the rail draws the body's own tab marks: the picture of its font
 * that begins each tab's title (Focal_TabRailProps.tab_glyph); 0 draws the
 * theme's icons. */
__attribute__((weak))
int Focalized_tabRailStockMarks(void)
{
    return 0;
}

/* The picture of the body's font the rail draws for MY MENU, whose title in
 * the app begins with none, or 0: the theme's MY. Asked only while the rail
 * draws stock's marks (Focalized_tabRailStockMarks). */
__attribute__((weak))
unsigned int Focalized_myMenuStockMark(void)
{
    return 0;
}

/* 1 where the rail marks the chosen tab's screens on its box, as the
 * body's stock rail does (Focal_TabRailProps.page_marks); 0 marks none. */
__attribute__((weak))
int Focalized_tabRailPageMarks(void)
{
    return 0;
}

unsigned int Focalized_MenuTabsRail_pages(void)
{
    return FOCAL_TABS;
}

void Focalized_MenuTabsRail_read(struct menu_tabs *tabs)
{
    tabs->rail_count = 0;
}

int Focalized_MenuTabsRail_current(struct menu_tabs *tabs)
{
    (void)tabs;
    return 1;
}

unsigned int Focalized_MenuTabsRail_slot(const struct menu_tabs *tabs)
{
    return tabs->tab;
}

/* The page tabs are the rail: a slot is its tab, selecting it enters the rows, and a swipe
 * moves through the tabs. */
int Focalized_MenuTabsRail_focusTab(struct menu_tabs *tabs, unsigned int slot)
{
    (void)tabs;
    return (int)slot;
}

int Focalized_MenuTabsRail_choose(struct menu_tabs *tabs, unsigned int slot)
{
    (void)tabs;
    (void)slot;
    return 0;
}

int Focalized_MenuTabsRail_step(const struct menu_tabs *tabs, int direction)
{
    (void)tabs;
    (void)direction;
    return -1;
}

int Focalized_MenuTabsRail_focusPending(struct menu_tabs *tabs)
{
    (void)tabs;
    return 0;
}

unsigned short Focalized_MenuTabsRail_width(const struct menu_tabs *tabs)
{
    (void)tabs;
    return Focal_theme()->list_left;
}

Clay_Color Focalized_MenuTabsRail_background(const struct Focal_Theme *theme)
{
    return theme->group.page;
}

int Focalized_MenuTabsRail_groupsMyMenu(void)
{
    return 1;
}

/* The picture of the body's font that page `page`'s title begins with, or 0. */
static unsigned short Focalized_MenuTabsPage_titleMark(FM_MenuId page)
{
    struct FM_MenuNode node;
    const unsigned char *text;
    unsigned int code;
    if (FM_Menu_getNode(page, &node) != FM_Result_DONE) return 0;
    text = (const unsigned char *)node.label.utf8;
    if ((text[0] & 0xf0u) != 0xe0u || (text[1] & 0xc0u) != 0x80u || (text[2] & 0xc0u) != 0x80u) return 0;
    code = (text[0] & 0x0fu) << 12 | (text[1] & 0x3fu) << 6 | (text[2] & 0x3fu);
    return code >= 0xe000u && code <= 0xf8ffu ? (unsigned short)code : 0;
}

void Focalized_MenuTabsRail_props(const struct menu_tabs *tabs, struct Focal_TabRailProps *rail,
                                  FM_MenuId *shown, struct Focalized_MenuTabShape *shapes)
{
    for (int index = 0; index < tabs->count; ++index) {
        const struct menu_tab *tab = &tabs->tabs[index];
        rail->tab_dimmed[index] = tab->dimmed;
        if (Focalized_tabRailStockMarks()) {
            rail->tab_glyph[index] = Focalized_MenuTabsPage_titleMark(tab->page);
            /* The body's MY MENU tab, whose title begins with no mark. */
            if (!rail->tab_glyph[index] && tab->artwork == FOCAL_ASSET_TAB_MY_MENU)
                rail->tab_glyph[index] = (unsigned short)Focalized_myMenuStockMark();
        }
#ifdef FM_MENU_my_menu
        if (tab->page == FM_Id_make(FM_MENU_my_menu, 0)) {
            unsigned int glyph;
            Focalized_myMenuGlyph(&glyph);
            rail->my_menu_tab = (unsigned char)(index + 1);
            rail->my_menu_glyph = (unsigned short)glyph;
        }
#endif
        if (index == tabs->tab && Focalized_tabRailPageMarks()) {
            rail->page_marks = 1;
            rail->page = tabs->screen;
            rail->pages = tabs->screens;
        }
    }
    Focalized_MenuObservation_tabsShaped(shown, shapes, tabs->count, tabs->tab, tabs->in_rail);
}
