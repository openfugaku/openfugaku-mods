#include "target_facts.generated.h"
#include "resources.h"
#include "assets.h"
/* Native Q transaction and runtime records, independent of presentation. */
#include "q_menu.h"
#include "session_internal.h"
#include "q_value.h"
#include "focal_q_paints.h"
#include "stock_artwork_paints_x70_110.h"
#include "api.h"
#include "x70_menu.h"
#include "x70_mod_settings.h"
#include "x70_action_resources.h"
#include "x70_resources.h"
#include "x70_bitmaps.h"
#include "x70_vectors.h"
#include "x70_stock_menu.h"
#include "fm_stock_menu.h"
#include "menu_rows.h"
#include "direct_actions.h"
#include "fujimod_actions.h"
#include "fujimod_bindings.h"
#include "input_profile.h"
#include "x70_qfn.h"
#include "../lib/resources/qfn-stock/stock_actions.h"
#include "stock_screen.h"
#include "x70_menu_rows.h"
#include "ui/core/ui_menu_tree_accessors.h"
#include "ui/menus/overlay_menu_ui_state.h"
#include <string.h>

int overlay_choice_setting_available(unsigned int event, unsigned int setting);

enum { Q_ROOT = 0xad, Q_CONTEXT_SETTING = 5, Q_CONTEXT_COMMIT = 0x1f };
extern void ui_rebuild_custom_setting_menu(void);

static unsigned int direct_focus;
static int direct_q;

int Focalized_qSessionActive(void) { return direct_q; }

enum Focalized_QBegin Focalized_qSessionBegin(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    if (ui_key_is_function_assigned(FOCALIZED_INPUT_KEY_Q) || FM_Binding_quickMenuAssigned())
        return FOCALIZED_Q_ASSIGNED;
    if (state.screen != FOCALIZED_STOCK_SHOOTING || Focalized_stockMenuOpen() ||
        ui_record_parameter_has_pending_change(0x56)) return FOCALIZED_Q_REFUSED;
    /* Opening the Q/Fn transaction while boot binds its actions makes
     * x70_qfn_native_bind reject the assignment tables for this whole boot. */
    if (!Focalized_sessionRegistered()) return FOCALIZED_Q_DEFERRED;
    ui_rebuild_custom_setting_menu();
    ui_input_swap_state(0);
    ui_restore_menu_setting_context(1, Q_ROOT, Q_CONTEXT_COMMIT, Q_CONTEXT_SETTING);
    x70_qfn_context(1, Q_ROOT, Q_CONTEXT_COMMIT, Q_CONTEXT_SETTING, 0);
    direct_focus = (unsigned int)ui_setting_get_current_profile_value_forward(
        FOCALIZED_SETP_QUICK_MENU_POSITION, 0) & 15u;
    direct_q = 1;
    return FOCALIZED_Q_OPENED;
}

void Focalized_qSessionEnd(int accept)
{
    if (!direct_q) return;
    direct_q = 0;
    ui_setting_set_current_profile_value_forward(FOCALIZED_SETP_QUICK_MENU_POSITION, (int)direct_focus, 0);
    /* Stock settings retain their applied values on BACK. The independent
     * mod binding transaction discards its previews on that key. */
    ui_restore_menu_setting_context(2, Q_ROOT, Q_CONTEXT_COMMIT, Q_CONTEXT_SETTING);
    x70_qfn_context(2, Q_ROOT, Q_CONTEXT_COMMIT, Q_CONTEXT_SETTING, accept);
    ui_input_swap_state(0);
    /* The settings are kept. They are published with live view's processing
     * once stock is back (settle_live_view). */
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    if (state.usb) return;
    ui_request_execution_23_with_value(Q_CONTEXT_COMMIT);
    (void)ui_record_avout_dispatch_candidate();
}

static unsigned int focused_tile(void)
{
    return direct_q ? direct_focus : Focalized_stockMenuRow() & 15u;
}

/* The title Q's screen last laid out, for tools: stock draws no Q text
 * while Focalized UI shows Q. */
struct Focal_Text Focalized_qTitleShown;

