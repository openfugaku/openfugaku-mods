/* Preserve shooting rows that the arrangement does not name. The declared
 * links, including the rows moved to SET-UP, are the source of placement.
 * There is no remembered copy of the native menu. */
#include "app.h"
#include "MenuStack.h"
#include "fm_stock_menu_native.h"
#include "menu_tabs.h"
#include <string.h>
#include "fm_menu_declarations.h"
#include "fm_mod_menu.h"

static int Focalized_flattenShootingPage(FM_MenuId id)
{
    switch (id) {
#ifdef FM_MENU_fujimod_page
    case FM_MENU_fujimod_page:
#endif
#ifdef FM_MENU_film_effects
    case FM_MENU_film_effects:
#endif
#ifdef FM_MENU_color_chrome
    case FM_MENU_color_chrome:
#endif
#ifdef FM_MENU_ae_af_scene
    case FM_MENU_ae_af_scene:
#endif
        return 1;
    default:
        return 0;
    }
}

/* Find the destination of a native shooting row. Both fallback and native
 * entry routes use the same declaration lookup. */
static FM_MenuId Focalized_arrangementLink(FM_MenuId id, FM_MenuId *setup_page)
{
    static const FM_StockMenuPlace pages[] = {
        FM_STOCK_MENU_PLACE_BUTTON_DIAL, FM_STOCK_MENU_PLACE_SCREEN_SETUP, FM_STOCK_MENU_PLACE_SAVE_DATA,
    };
    FM_MenuId link = FM_ModMenu_linkTo(FM_MENU_focalized_shooting, id);
    *setup_page = FM_MENU_NONE;
    if (link != FM_MENU_NONE) return link;
    for (unsigned int i = 0; i < sizeof pages / sizeof pages[0]; ++i) {
        const FM_MenuId page = FM_Menu_placeId(pages[i]);
        link = Focalized_extraRowLink(page, id);
        if (link != FM_MENU_NONE) {
            *setup_page = page;
            return link;
        }
    }
    return FM_MENU_NONE;
}

static int Focalized_arranged(FM_MenuId id)
{
    FM_MenuId setup_page;
    return Focalized_arrangementLink(id, &setup_page) != FM_MENU_NONE;
}

/* Count unlinked rows, or return one by its place in their native order. */
static FM_MenuId Focalized_fallbackRow(FM_MenuId page, int wanted, int *count)
{
    struct FM_MenuNode parent;
    int index;
    if (FM_Menu_getNode(page, &parent) != FM_Result_DONE) return FM_MENU_NONE;
    for (index = 0; index < parent.child_count; ++index) {
        FM_MenuId row = FM_Menu_getChildId(page, index);
        if (row == FM_MENU_NONE) continue;
        if (Focalized_flattenShootingPage(row)) {
            FM_MenuId child = Focalized_fallbackRow(row, wanted, count);
            if (child != FM_MENU_NONE) return child;
        } else if (!Focalized_arranged(row)) {
            struct FM_MenuNode node;
            if (!Focalized_resolveNode(row, &node) || node.status == FM_MenuStatus_HIDDEN) continue;
            if ((*count)++ == wanted) return row;
        }
    }
    return FM_MENU_NONE;
}

int Focalized_shootingFallbackCount(uint32_t parent)
{
    static uint32_t revision;
    static int count = -1;
    const uint32_t current = FM_Menu_revision();
    (void)parent;
    if (FM_Menu_getRootId() == FM_MENU_NONE) return 0;
    if (count < 0 || revision != current) {
        revision = current;
        count = 0;
        Focalized_fallbackRow(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHOOTING), -1, &count);
    }
    return count;
}

void Focalized_shootingFallbackNode(uint32_t item, struct FM_MenuNode *out)
{
    int count = 0;
    out->kind = FM_MenuKind_LINK;
    out->target = Focalized_fallbackRow(FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHOOTING), (int)item - 1, &count);
    if (out->target == FM_MENU_NONE) out->status = FM_MenuStatus_HIDDEN;
}

static FM_MenuId Focalized_fallbackLink(FM_MenuId target)
{
    const int count = Focalized_shootingFallbackCount(0);
    for (int index = 0; index < count; ++index) {
        struct FM_MenuNode node;
        Focalized_shootingFallbackNode((uint32_t)index + 1u, &node);
        if (node.target == target)
            return FM_ModMenu_computedRow(FM_MENU_focalized_shooting__movie__rows, index);
    }
    return FM_MENU_NONE;
}

/* 1 when the arrangement hides `link`. A stock row's link is hidden where a
 * mod's tree replaces that row, and a link to the replaced row counts as a
 * link to the tree, so a page can be "linked" only through a hidden row. */
static int Focalized_hiddenLink(FM_MenuId link)
{
    struct FM_MenuNode node;
    return FM_Menu_getNode(link, &node) == FM_Result_DONE && node.status == FM_MenuStatus_HIDDEN;
}

/* Keep the selected native row and any page beneath it. Drop any wrapper
 * pages that the interface replaces with a section or a SET-UP link. A
 * hidden link places nothing: the interface does not show the row there. */
