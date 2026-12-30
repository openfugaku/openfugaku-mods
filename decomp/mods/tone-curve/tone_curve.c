/* TONE CURVE: one SHOOTING MENU row in place of HIGHLIGHT TONE and SHADOW
 * TONE (README.md). Its screen edits both stock settings: HIGHLIGHTS on the
 * left, SHADOWS on the right, each in its half of the screen with its name
 * at the top and a -2..+2 tick scale (to +4 with tone-steps) running the height. Each change previews in live view (input setting
 * and settings publication only); OK applies it through stock
 * ui_apply_setting, as the stock rows do, and BACK restores the values the
 * screen opened with. */
#include "api.h"
#include "fm_features.h"
#include "x70_menu.h"
#ifndef XPP_TARGET
#include "fm_action_declare.h"
#include "fm_menu_events.h"
#include "fm_menu_declare.h"
#include "fm_projection.h"
#include "x70_action_resources.h"
#endif
#include "x70_text.h"
#include "session_ui.h"
#include "tone_curve.h"
#include "steps.h"
#include "tone_curve_setting.generated.h"
#include "ui/record/frame_policy.h"

extern struct x70_menu_node ui_shooting_menu_node;
extern void overlay_fill_pixel_rectangle(int, int, int, int, unsigned char, int, unsigned char);
int ui_apply_record_params_after_avout(void);
void ui_input_set_rec_hight_light(int index);
void ui_input_set_rec_shadow(int index);
int ui_setting_availability(int setting, unsigned int value);
int ui_compute_function_lock_override(int setting);
int ui_menu_get_report_field_04(void);

/* Report value 0xad: the Q menu, where stock's row query skips the
 * SHOOTING MENU function lock (ui_setting_availability's tail). */
#define Q_MENU_REPORT 0xad

#define BANK 1
#define BLACK 0
#define WHITE 7
#define ACCENT 6 /* stock red, the film picker's selection marker */
#define EDGE 2
#define TEXT_BACKING 160 /* black behind each text run only */

enum { KEY_OK = 1, KEY_UP = 2, KEY_DOWN = 3, KEY_LEFT = 4, KEY_RIGHT = 5, KEY_S1 = 7, KEY_BACK = 9,
       KEY_EVF_LCD = 37, KEY_EVF_OVF = 40, KEY_EYE_SENSOR = 50 };

static const unsigned int settings[TONE_CURVE_ITEMS] = {
    TONE_CURVE_HIGHLIGHT_SETTING, TONE_CURVE_SHADOW_SETTING,
};

/* The screen's values and the ones it opened with; the walkthroughs read
 * them. */
X70_SHARED struct tone_curve_state tone_curve;

/* Stock's own availability for the HIGHLIGHT TONE / SHADOW TONE row. Stock
 * answers the row (ui_setting_availability(5, 0x1d / 0x1e)) with the inner
 * (setting, 5) query, then, in its tail, shows an available row disabled
 * while the SHOOTING MENU function lock is set, except in Q. The inner form
 * is asked here, because the row form now reaches these items' own
 * callbacks (replace_stock), and the tail is applied the same way.
 * 0 available, 2 shown disabled, 3 hidden. */
static int stock_status(unsigned int item)
{
    int status = ui_setting_availability((int)settings[item], READ(ui_shooting_menu_node.id_8));
    if (status == TONE_CURVE_AVAILABLE && ui_compute_function_lock_override(TONE_CURVE_FUNCTION_LOCK_SETTING) &&
        ui_menu_get_report_field_04() != Q_MENU_REPORT)
        status = TONE_CURVE_LOCKED;
    tone_curve.status[item] = status;
    return status;
}

static int item_available(unsigned int item)
{
    return stock_status(item) == TONE_CURVE_AVAILABLE;
}

/* Stock profile code (domain 1) -> option index (domain 3) -> value. The
 * stock option list runs +2 .. -2, so index 2 is 0 (recipes uses the same
 * mapping). */