static const struct fujimod_action *q_action(unsigned int setting)
{
    const struct fujimod_action *action = qfn_stock_action_for_setting(setting);
    return action ? action : x70_qfn_action_for_setting(setting);
}

void Focalized_qValueArtwork(unsigned int setting, unsigned int key, struct Focalized_QArtwork out[2])
{
    unsigned int resources[2] = {0};
    memset(out, 0, 2 * sizeof *out);
    if (FM_StockMenu_qRecord(setting, key, 0, &resources[0]) == 1) {
        (void)FM_StockMenu_qRecord(setting, key, 1, &resources[1]);
    } else {
        /* A dial can change a setting that has no tile in the active Q
         * layout. Resolve the announced key, even if the dial moved again. */
        const struct fujimod_action *action = q_action(setting);
        resources[0] = action_artwork(action, key);
        if (!resources[0]) {
            action_caption(action, key, out[0].text.utf8, sizeof out[0].text.utf8);
            if (out[0].text.utf8[0]) out[0].kind = FOCALIZED_Q_VALUE_TEXT;
            return;
        }
    }
    for (unsigned int word = 0; word < 2; ++word) {
        unsigned int resource = resources[word];
        struct Focalized_QArtwork *art = &out[word];
        if (!resource) continue;
        art->id = Focalized_x70ArtworkId(resource);
        if (art->id > FOCALIZED_ENCODING_GLYPH_LAST) {
            art->height = ov48b_bitmap_height(art->id);
            if (x70_vectors_measure(art->id, art->height, &art->width))
                art->width = ov48b_bitmap_width(art->id);
            if (art->width && art->height) art->kind = FOCALIZED_Q_VALUE_VECTOR;
            /* The palette-8 indicators keep their own ink; every other value
             * takes the Q screen's white ink. */
            art->fixed_ink = (unsigned char)Focalized_stockIndicator(art->id);
            if (!art->fixed_ink) art->paint_set = Focalized_qValuePaintSet();
        } else {
            Focalized_menuTextSet(&art->text, x70_action_resource_caption(resource, 0));
            if (art->id >= FOCALIZED_ENCODING_GLYPH_FIRST &&
                art->id <= FOCALIZED_ENCODING_GLYPH_LAST && !art->text.utf8[3])
                art->kind = FOCALIZED_Q_VALUE_GLYPH;
            else if (art->text.utf8[0])
                art->kind = FOCALIZED_Q_VALUE_TEXT;
        }
    }
}

/* Stock's Q tile asks overlay_draw_general_choice_value first (ISO,
 * selection_value_renderer.c). While ISO is one of its six automatic
 * choices that routine draws one composed ISO AUTO value instead of the
 * record word's ICON_ISO_AUTO_3. Keep the option artwork on an editable
 * focused tile so AUTO profiles with the same limit stay distinguishable,
 * including when the tile has no scrollable strip. */
static void q_iso_automatic(struct Focalized_QArtwork out[2])
{
    static const unsigned int automatic[6] = {
        0xff0005a8u, /* AUTO */
        0xff0005abu, /* AUTO 400 */
        0xff0005adu, /* AUTO 800 */
        0xff0005a9u, /* AUTO 1600 */
        0xff0005aau, /* AUTO 3200 */
        0xff0005acu, /* AUTO 6400 */
    };
    const struct ov48_ui_values *ui = ov48_ui.value;
    unsigned int choice = ui ? (unsigned int)ui->primary_choice : 6u;
    struct Focalized_QArtwork *art = &out[0];
    if (choice >= 6) return;
    memset(out, 0, 2 * sizeof *out);
    art->id = automatic[choice];
    art->height = ov48b_bitmap_height(art->id);
    if (x70_vectors_measure(art->id, art->height, &art->width))
        art->width = ov48b_bitmap_width(art->id);
    if (art->width && art->height) art->kind = FOCALIZED_Q_VALUE_VECTOR;
    art->paint_set = Focalized_qValuePaintSet();
}

/* The X70's Q values are ink on the tile's face; no well is needed. */
int Focalized_qBodyValueWell(void)
{
    return 0;
}

