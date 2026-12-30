#include <string.h>
#include "fm_action_declare.h"
#include "fm_custom_setting.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_menu_declare.h"
#include "runtime.h"
#if FM_D_RANGE_PRIORITY_DR_PAGE
#include "fm_stock_settings.h"
#endif

struct priority_state d_range_priority;
int d_range_priority_status;

static struct priority_stock stock = {FM_ToneRange_read, FM_ToneRange_apply, FM_ToneRange_available, 0};

/* The display and the development follow the mode, and a row the priority
 * holds shows its icon in place of its value. */
static void present(void)
{
    static bool reason;
    struct FM_Action action;
    FM_ToneRange_present(d_range_priority.mode != PRIORITY_OFF, d_range_priority.mode == PRIORITY_STRONG);
    if (reason || !d_range_priority.mode) return;
    if (FM_Action_get(FM_Action_find("d_range_priority"), &action) != FM_Result_DONE) return;
    reason = true;
    if (action.icon.kind == FM_IconKind_ARTWORK) FM_ToneRange_setReason(action.icon.value);
}

void d_range_priority_refresh(void)
{
    if (FM_FEATURE_HIDDEN() || !FM_ToneRange_begin()) return;
    stock.soft_tone = FM_ToneRange_softestTone();
    priority_enforce(&d_range_priority, &stock);
    FM_ToneRange_end();
}
static int change(int mode, int enforce)
{
    int changed;
    if (!FM_ToneRange_begin()) return 0;
    stock.soft_tone = FM_ToneRange_softestTone();
    changed = priority_select(&d_range_priority, &stock, mode);
    if (enforce) priority_enforce(&d_range_priority, &stock);
    FM_ToneRange_end();
    present();
    return changed;
}
/* The mode a hidden feature released, selected again when it is shown. */
static int hidden_mode;
void d_range_priority_select_loaded(int mode)
{
    if (FM_FEATURE_HIDDEN()) hidden_mode = mode;
    else (void)change(mode, 1);
}
/* The first load on a boot sets the mode without choosing it. */
void d_range_priority_restore(void)
{
    d_range_priority_refresh();
    if (!FM_FEATURE_HIDDEN()) present();
}

static int holds(void) { return !FM_FEATURE_HIDDEN() && d_range_priority.mode != PRIORITY_OFF; }
static const struct FM_ToneRangeOwner owner = {
    .holds = holds, .moved = d_range_priority_refresh,
    /* SHOOTING MENU's DYNAMIC RANGE row is the page that also holds D RANGE
     * PRIORITY: the page's DYNAMIC RANGE row locks instead. */
    .open_row = FM_D_RANGE_PRIORITY_DR_PAGE,
};

static const char *const names[] = {"OFF", "AUTO", "WEAK", "STRONG"};
static const char *const option_names[] = {"off", "auto", "weak", "strong"};
/* D RANGE PRIORITY lists OPTIONS while the camera runs, because the settings
 * decide which levels are available now. */
#define D_RANGE_PRIORITY_CHOICES 4
_Static_assert(PRIORITY_COUNT == D_RANGE_PRIORITY_CHOICES, "one option per level");
static int allowed(int index)
{
    return x70_settings_loaded(&d_range_priority_settings) && priority_allowed(&stock, index);
}
static void option_text(struct FM_Text *out, const char *text)
{
    unsigned int index = 0;
    while (text[index] && index + 1 < sizeof out->utf8) {
        out->utf8[index] = text[index];
        ++index;
    }
    out->utf8[index] = 0;
    out->resource = 0;
}
static int action_count(uint32_t item) { (void)item; return PRIORITY_COUNT; }
static void action_option(uint32_t item, int index, struct FM_ActionOption *out)
{
    (void)item;
    out->key = (uint32_t)index;
    out->allowed = allowed(index);
    option_text(&out->caption, names[index]);
}
/* A choice runs where stock's settings can be applied (FM_ToneRange_commit). */
static volatile int posted_mode = -1;
static void apply_posted_mode(void)
{
    int mode = posted_mode;
    posted_mode = -1;
    if (mode < 0) return;
    if (change(mode, 0)) FM_NativeSettingsRequestSave(&d_range_priority_settings, 0);
}
static int action_read(uint32_t item)
{
    (void)item;
    return posted_mode >= 0 ? posted_mode : d_range_priority.mode;
}
static enum FM_Result action_write(uint32_t item, int value)
{
    (void)item;
    if (value < 0 || value >= PRIORITY_COUNT || !allowed(value)) return FM_Result_REJECTED;
    posted_mode = value;
    FM_ToneRange_commit(apply_posted_mode);
    return FM_Result_DONE;
}
FM_ACTION(d_range_priority, .label = "D RANGE PRIORITY", .read = action_read, .write = action_write,
          .count = action_count, .option = action_option,
          .option_limit = D_RANGE_PRIORITY_CHOICES, .option_names = option_names);
