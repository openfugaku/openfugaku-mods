/* Bind each qualified row to a neutral setting once. The stock-settings
 * platform executes the change while the row adapter owns presentation. */
#include "fm_menu.h"
#include "../include/fm_stock_action.h"
#include "fm_stock_action_facts.h"
#include "live_port.h"
#include "x70_menu_rows.h"
#include "x70_menu_types.h"
#include "x70_stock_menu.h"

#include <string.h>

#define SHOOTING_ROOT 1

#if !FM_STOCK_LEVEL_BRIGHTNESS_SETTING
static const char *const lcd_captions[] = {"-5", "-4", "-3", "-2", "-1", "0", "+1", "+2", "+3", "+4", "+5"};
#endif

int FM_StockAction_fnOption(const struct x70_menu_row *, int, struct FM_ActionOption *);

bool FM_StockAction_usesRowOptions(const struct x70_menu_row *row)
{
    return row && row->child && row->parent == menu_tree_roots[SHOOTING_ROOT] &&
           row->kind == X70_MENU_ROW_CHOICE && x70_menu_node_setting(row->child) == FM_STOCK_SETTING_ISO;
}

enum FM_SettingId FM_StockAction_setting(const struct x70_menu_row *row)
{
    if (!row || !row->child)
        return FM_Setting_None;
    if (row->parent == (const struct x70_menu_node *)ui_qfn_fn_buttons_node &&
        row->child->children_18 && row->child->records_1c && row->key <= UINT8_MAX)
        return FM_Setting_FnAssignment;
    const unsigned int setting = x70_menu_node_setting(row->child);
#ifdef FM_STOCK_LEVEL_EVF_ROW
    if (setting == FM_STOCK_LEVEL_EVF_ROW)
        return FM_Setting_EvfBrightness;
#endif
    if (setting == FM_STOCK_SETTING_LCD_BRIGHTNESS)
        return FM_Setting_LcdBrightness;
    if (setting == FM_STOCK_SETTING_LCD_CHROMA)
        return FM_Setting_LcdColor;
    if (setting == FM_STOCK_SETTING_QUALITY && row->kind == X70_MENU_ROW_CHOICE)
        return FM_Setting_ImageQuality;
    if (row->parent == menu_tree_roots[SHOOTING_ROOT]) {
        if (setting == FM_STOCK_SETTING_FILM_SIM)
            return FM_Setting_FilmSimulation;
        if (setting == FM_STOCK_SETTING_WB)
            return FM_Setting_WhiteBalance;
    }
    return FM_Setting_None;
}

static uint32_t button_of(const struct x70_menu_row *row, enum FM_SettingId id)
{
    return id == FM_Setting_FnAssignment ? row->key + 1 : 0;
}

#if FM_STOCK_FN_BUTTON_COUNT || FM_STOCK_LEVEL_BRIGHTNESS_SETTING || FM_STOCK_QUALITY_NAME_COUNT
/* The service reference of a row the service carries. Each setting is named
 * only where the body's facts carry it, so only those settings link. */
static struct FM_SettingRef setting_ref(const struct x70_menu_row *row, enum FM_SettingId id)
{
#if FM_STOCK_FN_BUTTON_COUNT
    if (id == FM_Setting_FnAssignment)
        return (struct FM_SettingRef){.setting = FM_SETTING(FnAssignment), .instance = FM_SETTING_FUNCTION_BUTTON,
            .target = row->key + 1};
#endif
#if FM_STOCK_LEVEL_BRIGHTNESS_SETTING
#ifdef FM_STOCK_LEVEL_EVF_SETTING
    if (id == FM_Setting_EvfBrightness)
        return (struct FM_SettingRef){.setting = FM_SETTING(EvfBrightness), .instance = FM_SETTING_LIVE};
#endif
    if (id == FM_Setting_LcdBrightness)
        return (struct FM_SettingRef){.setting = FM_SETTING(LcdBrightness), .instance = FM_SETTING_LIVE};
    if (id == FM_Setting_LcdColor)
        return (struct FM_SettingRef){.setting = FM_SETTING(LcdColor), .instance = FM_SETTING_LIVE};
#endif
#if FM_STOCK_QUALITY_NAME_COUNT
    if (id == FM_Setting_ImageQuality)
        return (struct FM_SettingRef){.setting = FM_SETTING(ImageQuality), .instance = FM_SETTING_LIVE};
#endif
    (void)row;
    return (struct FM_SettingRef){0};
}
#endif