int tone_curve_read(unsigned int item)
{
    unsigned int id = settings[item];
    int code = ui_profile_setting_read((int)id, 0, 0, 7);
    int whole = tone_curve_value_from_index(uicom_map_setting_code(id, code, 1, 3));
    return tone_steps_current ? tone_steps_current(item, whole) : whole;
}

/* ui_apply_setting takes the menu option code (domain 0). */
static void apply(unsigned int item, int value)
{
    unsigned int id = settings[item];
    unsigned int key = tone_steps_key ? tone_steps_key(item, value)
        : (unsigned int)uicom_map_setting_code(id, tone_curve_index_from_value(value), 3, 0);
    ui_apply_setting(id, key);
}

/* ---- screen ---- */

static void rect(int x0, int y0, int x1, int y1, int colour, int alpha)
{
    overlay_fill_pixel_rectangle(x0, y0, x1, y1, BANK, colour, (unsigned char)alpha);
}

/* A mark over live view, with a thin black edge so it reads over bright
 * scenes. Nothing else is tinted. */
static void mark(int x0, int y0, int x1, int y1, int colour)
{
    rect(x0 - EDGE, y0 - EDGE, x1 + EDGE, y1 + EDGE, BLACK, 255);
    rect(x0, y0, x1, y1, colour, 255);
}

/* One item: its name, value and a vertical scale with a tick per step,
 * its maximum at the top, and a marker at the value. */
static void draw_item(unsigned int item)
{
    static const char *const names[TONE_CURVE_ITEMS] = {"HIGHLIGHTS", "SHADOWS"};
    struct tone_curve_scale scale;
    int centre = tone_curve_column_centre(item), selected = (int)item == tone_curve.selected;
    int value = tone_curve.value[item], k;
    char text[6];
    if (selected) mark(centre - 140, TONE_CURVE_NAME_Y + 6, centre + 140, TONE_CURVE_NAME_Y + 48, WHITE);
    x70_text_draw(centre, TONE_CURVE_NAME_Y, names[item], selected ? BLACK : WHITE,
                  BLACK, selected ? 0 : TEXT_BACKING, X70_TEXT_CENTER);
    tone_curve_format(text, value);
    x70_text_draw(centre + 56, TONE_CURVE_VALUE_Y, text, WHITE, BLACK, TEXT_BACKING, X70_TEXT_CENTER);
    tone_curve_scale(&scale, centre, tone_steps_key ? TONE_CURVE_MAX : TONE_CURVE_STOCK_MAX);
    /* Edges first, so a tick's edge never covers the line. */
    rect(scale.x - 1 - EDGE, scale.top - EDGE, scale.x + 1 + EDGE, scale.bottom + EDGE, BLACK, 255);
    for (k = TONE_CURVE_MIN; k <= scale.max; k++) {
        int y = tone_curve_tick_y(&scale, k), half = k ? 10 : 18;
        rect(scale.x - half - EDGE, y - 1 - EDGE, scale.x + half + EDGE, y + 1 + EDGE, BLACK, 255);
    }
    rect(scale.x - 1, scale.top, scale.x + 1, scale.bottom, WHITE, 255);
    for (k = TONE_CURVE_MIN; k <= scale.max; k++) {
        int y = tone_curve_tick_y(&scale, k), half = k ? 10 : 18;
        rect(scale.x - half, y - 1, scale.x + half, y + 1, WHITE, 255);
    }
    k = tone_curve_tick_y(&scale, value);
    mark(scale.x - 26, k - 7, scale.x + 26, k + 7, selected ? ACCENT : WHITE);
}