void Focalized_placeShootingLink(struct Focalized_AppOpening *place)
{
    if (!place->depth || place->path[0] != FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHOOTING)) return;
    for (unsigned int index = 1; index <= place->depth; ++index) {
        const int selected = index == place->depth;
        const FM_MenuId target = selected ? place->row : place->path[index];
        FM_MenuId setup_page;
        FM_MenuId link = Focalized_arrangementLink(target, &setup_page);
        if (link != FM_MENU_NONE && Focalized_hiddenLink(link)) continue;
        if (link == FM_MENU_NONE && !Focalized_flattenShootingPage(target))
            link = Focalized_fallbackLink(target);
        if (link == FM_MENU_NONE) continue;
        const unsigned int prefix = setup_page == FM_MENU_NONE ? 1u : 2u;
        const unsigned int remaining = place->depth - index;
        if (prefix + remaining > FOCALIZED_OPENING_DEPTH) return;
        memmove(place->path + prefix, place->path + index,
                remaining * sizeof place->path[0]);
        if (setup_page != FM_MENU_NONE) {
            place->path[0] = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SETUP);
            place->path[1] = setup_page;
        }
        place->depth = (unsigned char)(prefix + remaining);
        if (selected) place->row = link;
        else place->path[prefix] = link;
        return;
    }
}

/* The original anchor can still be read after an installed replacement
 * has removed it from the stock shooting table. Offer the original only
 * when that table still lists it. */
static enum FM_MenuStatus Focalized_stockShootingStatus(FM_StockMenuPlace anchor)
{
    static const FM_StockMenuPlace anchors[] = {
        FM_STOCK_MENU_PLACE_SCENE_POSITION, FM_STOCK_MENU_PLACE_HIGHLIGHT_TONE, FM_STOCK_MENU_PLACE_SHADOW_TONE,
        FM_STOCK_MENU_PLACE_SELECT_CUSTOM_SETTING, FM_STOCK_MENU_PLACE_EDIT_CUSTOM_SETTING,
        FM_STOCK_MENU_PLACE_AE_AF_LOCK_MODE, FM_STOCK_MENU_PLACE_AE_AF_LOCK_BUTTON,
    };
    static uint32_t revision;
    static unsigned int listed;
    static int ready;
    const uint32_t current = FM_Menu_revision();
    if (!ready || revision != current) {
        const FM_MenuId page = FM_Menu_placeId(FM_STOCK_MENU_PLACE_SHOOTING);
        struct FM_MenuNode root;
        if (FM_Menu_getNode(page, &root) != FM_Result_DONE) return FM_MenuStatus_HIDDEN;
        listed = 0;
        for (int index = 0; index < root.child_count; ++index) {
            const FM_MenuId row = FM_Menu_getChildId(page, index);
            for (unsigned int slot = 0; slot < sizeof anchors / sizeof anchors[0]; ++slot)
                if (row == FM_Menu_placeId(anchors[slot])) listed |= 1u << slot;
        }
        revision = current;
        ready = 1;
    }
    for (unsigned int slot = 0; slot < sizeof anchors / sizeof anchors[0]; ++slot)
        if (anchor == anchors[slot] && (listed & (1u << slot))) return FM_MenuStatus_ENABLED;
    return FM_MenuStatus_HIDDEN;
}

enum FM_MenuStatus Focalized_stockSceneStatus(void)
{
    return Focalized_stockShootingStatus(FM_STOCK_MENU_PLACE_SCENE_POSITION);
}

enum FM_MenuStatus Focalized_stockHighlightStatus(void)
{
    return Focalized_stockShootingStatus(FM_STOCK_MENU_PLACE_HIGHLIGHT_TONE);
}

enum FM_MenuStatus Focalized_stockShadowStatus(void)
{
    return Focalized_stockShootingStatus(FM_STOCK_MENU_PLACE_SHADOW_TONE);
}

enum FM_MenuStatus Focalized_stockCustomStatus(void)
{
    return Focalized_stockShootingStatus(FM_STOCK_MENU_PLACE_EDIT_CUSTOM_SETTING);
}

enum FM_MenuStatus Focalized_stockSelectCustomStatus(void)
{
    return Focalized_stockShootingStatus(FM_STOCK_MENU_PLACE_SELECT_CUSTOM_SETTING);
}

enum FM_MenuStatus Focalized_stockLockModeStatus(void)
{
    return Focalized_stockShootingStatus(FM_STOCK_MENU_PLACE_AE_AF_LOCK_MODE);
}

enum FM_MenuStatus Focalized_stockLockButtonStatus(void)
{
    return Focalized_stockShootingStatus(FM_STOCK_MENU_PLACE_AE_AF_LOCK_BUTTON);
}

/* The film editor opens its canvas through a command. Its shooting menu
 * entry still gets a disclosure. The standard row draws all other cues. */
int Focalized_groupedEditorDisclosure(const struct FM_MenuNode *node)
{
#ifdef FM_MENU_film_editor
    return node->id == FM_MENU_film_editor;
#else
    (void)node;
    return 0;
#endif
}