FM_MENU(d_range_priority, VALUE(d_range_priority));
#if FM_D_RANGE_PRIORITY_DR_PAGE
/* DYNAMIC RANGE as a page holding stock DYNAMIC RANGE and D RANGE PRIORITY,
 * one SHOOTING MENU row for both. The declared page takes the stock row's
 * place, so stock's own menu draws it there as well as the tree does. The
 * page's DYNAMIC RANGE row is the stock setting itself (lib/stock-settings),
 * locked while a priority is on; the page row stays open for D RANGE
 * PRIORITY. Both rows are declared: a hand-written record on the page made
 * the tree list it through stock's page, which Focal drew with no label or
 * icon. */
#define STOCK_RANGE_CHOICES 16
static struct FM_SettingRef stock_range(void)
{
    return (struct FM_SettingRef){.setting = FM_SETTING(DynamicRange), .instance = FM_SETTING_LIVE};
}
static bool stock_state(struct FM_SettingRead *out)
{
    return FM_StockSettingsRead(FM_StockSettingsBody(), stock_range(), FM_SETTING_UI_READ, out) == FM_SETTING_READ_OK;
}
static bool stock_choice(const struct FM_SettingRead *state, int index, struct FM_SettingChoice *out)
{
    return FM_StockSettingsChoice(FM_StockSettingsBody(), stock_range(), state->revision, (size_t)index, out) ==
        FM_SETTING_READ_OK;
}
static void choice_text(struct FM_Text *out, const struct FM_SettingChoice *choice)
{
    option_text(out, choice->presentation.caption.utf8);
    out->resource = choice->presentation.caption.resource;
}
/* Stock's own value, read where the row is drawn. */
void d_range_priority_stockText(struct FM_Text *out)
{
    struct FM_SettingRead state;
    struct FM_SettingChoice choice;
    int i;
    option_text(out, "");
    if (!stock_state(&state) || !state.has_selected) return;
    for (i = 0; i < (int)state.choice_count; ++i)
        if (stock_choice(&state, i, &choice) && choice.key == state.selected) {
            choice_text(out, &choice);
            return;
        }
}
/* The page row is hidden only when stock hides its DYNAMIC RANGE row: it stays
 * open while a priority is on, because D RANGE PRIORITY is on it. */
enum FM_MenuStatus d_range_priority_pageStatus(void)
{
    struct FM_SettingRead state;
    return stock_state(&state) && state.availability.shown ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}
/* The page's DYNAMIC RANGE row is greyed while stock locks it. */
enum FM_MenuStatus d_range_priority_stockStatus(void)
{
    struct FM_SettingRead state;
    if (!stock_state(&state) || !state.availability.shown) return FM_MenuStatus_HIDDEN;
    return state.availability.allowed ? FM_MenuStatus_ENABLED : FM_MenuStatus_DISABLED;
}
/* Both rows keep stock's artwork for its DYNAMIC RANGE row. */
void d_range_priority_stockIcon(struct FM_Icon *out)
{
    out->kind = FM_IconKind_ARTWORK;
    out->value = FM_ToneRange_rowArtwork();
}
static int stock_count(uint32_t item)
{
    struct FM_SettingRead state;
    (void)item;
    return stock_state(&state) ? (int)state.choice_count : 0;
}
static void stock_option(uint32_t item, int index, struct FM_ActionOption *out)
{
    struct FM_SettingRead state;
    struct FM_SettingChoice choice;
    (void)item;
    if (!stock_state(&state) || !stock_choice(&state, index, &choice)) return;
    out->key = choice.key;
    out->allowed = choice.availability.allowed;
    choice_text(&out->caption, &choice);
    if (choice.presentation.menu_artwork) {
        out->artwork.kind = FM_IconKind_ARTWORK;
        out->artwork.value = choice.presentation.menu_artwork;
    }
}
static int stock_read(uint32_t item)
{
    struct FM_SettingRead state;
    (void)item;
    return stock_state(&state) && state.has_selected ? (int)state.selected : -1;
}
static enum FM_Result stock_write(uint32_t item, int value)
{
    struct FM_SettingRead state;
    struct FM_SettingRequest request;
    (void)item;
    if (value < 0 || !stock_state(&state)) return FM_Result_REJECTED;
    request = FM_StockSettingsApply(FM_StockSettingsBody(), stock_range(),
                                    (struct FM_SettingSelection){(uint32_t)value, state.revision});
    return request.admission == FM_SETTING_ACCEPTED ? FM_Result_DONE : FM_Result_REJECTED;
}
FM_ACTION(dynamic_range_stock, .label = "DYNAMIC RANGE", .read = stock_read, .write = stock_write,
          .count = stock_count, .option = stock_option, .option_limit = STOCK_RANGE_CHOICES);
FM_MENU(dynamic_range_page,
        PAGE("DYNAMIC RANGE", TEXT(d_range_priority_stockText),
             STATUS(d_range_priority_pageStatus), ICON(d_range_priority_stockIcon),
             VALUE(dynamic_range_stock, TEXT(d_range_priority_stockText),
                   STATUS(d_range_priority_stockStatus), ICON(d_range_priority_stockIcon))));