#if FM_STOCK_LEVEL_BRIGHTNESS_SETTING
static bool lcd_read(const struct x70_menu_row *row, enum FM_SettingId id,
    struct FM_StockSettings **service, struct FM_SettingRead *read)
{
    *service = FM_StockSettingsBody();
    return *service && FM_StockSettingsRead(*service, setting_ref(row, id), FM_SETTING_UI_READ, read) ==
        FM_SETTING_READ_OK;
}
static bool is_lcd(enum FM_SettingId id)
{
    return id == FM_Setting_LcdBrightness || id == FM_Setting_LcdColor || id == FM_Setting_EvfBrightness;
}
#endif

int FM_StockAction_count(const struct x70_menu_row *row, enum FM_SettingId id)
{
    if (id == FM_Setting_FnAssignment)
        return (int)x70_menu_node_option_count(row->child);
#if FM_STOCK_LEVEL_BRIGHTNESS_SETTING
    if (is_lcd(id)) {
        struct FM_StockSettings *service;
        struct FM_SettingRead read;
        return lcd_read(row, id, &service, &read) ? (int)read.choice_count : 0;
    }
    return 0;
#else
    return sizeof lcd_captions / sizeof lcd_captions[0];
#endif
}

bool FM_StockAction_option(const struct x70_menu_row *row, enum FM_SettingId id,
    int index, struct FM_ActionOption *out)
{
    if (id == FM_Setting_FnAssignment)
        return FM_StockAction_fnOption(row, index, out);
#if FM_STOCK_LEVEL_BRIGHTNESS_SETTING
    if (is_lcd(id)) {
        struct FM_StockSettings *service;
        struct FM_SettingRead read;
        struct FM_SettingChoice choice;
        if (index < 0 || !lcd_read(row, id, &service, &read) ||
            FM_StockSettingsChoice(service, setting_ref(row, id), read.revision, (size_t)index, &choice) !=
                FM_SETTING_READ_OK) return false;
        out->key = choice.key;
        out->allowed = choice.availability.allowed;
        strcpy(out->caption.utf8, choice.presentation.caption.utf8);
        return true;
    }
    return false;
#else
    if ((unsigned int)index >= sizeof lcd_captions / sizeof lcd_captions[0])
        return false;
    out->key = (uint32_t)index;
    out->allowed = true;
    strcpy(out->caption.utf8, lcd_captions[index]);
    return true;
#endif
}

uint32_t FM_StockAction_current(const struct x70_menu_row *row, enum FM_SettingId id)
{
#if FM_STOCK_FN_BUTTON_COUNT
    if (id == FM_Setting_FnAssignment) {
        struct FM_StockSettings *service = FM_StockSettingsBody();
        struct FM_SettingRead read;
        return service && FM_StockSettingsRead(service, setting_ref(row, id), FM_SETTING_UI_READ, &read) ==
            FM_SETTING_READ_OK && read.has_selected && x70_menu_node_option_shown(row->child, read.selected) >= 0 ?
            read.selected : FM_ACTION_NONE;
    }
#endif
#if FM_STOCK_LEVEL_BRIGHTNESS_SETTING
    if (is_lcd(id)) {
        struct FM_StockSettings *service;
        struct FM_SettingRead read;
        return lcd_read(row, id, &service, &read) && read.has_selected ? read.selected : FM_ACTION_NONE;
    }
#endif
#if FM_STOCK_FN_BUTTON_COUNT && FM_STOCK_LEVEL_BRIGHTNESS_SETTING
    return FM_ACTION_NONE;
#else
    uint32_t key = FM_StockSettingsExr2_current(id, button_of(row, id), x70_menu_node_setting(row->child));
    if (id == FM_Setting_FnAssignment && x70_menu_node_option_shown(row->child, key) < 0)
        return FM_ACTION_NONE;
    return key;
#endif
}

#if FM_STOCK_QUALITY_NAME_COUNT || FM_STOCK_LEVEL_BRIGHTNESS_SETTING
static FM_SettingPreview setting_session;
static const struct FM_StockSetting *preview_setting;

static bool setting_request_ok(struct FM_StockSettings *service, struct FM_SettingRequest request)
{
    struct FM_SettingOutcome outcome;
    return request.admission == FM_SETTING_ACCEPTED &&
        FM_StockSettingsOutcome(service, request.token, &outcome) && outcome.completion == FM_SETTING_COMMITTED;
}

