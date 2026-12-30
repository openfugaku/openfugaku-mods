#include "api.h"
#include "x70mod.h"

/* Q uses four native resource-item calls outside the list renderer. Keep its
 * native font/palette/coordinates/order; only resource ids are extended. */
#include "x70_resources.h"
#include "x70_text.h"
#include "x70_qfn.h"
#include "ui/menus/ui_drawing.h"
void x70_resources_tree_item(const struct item_019c *item);
/* The first call draws the header title, the selected tile's caption. An
 * owner prefix goes first at the title's place, fitted to at most
 * Q_PREFIX_WIDTH; the caption follows after Q_PREFIX_GAP. Units are the
 * 640-wide OSD coordinates the item uses (1.125 LCD pixels each). */
#define Q_PREFIX_WIDTH 260
#define Q_PREFIX_GAP 16
const char *(*x70_qfn_q_title_prefix)(unsigned int title);
static const char *q_prefix;
static const char *q_prefix_text(const struct x70_text_resource *resource)
{ (void)resource; return q_prefix; }
X70_TEXT_RESOURCE(q_prefix_resource)={.magic=X70_TEXT_RESOURCE_MAGIC,.text_fn=q_prefix_text,.fit_width=Q_PREFIX_WIDTH};
static int q_title_drawn;
static void q_title_item(const struct item_019c *item)
{
    struct item_019c part;
    int width;
    q_title_drawn=1;
    q_prefix=item&&x70_qfn_q_title_prefix?x70_qfn_q_title_prefix(item->id_04):0;
    if(!q_prefix||!*q_prefix){x70_resources_tree_item(item);return;}
    app_copy_bytes(&part,item,sizeof part);
    part.id_04=X70_RESOURCE_ID(q_prefix_resource);
    x70_resources_tree_item(&part);
    width=x70_text_native_width(q_prefix);
    if(width>Q_PREFIX_WIDTH)width=Q_PREFIX_WIDTH;
    app_copy_bytes(&part,item,sizeof part);
    part.x_10+=width+Q_PREFIX_GAP;
    x70_resources_tree_item(&part);
}
/* Titles 0xc04/0x9db (a live value, e.g. LCD brightness) are drawn by stock's
 * general value renderer instead of the first call, from the title's place
 * onward; the prefix then ends at the header's right edge, Q_HEADER_RIGHT.
 * The second call, the selected tile's plate, follows either title. */
#define Q_HEADER_RIGHT 630
static void q_plate_item(const struct item_019c *item)
{
    struct item_019c part;
    int width;
    if(!q_title_drawn&&item&&x70_qfn_q_title_prefix&&(q_prefix=x70_qfn_q_title_prefix(0))&&*q_prefix){
        app_copy_bytes(&part,item,sizeof part);
        width=x70_text_native_width(q_prefix);
        if(width>Q_PREFIX_WIDTH)width=Q_PREFIX_WIDTH;
        part.id_04=X70_RESOURCE_ID(q_prefix_resource);
        part.x_10=Q_HEADER_RIGHT-width;part.y_12=0;part.bracket_70=0;
        part.fg_60=7;part.fg_alpha_64=0xff;part.bg_68=0;part.bg_alpha_6c=0;
        x70_resources_tree_item(&part);
    }
    q_title_drawn=0;
    x70_resources_tree_item(item);
}
FM_HOOK_CALL(overlay_draw_four_column_choices, overlay_draw_resource_item, 1, q_title_item);
FM_HOOK_CALL(overlay_draw_four_column_choices, overlay_draw_resource_item, 2, q_plate_item);
FM_HOOK_CALL(overlay_draw_four_column_choices, overlay_draw_resource_item, 3, x70_resources_tree_item);
FM_HOOK_CALL(overlay_draw_four_column_choices, overlay_draw_resource_item, 4, x70_resources_tree_item);
/* EDIT/SAVE QUICK MENU has its own resource-item sites. Declarations without
 * artwork use their text label in the editor tile, through the same native
 * font/palette path as the ordinary Q grid. */
FM_HOOK_CALL(overlay_draw_four_column_frame, overlay_draw_resource_item, 1, x70_resources_tree_item);
FM_HOOK_CALL(overlay_draw_four_column_frame, overlay_draw_resource_item, 2, x70_resources_tree_item);
FM_HOOK_CALL(overlay_draw_four_column_frame, overlay_draw_resource_item, 3, x70_resources_tree_item);
/* Fn's stock list offers each row to the same native value renderer before
 * its bitmap fallback. Share the committed text-resource receiver there;
 * stock owns the list summary, palette, positions, band and scrolling. */
struct ov48u_selection_value_request;
int x70_resources_tree_selection_value(struct ov48u_selection_value_request *request);
void (*x70_resources_choice_row_observer)(const struct ov48u_selection_value_request *request);
static int choice_row(struct ov48u_selection_value_request *request)
{
    if (x70_resources_choice_row_observer && request) x70_resources_choice_row_observer(request);
    return x70_resources_tree_selection_value(request);
}
FM_HOOK_CALL(overlay_draw_choice_list, overlay_draw_selection_value, 1, choice_row);
FM_HOOK_CALL(overlay_draw_choice_list, overlay_draw_selection_value, 2, choice_row);
FM_HOOK_CALL(overlay_draw_choice_list, overlay_draw_selection_value, 3, choice_row);