FM_MENU_ATTACH(dynamic_range_page, REPLACE(shooting.dynamic_range));
/* ORDER 2 is the row's old key on the page. */
FM_MENU_ATTACH(d_range_priority, IN(dynamic_range_page), ORDER(2));
#else
FM_MENU_ATTACH(d_range_priority, AFTER(shooting.dynamic_range));
#endif

/* The stock keys the priority holds and OFF returns to, for a recipe that
 * captures the values underneath: -1 while it holds none of them. */
int FM_DRangePriority_recipeHeldKey(unsigned int stock_setting)
{
    unsigned int setting = FM_ToneRange_named(stock_setting);
    if (d_range_priority.mode == PRIORITY_OFF || setting >= FM_TONE_RANGE_COUNT) return -1;
    return d_range_priority.saved[setting];
}
/* Tone Steps must compare its loaded fractions with the saved priority
 * baseline, even if its own section is decoded first. */
int FM_DRangePriority_toneRestoreReady(void)
{
    return d_range_priority_status || (!d_range_priority_restore_pending &&
        x70_settings_load_status(&d_range_priority_settings) != 0);
}

/* D RANGE PRIORITY as a custom setting (lib/custom-settings). While on, it
 * holds DYNAMIC RANGE, HIGHLIGHT TONE and SHADOW TONE, so a recall first
 * turns it off (release), sets its own stock values, then selects the
 * recalled priority, which takes those values as the ones OFF returns to. */
static int custom_current(int *values)
{
    int mode = d_range_priority.mode;
    if (mode < 0 || mode >= PRIORITY_COUNT) return 0;
    values[0] = mode;
    return 1;
}
static void custom_release(void) { (void)change(PRIORITY_OFF, 0); }
static void custom_apply(const int *values, int persist)
{
    (void)change(values[0], 0);
    if (persist) FM_NativeSettingsRequestSave(&d_range_priority_settings, 0);
    else FM_NativeSettingsPublish(&d_range_priority_settings);
}
/* A preview's restore: the mode and the three stock values OFF returns to,
 * even when the preview itself selects a priority. With the priority off
 * those are the live stock values. One byte each. */
enum { SNAPSHOT_KEY_UNAVAILABLE = 255 };
static unsigned int custom_snapshot(void)
{
    unsigned int state = (unsigned int)d_range_priority.mode & 255u, i;
    for (i = 0; i < FM_TONE_RANGE_COUNT; ++i) {
        unsigned int key = (unsigned int)(d_range_priority.mode ? d_range_priority.saved[i] : FM_ToneRange_read(i));
        state |= (key >= SNAPSHOT_KEY_UNAVAILABLE ? SNAPSHOT_KEY_UNAVAILABLE : key) << (8 * (i + 1));
    }
    return state;
}
static void custom_restore(unsigned int state)
{
    unsigned int i;
    if (!FM_ToneRange_begin()) return;
    d_range_priority.mode = (int)(state & 255u);
    for (i = 0; i < FM_TONE_RANGE_COUNT; ++i) {
        int key = (int)(state >> (8 * (i + 1)) & 255u);
        if (key == SNAPSHOT_KEY_UNAVAILABLE) continue;
        d_range_priority.saved[i] = key;
        if ((!d_range_priority.mode || FM_FEATURE_HIDDEN()) && FM_ToneRange_read(i) != key) FM_ToneRange_apply(i, key);
    }
    stock.soft_tone = FM_ToneRange_softestTone();
    if (!FM_FEATURE_HIDDEN()) priority_enforce(&d_range_priority, &stock);
    FM_ToneRange_end();
    present();
    FM_NativeSettingsPublish(&d_range_priority_settings);
}
/* The record the build wrote for the row. */
extern const struct x70_menu_item d_range_priority_item;
static const struct FM_CustomValue custom_values[] = {
    {"D RANGE PRIORITY", "D RANGE PRIORITY", names, &d_range_priority_item, "d_range_priority"},
};
FM_CUSTOM_SETTING(d_range_priority) = {
    .values = custom_values, .current = custom_current, .apply = custom_apply, .release = custom_release,
    .snapshot = custom_snapshot, .restore = custom_restore,
};
static void start(void)
{
    d_range_priority_status = FM_ToneRange_own(&owner) ? d_range_priority_storage_start() : -1;
}
FM_ON(FM_BootScreenOn, start);
/* Hidden: stock DYNAMIC RANGE, HIGHLIGHT TONE and SHADOW TONE get their saved
 * values back and nothing holds them. Shown: the mode is selected again. */
static void features_changed_on_ui(void)
{
    if (FM_FEATURE_HIDDEN()) {
        if (d_range_priority.mode) {
            hidden_mode = d_range_priority.mode;
            custom_release();
        }
    } else if (hidden_mode) {
        int mode = hidden_mode;
        hidden_mode = 0;
        (void)change(mode, 0);
    } else d_range_priority_restore();
}
static void features_changed(void) { (void)FM_ToneRange_post(features_changed_on_ui); }
FM_ON(FM_FeaturesChanged, features_changed);
FM_FEATURE("D RANGE PRIORITY");
