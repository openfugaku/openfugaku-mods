#include "x70mod.h"
#include "fm_event.h"
#include "bindings_indicator.h"
#include "change.h"
#if X70_BINDINGS_INDICATOR_X30
#include "../indicator-x30/indicator.c"
#else
/* After a bound control changes a choice, the new value shows for a moment
 * above the center of the shooting screen, drawn as its Q tile draws it
 * (stock's per-setting value renderer, else words 0 and 1 of the value's
 * record in the setting's Q choice node) on a black plate the size of a Q tile, as a passive
 * screen overlay: stock's shooting information
 * stays. DESIGN.md: "Change indicator". */
#include "api.h"
#include "native_state_target.h"
#include "qfn_native_target.h"
#include "x70_menu.h"
#include "x70_screen_overlay.h"
#include "x70_screen_cache.h"
#include "fm_action.h"
#include "x70_qfn.h"
#include "ui/menus/ui_drawing.h"
#include "ui/menus/selection_renderer_views.h"
#include "x70_osd_image.h"
#include "indicator.h"
#include "x70_lifetime.h"

void x70_resources_tree_item(const struct item_019c *item);

#define Q_ROOT QFN_NATIVE_Q_SCENE
#define SHOW_MS 2000                /* after the last change */
/* Q value grid cell (x = (column + 1) * 20, y = row * 24 overlay units):
 * centered, about 30% of the way from the screen's center to its top. */
#define COLUMN 13
#define ROW 6
#define WHITE 7
/* Black plate the size of a Q tile (lib/menu/ICON-DESIGN.md: tile pitch
 * 180x96 LCD pixels, value centered in it), centered on the value at
 * (360, 168). */
#define PLATE_WIDTH 180
#define PLATE_HEIGHT 96
#define PLATE_X (360 - PLATE_WIDTH / 2)
#define PLATE_Y (168 - PLATE_HEIGHT / 2)
#define PLATE_GROUP 19               /* rearmost SDK draw group: behind the value */
#define UI_MODE_REC ((int)FUJIMOD_NATIVE_REC_MODE)

X70_SHARED volatile unsigned int bindings_indicator_setting, bindings_indicator_key;
X70_SHARED volatile unsigned int bindings_indicator_shown;
static struct x70_timer timer;
static X70_SHARED const struct x70_qfn_binding *indicated_record;
static const unsigned int plate_row[PLATE_WIDTH] = {[0 ... PLATE_WIDTH - 1] = 0x00000080}; /* A,B,G,R: black at 50% */

/* The value at the indicator cell in one palette color. */
static void draw_value(unsigned int setting, unsigned int key, int color)
{
    struct ov48u_selection_value_request request = {0};
    struct item_019c value;
    struct x70_qfn_stock_choice native;
    const struct x70_qfn_binding *action=READ(indicated_record);
    const struct x70_menu_node *node;
    unsigned int row, word, resource;
    request.event = Q_ROOT;
    request.setting = (int)setting;
    request.value = (int)key;
    request.column = COLUMN;
    request.row = ROW;
    overlay_set_palette_components(color, 0xff, 0, 0);
    overlay_select_panel_font(0xf);
    if (!action) return;
    if (action->stock_choice && action->stock_choice(action->setting->context,key,&native)) {
        request.setting=(int)native.setting;
        request.value=(int)native.key;
    }
    if (overlay_draw_general_choice_value(&request)) return;
    node = action ? (const struct x70_menu_node *)action->choices : 0;
    if (!node || !node->children_18 || !node->records_1c) return;
    for (row = 0; node->children_18[row].key != X70_MENU_CHILD_END_KEY; ++row)
        if ((unsigned int)node->children_18[row].key == key) break;
    if (node->children_18[row].key == X70_MENU_CHILD_END_KEY) return;
    for (word = 0; word < 2; ++word) {
        resource = (unsigned int)node->records_1c[row].word[word];
        if (!resource) continue;
        overlay_select_panel_font(0xf);
        overlay_initialize_resource_item(&value);
        value.id_04 = resource;
        value.x_10 = (short)((COLUMN + 1) * 20 + (int)word * 60);
        value.y_12 = ROW * 24;
        value.halign_20 = 4;
        value.valign_24 = 3;
        value.fg_60 = color;
        value.fg_alpha_64 = 0xff;
        value.bg_68 = 0;
        value.bg_alpha_6c = 0;
        x70_resources_tree_item(&value);
    }
}

/* A 50% black Q-tile-sized plate behind the value, then the value in white. */
static void raster_indicator(void)
{
    if (!READ(bindings_indicator_shown) || FUJIMOD_NATIVE_MODE() != UI_MODE_REC ||
        READ(menu_cursor.active_1368)) return;
    x70_osd_image_in_group(PLATE_GROUP, PLATE_X, PLATE_Y, plate_row, PLATE_WIDTH, PLATE_HEIGHT, 0,
                           PLATE_WIDTH, PLATE_HEIGHT);
    draw_value(READ(bindings_indicator_setting), READ(bindings_indicator_key), WHITE);
}

/* Zero-filled, so the image builder can spill it out of the primary region;
 * indicator_init sets its storage before it registers the only draw. */
X70_SHARED static struct x70_screen_cache indicator_cache;
X70_SHARED static unsigned int indicator_revision;
static void bindings_indicator_draw(void)
{
    if(!READ(bindings_indicator_shown) || FUJIMOD_NATIVE_MODE()!=UI_MODE_REC ||
        READ(menu_cursor.active_1368))return;
    x70_screen_cache_present(&indicator_cache,READ(indicator_revision),PLATE_X,PLATE_Y,PLATE_WIDTH,PLATE_HEIGHT,raster_indicator);
}

static void hide(void)
{
    WRITE(bindings_indicator_shown, 0);
    x70_menu_redraw();
}

void bindings_indicate(FM_ActionId id, unsigned int key)
{
    /* Stock draws a setting's value by the setting's own number, and the Q
     * choice node holds the artwork of the rest: both are the enrollment's.
     * An action that is not enrolled shows the plate alone. */
    const struct x70_qfn_binding *binding=x70_qfn_binding_for_action(id);
    if (bindings_announce_change(binding, key)) {
        if (READ(bindings_indicator_shown)) hide();
        return;
    }
    WRITE(indicated_record, binding);
    WRITE(bindings_indicator_setting, binding ? x70_mod_setting_id_for_owner(binding->owner) : 0);
    WRITE(bindings_indicator_key, key);
    /* The new revision publishes the value written above: a reader that
     * sees it (the screen cache, a walkthrough) also sees this key. */
    WRITE(indicator_revision,READ(indicator_revision)+1);
    WRITE(bindings_indicator_shown, 1);
    x70_timer_start(&timer, X70_TIMER_ONESHOT, SHOW_MS, hide);
    x70_menu_redraw();
}

static void indicator_init(void)
{
    indicator_cache.storage=&x70_screen_cache_object_storage;
    x70_screen_overlay_register(bindings_indicator_draw);
}
FM_ON(FM_BootScreenOn, indicator_init);

#endif
