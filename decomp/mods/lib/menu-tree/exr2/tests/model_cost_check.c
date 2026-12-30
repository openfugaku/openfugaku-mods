/* What re-entering the menu costs the menu model: the menu reads every
 * declared node, and each node's record, again. The tables here are the size
 * the build writes for the X-E2S and X70 (about 260 nodes, 210 records),
 * halved, and the check counts the table rows the lookups visit. A lookup
 * that walks a whole table visits that table's length for every node. */
#include "fm_menu_model_cost.h"
#include "fm_mod_menu.h"
#include "fm_projection.h"
#include "utest.h"

#include <stdio.h>
#include <string.h>

/* The most rows reading every node and record may visit: 5% above the 2,870
 * visited when every lookup halves its table (2026-12-16). Walking the
 * tables, as the model did before, visited 22,720. Lower it in the change
 * that makes re-entry cheaper. */
#define REENTRY_ROWS_BUDGET 3014u

#define NODES 128u
#define R2(m, b) m(b) m((b) + 1)
#define R4(m, b) R2(m, b) R2(m, (b) + 2)
#define R8(m, b) R4(m, b) R4(m, (b) + 4)
#define R16(m, b) R8(m, b) R8(m, (b) + 8)
#define R32(m, b) R16(m, b) R16(m, (b) + 16)
#define R64(m, b) R32(m, b) R32(m, (b) + 32)
#define R128(m, b) R64(m, b) R64(m, (b) + 64)
#define MOD(index) FM_Id_make((uint16_t)(FM_ID_MOD_FIRST + (index)), 0)

static void rowText(struct FM_Text *out) { strcpy(out->utf8, "ON"); }
static enum FM_MenuStatus rowStatus(void) { return FM_MenuStatus_DISABLED; }

/* Node 0 is a page; every other node is a row of it. */
#define NODE(i) {(i) ? "ROW" : "PAGE", (i) ? FM_ID_MOD_FIRST : 0, (i) ? 0 : FM_ID_MOD_FIRST + 1, 0, \
                 (i) ? 0 : NODES - 1, (i) ? FM_MenuKind_INFO : FM_MenuKind_PAGE},
const struct FM_ModMenuNode FM_modMenuNodes[] = {R128(NODE, 0)};
const uint16_t FM_modMenuNodeCount = NODES;
const struct FM_ModMenuAttachment FM_modMenuAttachments[] = {{0}};
const uint16_t FM_modMenuAttachmentCount = 0;
/* As the build writes them: in node order, at most one row per node. */
#define TEXT(i) {FM_ID_MOD_FIRST + 4 * (i), rowText, 0},
const struct FM_ModMenuText FM_modMenuTexts[] = {R32(TEXT, 0)};
const uint16_t FM_modMenuTextCount = NODES / 4;
const struct FM_ModMenuRows FM_modMenuRows[] = {{0}};
const uint16_t FM_modMenuRowsCount = 0;
const uint32_t FM_modMenuFeatureKeys[] = {0};
#define HOOK(i) {FM_ID_MOD_FIRST + 2 * (i), 0, rowStatus, 0, 0, 0},
const struct FM_ModMenuHooks FM_modMenuHooks[] = {R64(HOOK, 0)};
const uint16_t FM_modMenuHookCount = NODES / 2;
#define VIEW(i) {FM_ID_MOD_FIRST + 8 * (i), 1, 0},
const struct FM_ModMenuViews FM_modMenuViews[] = {R16(VIEW, 0)};
const uint16_t FM_modMenuViewsCount = NODES / 8;
FM_MenuViewFunction *const *const FM_menuViews[] = {0};
const uint16_t FM_menuViewCount = 0;

/* A record for every node but the last, in node order. */
#define RECORD(i) {.tree_node = FM_ID_MOD_FIRST + (i)},
static const struct x70_menu_item records[] = {R128(RECORD, 0)};
#define LISTED(i) &records[i],
const struct x70_menu_item *const FM_projectionRecords[] = {R128(LISTED, 0) 0};
const uint16_t FM_projectionRecordCount = NODES - 1;

/* lib/menu, which this check does not link. */
int x70_menu_item_shown_by_feature(const struct x70_menu_item *item)
{ (void)item; return 1; }
struct x70_menu_node *x70_menu_item_node(const struct x70_menu_item *item)
{ (void)item; return 0; }
const struct x70_menu_item *x70_menu_row_item(const struct x70_menu_node *node, unsigned int row)
{ (void)node; (void)row; return 0; }
int x70_menu_close(void) { return 0; }
const struct x70_menu_item *x70_menu_page_opener(void) { return 0; }
const struct x70_menu_item *x70_menu_internal_active_item(void) { return 0; }
void x70_menu_refresh(void) {}

UTEST(model_cost, reading_every_node_again_stays_within_its_budget)
{
    unsigned int index;
    int found = 1;
    FM_MenuModel_rowsVisited = 0;
    for (index = 0; index < NODES; ++index) {
        struct FM_MenuNode node;
        const int described = FM_ModMenu_ownNode(MOD(index), &node) == FM_Result_DONE;
        /* What each table gives the node is unchanged by how it is found. */
        found &= described &&
            FM_Projection_record(MOD(index)) == (index < NODES - 1 ? &records[index] : 0) &&
            !strcmp(node.value.utf8, index % 4 ? "" : "ON") &&
            node.status == (index % 2 ? FM_MenuStatus_ENABLED : FM_MenuStatus_DISABLED) &&
            node.item_view == (index % 8 ? 0u : 1u);
    }
    found &= FM_Projection_record(MOD(NODES)) == 0;
    printf("re-entry: %u table rows visited (budget %u)\n", FM_MenuModel_rowsVisited,
           REENTRY_ROWS_BUDGET);
    EXPECT_TRUE(found);
    EXPECT_LE(FM_MenuModel_rowsVisited, REENTRY_ROWS_BUDGET);
}

UTEST_MAIN()
