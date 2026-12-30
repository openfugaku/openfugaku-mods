/* Owner of the Quick Menu draw passes. */
#include "fm_event.h"
#include "api.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_q_pass.h"
#include "ui/render/ov48b_state.h"

/* A reused VGL object keeps its first composition position, behind objects
 * created after it (ov48b_create_resource reuses a matching object; new
 * shape handles are appended). A Q tile's numeral drawn in an earlier pass
 * can then sit over or under another value's numeral at the same place:
 * with C2 loaded and BASE committed, C2 and C3 drew the same tile.
 * reuse_disabled makes each pass recreate its bitmap and shape objects in
 * submission order (ov48b_create_resource still reuses native text). */
#define Q_CHOICES_EVENT 0xad

/* lib/menu owns the choices pass call site and dispatches it as event 0xad;
 * the pass scope opens before stock draws and closes after it. */
static int choices_reuse;
static int choices_begin(unsigned int event, unsigned int mode)
{
    (void)mode;
    if (event != Q_CHOICES_EVENT) return 0;
    choices_reuse = ov48b_palette.reuse_disabled;
    ov48b_palette.reuse_disabled = 1;
    if (FM_StockDisplayFraming_beneathMenu) FM_StockDisplayFraming_beneathMenu();
    return 0;
}
static void choices_end(unsigned int event, unsigned int mode, int stock_drawn)
{
    (void)mode; (void)stock_drawn;
    if (event == Q_CHOICES_EVENT) ov48b_palette.reuse_disabled = choices_reuse;
}
static const struct x70_menu_selection_tree_handler choices_pass = {
    .before_stock = choices_begin, .after_stock = choices_end,
};
static void register_choices_pass(void) { (void)x70_menu_selection_tree_register(&choices_pass); }
FM_ON(FM_BootScreenOn, register_choices_pass);

void x70_q_pass_subchoices(void)
{
    int reuse = ov48b_palette.reuse_disabled;
    ov48b_palette.reuse_disabled = 1;
    if (FM_StockDisplayFraming_beneathMenu) FM_StockDisplayFraming_beneathMenu();
    overlay_draw_four_column_frame();
    ov48b_palette.reuse_disabled = reuse;
}
FM_HOOK_CALL(overlay_render_parameter_suboptions_view, overlay_draw_four_column_frame, 1,
              x70_q_pass_subchoices);
