/* EXR II stock nodes selected by the shared named places. */
#include "fm_stock_place_nodes.h"
#include "fm_stock_menu_exr2.h"

#define DECLARE(place, node) extern struct FM_StockMenuExr2Node node;
FM_STOCK_PLACE_NODES(DECLARE)
#undef DECLARE

/* The DRIVE root entry and AE BKT child key, on a body whose wiring
 * selects its DRIVE table (drive-ae-bkt/drive.c). The installed DRIVE
 * adapter may replace the root, so the row resolves from the current table.
 * A body without the fact names no AE BKT DRIVE row. */
extern const unsigned short FM_StockMenuExr2_driveAeBkt[2] __attribute__((weak));

/* What every place names. The playback menu is not here: stock keeps it in
 * its table of menu roots, so its node is filled in when it is first read.
 * A row place keeps its page and key, and where its row was last found. */
struct FM_StockAnchorTarget FM_StockMenu_anchorTargets[FM_STOCK_MENU_PLACE_COUNT - 1] = {
#define NODE(place, owner) [place - 1] = {.node = &owner},
    FM_STOCK_PLACE_NODES(NODE)
#undef NODE
#define ROW(place, owner, child_key) [place - 1] = {.page = &owner, .key = child_key},
    FM_STOCK_PLACE_ROWS(ROW)
#undef ROW
};
/* Tools read the place table back through this count. */
unsigned int FM_StockMenu_anchorCount = FM_STOCK_MENU_PLACE_COUNT - 1;

/* The node a row place's row opens now, shown or hidden. Where the row sits
 * is remembered, never which node it opens: a mod's row takes the stock row's
 * place in the table, and stock's comes back while its feature is hidden. */
static const struct FM_StockMenuExr2Node *rowNode(struct FM_StockAnchorTarget *target)
{
    const struct FM_StockMenuExr2Child *children = target->page ? target->page->children : 0;
    unsigned int raw;
    if (!children) return target->node = 0;
    if (target->node && children[target->raw].key == target->key)
        return target->node = children[target->raw].node;
    for (raw = 0; raw < FM_STOCK_MENU_ROW_LIMIT; ++raw) {
        if ((unsigned int)children[raw].key == FM_STOCK_MENU_EXR2_END_KEY &&
            !children[raw].node) break;
        if (children[raw].key == target->key) {
            target->raw = (unsigned short)raw;
            return target->node = children[raw].node;
        }
    }
    return target->node = 0;
}

static struct FM_StockAnchorTarget *placeTarget(FM_StockMenuPlace place)
{
    /* Reading the count keeps it in the image: tools name it to walk the table. */
    if ((unsigned int)place == 0 || (unsigned int)place > FM_StockMenu_anchorCount)
        return 0;
    return &FM_StockMenu_anchorTargets[place - 1];
}

const struct FM_StockMenuExr2Node *FM_StockMenu_anchor(FM_StockMenuPlace place)
{
    struct FM_StockAnchorTarget *target = placeTarget(place);
    const struct FM_StockMenuExr2Node *const *roots;
    if (!target) return 0;
    if (place == FM_STOCK_MENU_PLACE_AE_BKT_DRIVE) {
        const struct FM_StockMenuExr2Node *page;
        if (!FM_StockMenuExr2_driveAeBkt) return 0;
        roots = FM_STOCK_MENU_EXR2_ROOTS();
        page = roots[FM_StockMenuExr2_driveAeBkt[0]];
        if (target->page != page) target->node = 0;
        target->page = page;
        target->key = FM_StockMenuExr2_driveAeBkt[1];
        return rowNode(target);
    }
    if (target->page) return rowNode(target);
    if (target->node) return target->node;
    if (place == FM_STOCK_MENU_PLACE_PLAYBACK) {
        roots = FM_STOCK_MENU_EXR2_ROOTS();
        return target->node = roots[FM_STOCK_MENU_ROOT_PLAYBACK];
    }
    return 0;
}

int FM_StockMenu_anchorKey(FM_StockMenuPlace place,
                           const struct FM_StockMenuExr2Node **page, unsigned int *key)
{
    struct FM_StockAnchorTarget *target;
    if (!page || !key) return 0;
    target = placeTarget(place);
    if (!target) return 0;
    if (place == FM_STOCK_MENU_PLACE_AE_BKT_DRIVE && !target->page) FM_StockMenu_anchor(place);
    if (!target->page) return 0;
    *page = target->page;
    *key = target->key;
    return 1;
}