int Focalized_qBodyLabelAbove(const struct Focalized_QArtwork *label,
                              const struct Focalized_QArtwork *number)
{
    (void)label;
    (void)number;
    return 0;
}

void Focalized_qTitle(unsigned int tile, struct Focal_Row *out)
{
    unsigned int title_resource = 0;
    (void)FM_StockMenu_qTileRecord(tile, 0, &title_resource);
    struct Focalized_MenuItem title = {.label = title_resource};
    memset(out, 0, sizeof *out);
    Focalized_menuRowLabel(out, &title);
    struct x70_text_view view;
    const struct x70_text_resource *caption = x70_text_view(title_resource, &view);
    if (caption && caption->icon) {
        unsigned int icon = Focalized_x70ArtworkId(caption->icon);
        out->icon_role = 0;
        out->icon_glyph = icon <= FOCALIZED_ENCODING_GLYPH_LAST ? icon : 0;
        out->icon_vector = icon > FOCALIZED_ENCODING_GLYPH_LAST ? icon : 0;
    }
}

void Focalized_qRead(struct Focalized_QContent *out)
{
    memset(out, 0, sizeof *out);
    out->focused = focused_tile();
    for (unsigned int i = 0; i < 16; ++i) {
        FM_StockSetting setting;
        unsigned int key;
        if (!FM_StockMenu_qSetting(i, &setting)) continue;
        if (!FM_StockMenu_qKey(i, &key)) key = 0;
        /* overlay_draw_selection_tree's Q layout (0x019fd238) grays these
         * tiles (selection_tree_renderer.c, palette 8). */
        out->held[i] = overlay_choice_setting_available(0xad, setting) != 0;
        Focalized_qValueArtwork(setting, key, out->tiles[i]);
        if (setting == FOCALIZED_Q_ISO_SETTING && (i != out->focused || out->held[i]))
            q_iso_automatic(out->tiles[i]);
        /* overlay_draw_general_choice_value substitutes these palette-8
         * indicators for Q values held by face or alternate style. */
        const struct ov48_ui_values *ui = ov48_ui.value;
        unsigned int indicator = 0;
        if (ui && setting == FOCALIZED_Q_PHOTOMETRY_SETTING && ui->ui_disp_face_detect_mode == 1)
            indicator = 0xff0005dbu;
        else if (ui && setting == FOCALIZED_Q_ALTERNATE_STYLE_SETTING)
            indicator = ui->alternate_style == 0 ? 0xff00046cu :
                        ui->alternate_style == 8 ? 0xff000566u : 0;
        if (indicator) {
            memset(out->tiles[i], 0, sizeof out->tiles[i]);
            out->tiles[i][0].id = indicator;
            out->tiles[i][0].kind = FOCALIZED_Q_VALUE_VECTOR;
            out->tiles[i][0].fixed_ink = 1;
            out->tiles[i][0].height = ov48b_bitmap_height(indicator);
            if (x70_vectors_measure(indicator, out->tiles[i][0].height, &out->tiles[i][0].width))
                out->tiles[i][0].width = ov48b_bitmap_width(indicator);
        }
    }
    Focalized_qTitle(out->focused, &out->title);
    Focalized_qTitleShown = out->title.label;
    out->hints[0] = (struct Focal_FooterHint){FOCAL_FOOTER_GLYPH_INLINE, FOCALIZED_RESOURCE_Q_SET_HINT};
    out->hints[1] = (struct Focal_FooterHint){0};
}

/* Focus moves by stock's own grid cursor event (direct_actions.h); a move
 * stock's Q controller refuses ends the walk. */
void Focalized_qFocus(unsigned int tile)
{
    unsigned int current = focused_tile();
    if (tile >= 16) return;
    if (direct_q) {
        direct_focus = tile;
        return;
    }
    while (current / 4 != tile / 4) {
        int down = current / 4 < tile / 4;
        if (Focalized_directQMove(down ? FOCALIZED_DIRECT_DOWN : FOCALIZED_DIRECT_UP) != FOCALIZED_DIRECT_DONE)
            return;
        current = (current + (down ? 4 : 12)) % 16;
    }
    while (current % 4 != tile % 4) {
        int right = current % 4 < tile % 4;
        if (Focalized_directQMove(right ? FOCALIZED_DIRECT_RIGHT : FOCALIZED_DIRECT_LEFT) != FOCALIZED_DIRECT_DONE)
            return;
        current += right ? 1 : -1;
    }
}

