/* Production Q slot adapter and menu rows, built as one unit. */
#include "../../menu_quick_edit_x70_110.c"
#include "../../menu_rows.c"
#include "fm_event.h"
#include "x70_vectors.h"
/* The enrolled declaration the test's stub of x70_qfn_native_q_assignment_binding returns for key 0. */
const struct x70_qfn_binding probe_binding = {.label=0x704, .menu_icon=0xf191};

/* Entry points for the emulator checks, one per Q slot adapter call. */
#define PROBE __attribute__((noinline, used))
PROBE int probe_slot_row(unsigned int tile, struct Focal_Row *row)
{
    struct Focalized_MenuItem item;
    if (!Focalized_qSlot(tile, &item)) return 0;
    item.grid->read(&item, row);
    return 1;
}
PROBE int probe_option(unsigned int tile, unsigned int key, struct Focal_Row *row)
{
    struct Focalized_MenuItem item;
    if (!Focalized_qSlot(tile, &item)) return 0;
    item.grid->option(&item, key, row);
    return 1;
}
PROBE int probe_apply(unsigned int tile, unsigned int key)
{
    struct qfn_stock_action choices;
    if (!Focalized_qSlotChoices(tile, &choices)) return 0;
    choices.apply(&choices, key);
    return 1;
}
PROBE unsigned int probe_current(unsigned int tile)
{
    struct qfn_stock_action choices;
    if (!Focalized_qSlotChoices(tile, &choices)) return ACTION_VALUE_NONE;
    return qfn_stock_selected(&choices);
}
PROBE unsigned int probe_artwork(const struct Focal_Row *row) {
    struct Focal_ResolvedAsset asset = {0};
    return Focalized_x70AssetResolve(row->icon_role, &asset) ? asset.id :
        row->icon_vector ? row->icon_vector : row->icon_glyph; }
static const void *volatile probe_exports[8];
static void probe_init(void) {
    probe_exports[0] = probe_slot_row; probe_exports[1] = probe_option;
    probe_exports[2] = probe_apply; probe_exports[3] = probe_current;
    probe_exports[4] = probe_artwork; probe_exports[5] = x70_vectors_measure;
    probe_exports[6] = Focalized_qSlot; probe_exports[7] = &probe_binding; }

FM_ON(FM_BootSettings, probe_init);