static bool setting_change(struct FM_SettingRef ref, uint32_t key, bool commit)
{
    struct FM_StockSettings *service = FM_StockSettingsBody();
    struct FM_SettingRead read;
    struct FM_SettingRequest request;
    if (!service) return false;
    if (setting_session && preview_setting != ref.setting) return false;
    if (!commit && key == FM_ACTION_NONE) {
        if (!setting_session) return true;
        request = FM_StockSettingsCancelPreview(service, setting_session);
        if (request.admission == FM_SETTING_REFUSED && request.reason == FM_SETTING_BUSY) {
            if (!FM_StockSettingsExr2_deferCancel(service, setting_session, &FM_StockAction_livePort)) return false;
            setting_session = 0;
            return true;
        }
        if (request.admission == FM_SETTING_ACCEPTED) setting_session = 0;
        return setting_request_ok(service, request);
    }
    if (FM_StockSettingsRead(service, ref, FM_SETTING_UI_READ, &read) != FM_SETTING_READ_OK) return false;
    struct FM_SettingSelection selection = {key, read.revision};
    if (commit) {
        request = setting_session ? FM_StockSettingsCommitPreview(service, setting_session, selection) :
            FM_StockSettingsApply(service, ref, selection);
        if (request.admission == FM_SETTING_ACCEPTED) setting_session = 0;
        return setting_request_ok(service, request);
    }
    bool opened = false;
    if (!setting_session) {
        request = FM_StockSettingsBeginPreview(service, ref, &setting_session);
        if (!setting_request_ok(service, request)) return false;
        preview_setting = ref.setting;
        opened = true;
    }
    request = FM_StockSettingsPreview(service, setting_session, selection);
    if (opened && request.admission != FM_SETTING_ACCEPTED) {
        struct FM_SettingRequest canceled = FM_StockSettingsCancelPreview(service, setting_session);
        if (canceled.admission == FM_SETTING_ACCEPTED) setting_session = 0;
    }
    return setting_request_ok(service, request);
}
#endif

static struct FM_StockSettingsExr2Picker picker_at(const struct x70_menu_row *row)
{
    return (struct FM_StockSettingsExr2Picker){.setting = x70_menu_node_setting(row->child),
        .node = row->node ? row->node : row->child, .choice = row->choice};
}

bool FM_StockAction_change(const struct x70_menu_row *row, enum FM_SettingId id, uint32_t key, bool commit)
{
#if FM_STOCK_FN_BUTTON_COUNT
    if (id == FM_Setting_FnAssignment) {
        struct FM_StockSettings *service = FM_StockSettingsBody();
        struct FM_SettingRead read;
        struct FM_SettingOutcome outcome;
        struct FM_SettingRef ref = setting_ref(row, id);
        if (!commit || key == FM_ACTION_NONE || x70_menu_node_option_shown(row->child, key) < 0 || !service ||
            FM_StockSettingsRead(service, ref, FM_SETTING_UI_READ, &read) != FM_SETTING_READ_OK) return false;
        struct FM_SettingRequest request = FM_StockSettingsApply(service, ref,
            (struct FM_SettingSelection){key, read.revision});
        return request.admission == FM_SETTING_ACCEPTED &&
            FM_StockSettingsOutcome(service, request.token, &outcome) && outcome.completion == FM_SETTING_COMMITTED;
    }
#endif
#if FM_STOCK_QUALITY_NAME_COUNT
    if (id == FM_Setting_ImageQuality) {
        if ((commit || key != FM_ACTION_NONE) &&
            !FM_StockSettingsExr2_actionReady(x70_menu_node_setting(row->child))) return false;
        return setting_change(setting_ref(row, id), key, commit);
    }
#endif
#if FM_STOCK_LEVEL_BRIGHTNESS_SETTING
    if (is_lcd(id)) {
        if ((commit || key != FM_ACTION_NONE) &&
            !FM_StockSettingsExr2_actionReady(x70_menu_node_setting(row->child))) return false;
        return setting_change(setting_ref(row, id), key, commit);
    }
#endif
    if (id == FM_Setting_FnAssignment && (key == FM_ACTION_NONE ||
        x70_menu_node_option_shown(row->child, key) < 0))
        return false;
    const struct FM_StockSettingsExr2Picker picker = picker_at(row);
    return FM_StockSettingsExr2_change(id, button_of(row, id), &picker, &FM_StockAction_livePort, key, commit);
}

bool FM_StockAction_busy(const struct x70_menu_row *row, enum FM_SettingId id)
{
    if (id != FM_Setting_FilmSimulation && id != FM_Setting_WhiteBalance)
        return false;
    const struct FM_StockSettingsExr2Picker picker = picker_at(row);
    return FM_StockSettingsExr2_liveBusy(&picker);
}