/* A stock popup setting's live Q table can list a key its generated action
 * lacks: a mod gave the stock node a longer table (HIGHLIGHT and RAW
 * HIGHLIGHT in PHOTOMETRY). Stock's own Q dial applies every popup choice
 * through the setting, so Q lists and applies that key the same way. */
static int q_table_key(const struct fujimod_action *action, unsigned int key)
{
    const struct qfn_stock_action *stock = (const struct qfn_stock_action *)action;
    return action && action->ops == &qfn_stock_action_ops &&
        stock->popup_children && stock->popup_records && action_index(action, key) < 0;
}

struct q_choices {
    struct Focalized_QValues *out;
    const struct fujimod_action *action;
    unsigned int current, next_action, action_count;
};

static int q_choice(void *context, unsigned int key, unsigned int allowed)
{
    struct q_choices *choices = context;
    struct Focalized_QValues *out = choices->out;
    if (key == choices->current) {
        out->current = out->count;
    } else if (!allowed) {
        return 1;
    } else if (direct_q && !x70_stock_choice_is_extension(out->setting, key)) {
        /* The generated catalogue usually follows Q order. Re-sync by key
         * when a body skips or reorders a choice. */
        if (!choices->action) return 1;
        if (choices->next_action >= choices->action_count ||
            action_key(choices->action, choices->next_action) != key) {
            int index = action_index(choices->action, key);
            if (index >= 0) choices->next_action = (unsigned int)index;
            else if (!q_table_key(choices->action, key)) return 1;
        }
        ++choices->next_action;
    }
    out->keys[out->count++] = key;
    return out->count < FOCALIZED_Q_VALUES;
}

/* The dial's step enters the tile's option node and moves its cursor one
 * shown, available option (menu_cursor_dispatch_event, events 8 and 9).
 * The list keeps stock's current value even when stock would not step to
 * it. */
void Focalized_QValues(unsigned int tile, struct Focalized_QValues *out)
{
    struct q_choices choices = {.out = out};
    memset(out, 0, sizeof *out);
    if (tile >= 16 || FM_StockMenu_qSetting(tile, &out->setting) != 1 ||
        FM_StockMenu_qKey(tile, &choices.current) != 1) return;
    choices.action = direct_q ? q_action(out->setting) : 0;
    if (choices.action) choices.action_count = action_count(choices.action);
    out->current = FOCALIZED_Q_VALUES;
    FM_StockMenu_qVisitChoices(tile, q_choice, &choices);
    if (out->current == FOCALIZED_Q_VALUES) out->current = out->count;
}

/* Stock's own dial step on the focused tile (direct_actions.h); stock's later
 * REC messages write the settings that depend on it. */
int Focalized_qAdjust(int direction)
{
    if (!direct_q) return Focalized_directQAdjust(direction) == FOCALIZED_DIRECT_DONE;

    struct Focalized_QValues values;
    Focalized_QValues(direct_focus, &values);
    if (values.current >= values.count || values.count < 2) return 0;
    unsigned int step = direction > 0 ? 1 : values.count - 1;
    unsigned int key = values.keys[(values.current + step) % values.count];
    /* Q reads the staged key for owned settings. Preview through that same
     * transaction; applying the action directly leaves its cursor at entry. */
    unsigned int staged;
    if (x70_qfn_current(values.setting, &staged))
        return x70_qfn_apply(values.setting, key) &&
            x70_qfn_current(values.setting, &staged) && staged == key;
    /* Mod choices come from the live Q table and commit through the stock
     * setting hook. The generated action catalogue only knows stock keys. */
    const struct fujimod_action *action = q_action(values.setting);
    if (x70_stock_choice_is_extension(values.setting, key) || q_table_key(action, key)) {
        ui_apply_setting(values.setting, key);
        ui_input_swap_state(0);
        return 1;
    }
    return action && action_apply(action, key);
}