static void draw(const struct x70_menu_item *item)
{
    unsigned int i;
    (void)item;
    tone_curve.draws += 1;
    x70_text_draw(320, TONE_CURVE_TITLE_Y, "TONE CURVE", WHITE, BLACK, TEXT_BACKING, X70_TEXT_CENTER);
    draw_item(0);
    draw_item(1);
    /* A locked item, as stock would grey its row: dimmed. */
    for (i = 0; i < TONE_CURVE_ITEMS; i++)
        if (tone_curve.locked[i]) {
            int centre = tone_curve_column_centre(i);
            rect(centre - 150, TONE_CURVE_NAME_Y, centre + 150, TONE_CURVE_SCALE_BOTTOM + 10, BLACK, 150);
        }
}

static void close_screen(void)
{
    tone_curve.open = 0;
    x70_menu_overlay_close();
#ifndef XPP_TARGET
    /* The row's text is the two values: whatever shows the row reads it
     * again, kept or restored. */
    FM_MenuChanged_emit();
#endif
}

/* Apply one item's value to the setting and its saved profile if the
 * profile holds another. */
static void commit(unsigned int item, int value)
{
    if (value == tone_curve.initial[item]) return;
    apply(item, value);
    tone_curve.applies += 1;
}

/* Preview: only the input setting the settings publication reads (the
 * stock setter ui_apply_setting calls), never the saved profile, so turning
 * the camera off with the screen open keeps the old values. */
static void preview(unsigned int item, int value)
{
    int index = tone_curve_index_from_value(value);
    if (tone_steps_preview) tone_steps_preview(item, value);
    if (item) ui_input_set_rec_shadow(index);
    else ui_input_set_rec_hight_light(index);
    tone_curve.previews += 1;
}

/* Stock's UI hold, set by a settings publication until the UI loop has
 * taken its acknowledgment. While it is set the loop still reads keys
 * (0xf87afc -> 0x103c528, so input below runs) but drops any key passed on
 * to stock, and a second publication would overwrite the first's saved UI
 * state. */
static int hold(void)
{
    return *((volatile unsigned char *)&frame_policy + TONE_CURVE_UI_HOLD_OFFSET) != 0;
}

/* A publication posted, running or awaiting its acknowledgment, or the
 * hold set for any other reason. */
static int busy(void)
{
    return hold() || session_ui_mailbox.requested != session_ui_mailbox.completed;
}

/* Live view takes the input settings from the stock settings publication,
 * which stock calls on menu return (ui_machine_28_action_5_helper_0). */
static void publish(void)
{
    unsigned int i;
    if (hold()) tone_curve.overlaps += 1;
    for (i = 0; i < TONE_CURVE_ITEMS; i++) tone_curve.published[i] = tone_curve.value[i];
    ui_apply_record_params_after_avout();
    tone_curve.publishes += 1;
}

static void request_flush(void);

enum { PENDING_NONE, PENDING_KEEP, PENDING_RESTORE };

/* OK: apply the values to the settings and profile, close the screen. */
static void keep(void)
{
    unsigned int i;
    for (i = 0; i < TONE_CURVE_ITEMS; i++)
        if (!tone_curve.locked[i]) commit(i, tone_curve.value[i]);
    tone_curve.oks += 1;
    close_screen();
}

/* BACK: the input settings back to the values the screen opened with. */
static void restore(void)
{
    unsigned int i;
    for (i = 0; i < TONE_CURVE_ITEMS; i++)
        if (tone_curve.value[i] != tone_curve.initial[i]) {
            tone_curve.value[i] = tone_curve.initial[i];
            preview(i, tone_curve.initial[i]);
        }
    tone_curve.cancels += 1;
}

/* On the UI task with the hold clear (lib/session-ui), and once more after
 * each of its publications that presses arrived during: publish the
 * previewed values if live view has others, else run an OK or BACK held
 * back while busy, if this screen is still the one shown. Not a replayed
 * key: lib/menu swallows the held key until its physical release. With no
 * key passed on, both close to shooting view; BACK publishes the restored
 * values itself, as there is no menu return to do it. */
