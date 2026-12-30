/* The stock rail over the root's pages, on the XPP bodies whose REC and SET UP menu the tree
 * is (X-T20 2.11, X-T2 4.41, X-E3 1.32): one entry per stock tab in the camera's own look, each
 * naming the tree page it shows or handing that tab to the body's own screen, with the parts
 * of the chosen page behind one entry (menu_tabs_page.h). */
#include "MenuStack.h"
#include "menu_tabs.h"
#include "menu_tabs_page.h"
#include "focal_components.h"
#include "fm_menu_revision.h"
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
#include "fm_menu_declarations.h"
#include "my_menu_views.h"
#endif

__attribute__((weak))
int Focalized_pageRail(FM_MenuId page, struct Focalized_RailEntry *out)
{
    (void)page;
    (void)out;
    return 0;
}

__attribute__((weak))
int Focalized_pageRailSelected(unsigned int tab)
{
    (void)tab;
    return 0;
}

__attribute__((weak))
unsigned short Focalized_pageRailWidth(void)
{
    return 0;
}

unsigned int Focalized_MenuTabsRail_pages(void)
{
    return FOCALIZED_RAIL_ENTRIES;
}

/* Read the stock rail over the menu's pages: each entry names a page the
 * tree shows, or one it hands back to the body's own screen. */
void Focalized_MenuTabsRail_read(struct menu_tabs *tabs)
{
    struct Focalized_RailEntry entries[FOCALIZED_RAIL_ENTRIES];
    int count = 0;
    tabs->rail_count = 0;
    if (!tabs->page_count) return;
    count = Focalized_pageRail(tabs->pages[0], entries);
    if (count <= 0 || count > FOCALIZED_RAIL_ENTRIES) return;
    for (int index = 0; index < count; ++index)
        tabs->rail_entries[index] = entries[index];
    tabs->rail_count = (unsigned char)count;
}

int Focalized_MenuTabsRail_current(struct menu_tabs *tabs)
{
    const uint32_t revision = FM_Menu_revision();
    const int current = tabs->tree_revision == revision;
    tabs->tree_revision = revision;
    return current;
}

/* The page tab a stock rail slot shows, or -1 when the body's own screen
 * shows that tab: its page's first tab, or the tab the rail already shows
 * when it is one of the page's. */
/* The page tab a rail slot shows, or -1 when the body's own screen shows that slot. */
static int Focalized_MenuTabsRail_slotTab(const struct menu_tabs *tabs, int slot)
{
    int index;
    FM_MenuId page;
    if (!tabs->rail_count || slot < 0 || slot >= tabs->rail_count) return -1;
    page = tabs->rail_entries[slot].page == FOCALIZED_RAIL_NONE ||
        tabs->rail_entries[slot].page >= tabs->page_count ? FM_MENU_NONE :
        tabs->pages[tabs->rail_entries[slot].page];
    if (page == FM_MENU_NONE) return -1;
    if (tabs->count && tabs->tabs[tabs->tab].page == page) return tabs->tab;
    for (index = 0; index < tabs->count; ++index)
        if (tabs->tabs[index].page == page) return index;
    return -1;
}

unsigned int Focalized_MenuTabsRail_slot(const struct menu_tabs *tabs)
{
    for (unsigned int slot = 0; slot < tabs->rail_count; ++slot)
        if (Focalized_MenuTabsRail_slotTab(tabs, (int)slot) == tabs->tab) return slot;
    return tabs->tab;
}

int Focalized_MenuTabsRail_focusTab(struct menu_tabs *tabs, unsigned int slot)
{
    if (!tabs->rail_count) return (int)slot;
    if (slot >= tabs->rail_count) return -1;
    const int mapped = Focalized_MenuTabsRail_slotTab(tabs, (int)slot);
    /* A page whose rows the shown arrangement lists too: the rows move to its group. */
    if (mapped != tabs->tab && !Focalized_MenuTabsPage_sharesChosen(tabs, mapped) &&
        Focalized_pageRailSelected(tabs->rail_entries[slot].tab)) return -1;
    return mapped;
}