int tone_curve_flush(unsigned int unused, unsigned int unused2)
{
    int action = tone_curve.pending;
    (void)unused; (void)unused2;
    if (tone_curve.published[0] != tone_curve.value[0] || tone_curve.published[1] != tone_curve.value[1]) {
        publish();
        if (action) request_flush();
        return 0;
    }
    tone_curve.pending = PENDING_NONE;
    if (!action || !tone_curve.open || !x70_menu_overlay_shows(&tone_curve_screen)) return 0;
    if (action == PENDING_KEEP) {
        keep();
        return 0;
    }
    restore();
    if (tone_curve.published[0] != tone_curve.value[0] || tone_curve.published[1] != tone_curve.value[1])
        publish();
    close_screen();
    return 0;
}

static void request_flush(void)
{
    session_ui_post_batch_coalesced(tone_curve_flush);
    if (session_ui_mailbox.enqueue_status) tone_curve.refused += 1;
}

/* LEFT/RIGHT choose the item, UP/DOWN change its value: previewed at once
 * and published when no publication is outstanding, so live view shows it.
 * OK applies the values and passes the press on to stock, which opens
 * SHOOTING MENU again from live view; BACK previews the values the screen
 * opened with again and returns there too, as OK, since BACK in live view
 * changes the display. While busy (stock would drop a passed-on key), OK
 * and BACK are held back and run by tone_curve_flush. */
int tone_curve_input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    unsigned int i;
    int value;
    (void)item; (void)phase;
    tone_curve.keys += 1;
    if (hold()) tone_curve.held_keys += 1;
    if (busy()) tone_curve.busy_keys += 1;
    switch (key) {
    case KEY_LEFT: case KEY_RIGHT:
        i = key == KEY_LEFT ? 0 : 1;
        if (!tone_curve.locked[i]) tone_curve.selected = (int)i;
        return 1;
    case KEY_UP: case KEY_DOWN:
        i = (unsigned int)tone_curve.selected;
        if (tone_curve.locked[i]) return 1;
        value = tone_curve_step(tone_curve.value[i], (key == KEY_UP ? 1 : -1) * (tone_steps_key ? 1 : 2),
                                tone_steps_key ? TONE_CURVE_MAX : TONE_CURVE_STOCK_MAX);
        if (value != tone_curve.value[i]) {
            tone_curve.value[i] = value;
            preview(i, value);
            request_flush();
        }
        return 1;
    case KEY_OK: case KEY_BACK:
        if (busy()) {
            tone_curve.pending = key == KEY_OK ? PENDING_KEEP : PENDING_RESTORE;
            tone_curve.deferred += 1;
            request_flush();
            return 1;
        }
        if (key == KEY_OK) {
            keep();
            return -1;
        }
        /* The input settings only: stock publishes them on its return from
         * SHOOTING MENU to live view, and a publication in this press would
         * set the hold before stock takes the MENU/OK it is passed on as. */
        restore();
        close_screen();
        return X70_MENU_KEY_TO_STOCK(KEY_OK);
    case KEY_S1:
        /* A half-press leaves for shooting with the values shown, as stock's
         * popups apply their highlighted choice (PHOTOMETRY, lib/menu
         * walkthroughs/menu_return.py). Stock takes the half-press itself.
         * While busy, OK's held-back keep runs the apply (tone_curve_flush). */
        if (busy()) {
            tone_curve.pending = PENDING_KEEP;
            tone_curve.deferred += 1;
            request_flush();
        } else keep();
        return -1;
    case KEY_EYE_SENSOR: case KEY_EVF_LCD: case KEY_EVF_OVF:
        /* Stock's display switch stays available while the screen is open:
         * a hybrid finder's eye sensor and viewfinder selector reach stock
         * (the X100T's viewfinder output is engine 0). */
        return -1;
    default:
        return 1;
    }
}

const struct x70_menu_item tone_curve_screen = {
    .label = "TONE CURVE", .draw = draw, .input = tone_curve_input,
};

/* Fill the screen's state from stock and mount it over live view, without
 * the shooting information; 0 on success. */
static int open_screen(void)
{
    unsigned int i;
    for (i = 0; i < TONE_CURVE_ITEMS; i++) {
        tone_curve.value[i] = tone_curve.initial[i] = tone_curve.published[i] = tone_curve_read(i);
        tone_curve.locked[i] = !item_available(i);
    }
    /* The row is disabled when both are locked, so one is available. */
    tone_curve.selected = tone_curve.locked[0] ? 1 : 0;
    tone_curve.pending = PENDING_NONE;
    if (x70_menu_overlay_open_flags(&tone_curve_screen, X70_MENU_OVERLAY_HIDE_INFO)) return -1;
    tone_curve.open = 1;
    return 0;
}

/* SHOOTING MENU and the Q menu roots are both setting 5 and share the row
 * keys 0x1d/0x1e, so a row's visibility also answers for the Q tile with its
 * key. Hide SHADOW TONE while SHOOTING MENU's list is drawn, including on an
 * option popup and under tab focus; the Q SHADOW TONE tile stays. */
/* SHOOTING MENU's TONE CURVE row stands for both stock rows: hidden where
 * stock hides both, disabled where neither is available. Elsewhere (the Q
 * tile on this key) it answers as stock HIGHLIGHT TONE. */
static int row_visible(int shooting_menu)
{
    int highlight = stock_status(0);
    if (!shooting_menu) return highlight != TONE_CURVE_HIDDEN;
    return highlight != TONE_CURVE_HIDDEN || stock_status(1) != TONE_CURVE_HIDDEN;
}

static int row_disabled(int shooting_menu)
{
    int highlight = stock_status(0);
    if (!shooting_menu) return highlight == TONE_CURVE_LOCKED;
    return highlight != TONE_CURVE_AVAILABLE && stock_status(1) != TONE_CURVE_AVAILABLE;
}

/* Hidden in SHOOTING MENU; elsewhere (the Q SHADOW TONE tile) it answers
 * as stock SHADOW TONE. */
static int shadow_visible(int shooting_menu)
{
    return !shooting_menu && stock_status(1) != TONE_CURVE_HIDDEN;
}

int tone_curve_row_visible(const struct x70_menu_item *item)
{
    (void)item;
    return row_visible(x70_menu_in_shooting_menu());
}

int tone_curve_row_disabled(const struct x70_menu_item *item)
{
    (void)item;
    return row_disabled(x70_menu_in_shooting_menu());
}

int tone_curve_shadow_visible(const struct x70_menu_item *item)
{
    (void)item;
    return shadow_visible(x70_menu_in_shooting_menu());
}

int tone_curve_shadow_disabled(const struct x70_menu_item *item)
{
    (void)item;
    return stock_status(1) == TONE_CURVE_LOCKED;
}

#ifdef XPP_TARGET
/* The X-Processor Pro frontend reads stock's menus directly and links no
 * menu tree, so its rows stay hand-written lib/menu records. */
static char row_value[16];
static const char *value_text(const struct x70_menu_item *item)
{
    (void)item;
    tone_curve_row_value(row_value, tone_curve_read(0), tone_curve_read(1));
    return row_value;
}

/* The row closes the menu (its key reaches stock as BACK) and opens the
 * screen over live view. */
int tone_curve_activate(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event;
    /* A disabled row does nothing, as stock's disabled rows. */
    if (tone_curve_row_disabled(item)) return 1;
    if (open_screen()) return -1;
    return X70_MENU_KEY_TO_STOCK(KEY_BACK);
}

/* Kept on HIGHLIGHT TONE's key, so a reordered SHOOTING MENU keeps its
 * position; SHADOW TONE's row is hidden. */