int Focalized_MenuTabsRail_choose(struct menu_tabs *tabs, unsigned int slot)
{
    if (!tabs->rail_count) return 0;
    if (slot >= tabs->rail_count) return 1;
    if (Focalized_MenuTabsRail_slotTab(tabs, (int)slot) >= 0) return 0;
    (void)Focalized_pageRailSelected(tabs->rail_entries[slot].tab);
    return 1;
}

int Focalized_MenuTabsRail_step(const struct menu_tabs *tabs, int direction)
{
    if (!tabs->rail_count) return -1;
    const unsigned int slot = Focalized_MenuTabsRail_slot(tabs);
    const int count = (int)tabs->rail_count;
    const int delta = direction % count;
    return (int)(((int)slot + delta + count) % count);
}

int Focalized_MenuTabsRail_focusPending(struct menu_tabs *tabs)
{
    if (!tabs->rail_count) return 0;
    Focal_focus(tabs->rail, Focal_TabRail_member(tabs->rail, Focalized_MenuTabsRail_slot(tabs)));
    return 1;
}

/* The stock rail's width and its inset from the rows, as the body gives it. */
unsigned short Focalized_MenuTabsRail_width(const struct menu_tabs *tabs)
{
    const unsigned short width = tabs->rail_count ? Focalized_pageRailWidth() : 0;
    return width ? width : Focal_theme()->list_left;
}

/* The camera's menu page is its theme's background, as its own screen draws it, not the
 * X70's group page. */
Clay_Color Focalized_MenuTabsRail_background(const struct Focal_Theme *theme)
{
    return theme->background;
}

int Focalized_MenuTabsRail_groupsMyMenu(void)
{
    return 0;
}

void Focalized_MenuTabsRail_props(const struct menu_tabs *tabs, struct Focal_TabRailProps *rail,
                                  FM_MenuId *shown, struct Focalized_MenuTabShape *shapes)
{
    /* The stock rail: its own entries, each page tab's entry, and the rule
     * before SET UP. */
    if (tabs->rail_count) {
        rail->rail_count = tabs->rail_count;
        for (int slot = 0; slot < tabs->rail_count; ++slot) {
            const int tab = Focalized_MenuTabsRail_slotTab(tabs, slot);
            rail->rail_entry[slot] = tab < 0 ? FOCALIZED_RAIL_NONE : (unsigned char)tab;
            rail->rail_glyph[slot] = tabs->rail_entries[slot].glyph;
            rail->rail_icon[slot] = tabs->rail_entries[slot].icon;
#ifdef FM_MENU_my_menu
            if (tab >= 0 && tabs->tabs[tab].page == FM_Id_make(FM_MENU_my_menu, 0)) {
                unsigned int glyph;
                rail->rail_glyph[slot] = Focalized_myMenuGlyph(&glyph);
                rail->rail_accessory_glyph[slot] = glyph;
                rail->rail_left_cue[slot] = 1;
            }
#endif
            rail->rail_accent[slot] = tabs->rail_entries[slot].accent;
            rail->rail_divider[slot] = tabs->rail_entries[slot].divider;
            rail->rail_dimmed[slot] = tabs->rail_entries[slot].dimmed;
        }
    }
    if (tabs->rail_count && tabs->count) {
        const struct menu_tab *selected = &tabs->tabs[tabs->tab];
        const unsigned int first = tabs->tab - selected->part;
        rail->rail_page = selected->part;
        rail->rail_pages = selected->parts;
        /* An arranged list shares its rows across the shooting tabs. */
        rail->rail_neutral_separator = Focalized_pageArrangement(selected->page) != selected->page;
        Focalized_MenuObservation_tabsShaped(shown + first, shapes + first,
                                             selected->parts, selected->part, tabs->in_rail);
    } else {
        Focalized_MenuObservation_tabsShaped(shown, shapes, tabs->count, tabs->tab, tabs->in_rail);
    }
}