X70_MENU_ITEM(tone_curve_item, COMMAND) = {
    .parent = &ui_shooting_menu_node, .key = TONE_CURVE_HIGHLIGHT_KEY, .replace_stock = 1,
    .label = "TONE CURVE", .icon_resource = TONE_CURVE_HIGHLIGHT_CAPTION,
    .activate = tone_curve_activate, .value_text = value_text,
    .visible = tone_curve_row_visible, .disabled = tone_curve_row_disabled,
};
X70_MENU_ITEM(tone_curve_shadow_item, INFO) = {
    .parent = &ui_shooting_menu_node, .key = TONE_CURVE_SHADOW_KEY, .replace_stock = 1,
    .label = "SHADOW TONE", .visible = tone_curve_shadow_visible, .disabled = tone_curve_shadow_disabled,
};
#else
/* The tree lists both rows only in SHOOTING MENU, so its list answers
 * there whether or not stock's own menu is open behind it. Through their
 * projected records they answer for stock's own lists, where stock's list
 * context says which: SHOOTING MENU or the Q tile on the same key. */
static int tree_shooting_menu(void)
{
    return !FM_Projection_answering() || x70_menu_in_shooting_menu();
}

/* The declared tree asks one status per row, where lib/menu asked the two
 * callbacks above: the row is hidden, shown disabled, or shown available. */
enum FM_MenuStatus tone_curve_rowStatus(void)
{
    const int shooting_menu = tree_shooting_menu();
    if (!row_visible(shooting_menu)) return FM_MenuStatus_HIDDEN;
    return row_disabled(shooting_menu) ? FM_MenuStatus_DISABLED : FM_MenuStatus_ENABLED;
}

enum FM_MenuStatus tone_curve_shadowStatus(void)
{
    if (!shadow_visible(tree_shooting_menu())) return FM_MenuStatus_HIDDEN;
    return tone_curve_shadow_disabled(0) ? FM_MenuStatus_DISABLED : FM_MenuStatus_ENABLED;
}

/* The declared row shows both values, hidden and disabled where stock's two
 * rows are, and keeps HIGHLIGHT TONE's artwork. */
void tone_curve_rowText(struct FM_Text *out)
{
    out->resource = 0;
    tone_curve_row_value(out->utf8, tone_curve_read(0), tone_curve_read(1));
}

void tone_curve_rowIcon(struct FM_Icon *out)
{
    out->kind = FM_IconKind_ARTWORK;
    out->value = x70_action_resource_artwork(TONE_CURVE_HIGHLIGHT_CAPTION);
}

/* The screen takes the display, so the command closes the menu for it. */
void tone_curve_run(uint32_t item)
{
    (void)item;
    /* A disabled row does nothing, as stock's disabled rows. */
    if (tone_curve_rowStatus() != FM_MenuStatus_ENABLED) return;
    if (open_screen()) return;
    if (FM_Menu_close() == FM_Result_REJECTED) close_screen();
}

/* SHADOW TONE stays a row of its own: hidden in SHOOTING MENU, the Q tile on
 * its key keeps answering as stock's SHADOW TONE. It shows no text, as the
 * row it replaces did. */
void tone_curve_shadowText(struct FM_Text *out)
{
    out->resource = FM_TEXT_EMPTY;
    out->utf8[0] = 0;
}

FM_ACTION(tone_curve, .label = "TONE CURVE", .run = tone_curve_run);
FM_MENU(tone_curve,
        COMMAND(tone_curve, TEXT(tone_curve_rowText), STATUS(tone_curve_rowStatus),
                ICON(tone_curve_rowIcon)));
FM_MENU_ATTACH(tone_curve, REPLACE(highlight_tone));
FM_MENU(tone_curve_shadow,
        INFO("SHADOW TONE", tone_curve_shadowText, STATUS(tone_curve_shadowStatus)));
FM_MENU_ATTACH(tone_curve_shadow, REPLACE(shadow_tone));
#endif
FM_FEATURE("TONE CURVE");
