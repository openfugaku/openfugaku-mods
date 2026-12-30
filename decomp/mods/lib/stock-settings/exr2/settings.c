/* EXR II stock settings: the stock-settings service's platform part.
 *
 * Which settings exist and their stock setting numbers are the body's
 * generated facts (fm_stock_action_facts.h), constants when the image is
 * built: a setting the body lacks is 0, and the compiler drops its code.
 * Stock is called directly; host checks link stand-ins of the same names. */
#include "provider.h"
#include "fm_stock_settings_exr2.h"
#include "fm_stock_action_facts.h"
#include "../include/fm_stock_settings_ready.h"

#include <string.h>

/* Host fixtures name only the facts their check uses; the rest are absent. */
#ifndef FM_STOCK_LEVEL_BRIGHTNESS_SETTING
#define FM_STOCK_LEVEL_BRIGHTNESS_SETTING 0u
#endif
#ifndef FM_STOCK_LEVEL_COLOR_SETTING
#define FM_STOCK_LEVEL_COLOR_SETTING 0u
#endif
#ifndef FM_STOCK_QUALITY_NAME_COUNT
#define FM_STOCK_QUALITY_NAME_COUNT 0u
#endif
#ifndef FM_STOCK_TELE_SETTING
#define FM_STOCK_TELE_SETTING 0u
#endif
#ifndef FM_STOCK_FN_BUTTON_COUNT
#define FM_STOCK_FN_BUTTON_COUNT 0u
#endif
#ifndef FM_STOCK_WB_COUNT
#define FM_STOCK_WB_COUNT 0u
#endif
#ifndef FM_STOCK_PHOTOMETRY_SETTING
#define FM_STOCK_PHOTOMETRY_SETTING 0u
#endif
#ifndef FM_STOCK_GUIDE_SETTING
#define FM_STOCK_GUIDE_SETTING 0u
#endif
#ifndef FM_STOCK_ADVANCED_SETTING
#define FM_STOCK_ADVANCED_SETTING 0u
#endif
#ifndef FM_STOCK_BRACKET_SETTING
#define FM_STOCK_BRACKET_SETTING 0u
#endif
#ifndef FM_STOCK_DRIVE_CHOICE_COUNT
#define FM_STOCK_DRIVE_CHOICE_COUNT 0u
#endif
#ifndef FM_STOCK_PIXEL_SETTING
#define FM_STOCK_PIXEL_SETTING 0u
#endif
#ifndef FM_STOCK_ASPECT_SETTING
#define FM_STOCK_ASPECT_SETTING 0u
#endif
#ifndef FM_STOCK_SIZE_KEYS
#define FM_STOCK_SIZE_KEYS {1u, 5u, 9u}
#endif
#ifndef FM_STOCK_ASPECT_KEYS
#define FM_STOCK_ASPECT_KEYS {1u, 2u, 3u}
#endif
#ifndef FM_STOCK_CHOICE_TABLE_COUNT
#define FM_STOCK_CHOICE_TABLE_COUNT 0u
#endif
#ifndef FM_STOCK_SETTING_DATETIME_SET
#define FM_STOCK_SETTING_DATETIME_SET 0u
#endif
#ifndef FM_STOCK_SETTING_DATE_FORMAT
#define FM_STOCK_SETTING_DATE_FORMAT 0u
#endif
#ifndef FM_STOCK_SETTING_WORLDSELECT
#define FM_STOCK_SETTING_WORLDSELECT 0u
#endif
#ifndef FM_STOCK_SETTING_WORLDSIGN
#define FM_STOCK_SETTING_WORLDSIGN 0u
#endif
#ifndef FM_STOCK_SETTING_WORLDHOUR
#define FM_STOCK_SETTING_WORLDHOUR 0u
#endif
#ifndef FM_STOCK_SETTING_WORLDMINUTES
#define FM_STOCK_SETTING_WORLDMINUTES 0u
#endif
#ifndef FM_STOCK_SETTING_INTERVAL_HOUR
#define FM_STOCK_SETTING_INTERVAL_HOUR 0u
#endif
#ifndef FM_STOCK_SETTING_INTERVAL_MINUTE
#define FM_STOCK_SETTING_INTERVAL_MINUTE 0u
#endif
#ifndef FM_STOCK_SETTING_INTERVAL_SECOND
#define FM_STOCK_SETTING_INTERVAL_SECOND 0u
#endif
#ifndef FM_STOCK_SETTING_INTERVAL_STATUS
#define FM_STOCK_SETTING_INTERVAL_STATUS 0u
#endif
#ifndef FM_STOCK_SETTING_INTERVAL_START_HOUR
#define FM_STOCK_SETTING_INTERVAL_START_HOUR 0u
#endif
#ifndef FM_STOCK_SETTING_INTERVAL_START_MINUTE
#define FM_STOCK_SETTING_INTERVAL_START_MINUTE 0u
#endif
#ifndef FM_STOCK_SETTING_INTERVAL_COUNT
#define FM_STOCK_SETTING_INTERVAL_COUNT 0u
#endif
#ifndef FM_STOCK_SETTING_CROSSKEY_SET
#define FM_STOCK_SETTING_CROSSKEY_SET 0u
#endif

#if defined(FM_STOCK_SETTING_HIGHLIGHT) && defined(FM_STOCK_SETTING_SHADOW) && defined(FM_STOCK_SETTING_STILLCOLOR)
#define TONES 1
static const unsigned int tones[3] = {FM_STOCK_SETTING_HIGHLIGHT, FM_STOCK_SETTING_SHADOW, FM_STOCK_SETTING_STILLCOLOR};
#else
#define TONES 0
static const unsigned int tones[3] = {0};
#endif
#ifdef FM_STOCK_SETTING_INTERVAL_TIMES
#define INTERVAL_COUNT_SETTING FM_STOCK_SETTING_INTERVAL_TIMES
#else
#define INTERVAL_COUNT_SETTING 0u
#endif

#define LCD_BRIGHTNESS FM_STOCK_LEVEL_BRIGHTNESS_SETTING
#define LCD_COLOR FM_STOCK_LEVEL_COLOR_SETTING
#define LCD_WRITES (FM_STOCK_LEVEL_BRIGHTNESS_SETTING != 0)
#define TELE FM_STOCK_TELE_SETTING
#define FN_BUTTONS FM_STOCK_FN_BUTTON_COUNT
#define PHOTOMETRY FM_STOCK_PHOTOMETRY_SETTING
#define GUIDE FM_STOCK_GUIDE_SETTING
#define ADVANCED FM_STOCK_ADVANCED_SETTING
#define BRACKET FM_STOCK_BRACKET_SETTING
#define DRIVE (FM_STOCK_DRIVE_CHOICE_COUNT != 0)
#define SIZE_SETTING FM_STOCK_PIXEL_SETTING
#define ASPECT_SETTING FM_STOCK_ASPECT_SETTING
#if FM_STOCK_QUALITY_NAME_COUNT
#define QUALITY FM_STOCK_SETTING_QUALITY
#define QUALITY_COUNT FM_STOCK_QUALITY_NAME_COUNT
#define QUALITY_CAPTION_FIRST FM_STOCK_QUALITY_CAPTION_FIRST
#else
#define QUALITY 0u
#define QUALITY_COUNT 0u
#define QUALITY_CAPTION_FIRST 0u
#endif
/* WHITE BALANCE carries the picture settings stock keeps in the same profile. */
#if FM_STOCK_WB_COUNT
#define WB FM_STOCK_SETTING_WB
#define WB_COUNT FM_STOCK_WB_COUNT
#define KELVIN FM_STOCK_SETTING_WB_KELVIN
#define SHIFT_RED FM_STOCK_SETTING_WB_TUNING_R
#define SHIFT_BLUE FM_STOCK_SETTING_WB_TUNING_B
#define SHARPNESS FM_STOCK_SETTING_SHARPNESS
#define NR FM_STOCK_SETTING_NR
#define ISO_PICKER FM_STOCK_SETTING_ISO
static const unsigned int dr_banks[2] = {FM_STOCK_SETTING_DRANGE, FM_STOCK_SETTING_DRANGE_MULTI_EXPO};
static const unsigned int iso_banks[3] = {FM_STOCK_SETTING_ISO_PSAM, FM_STOCK_SETTING_ISO_MULTI_EXPO,
    FM_STOCK_SETTING_ISO_PANORAMA};
static const unsigned short iso_auto_fields[3][3][3] = {FM_STOCK_ISOAUTO_BASE_FIELDS,
    FM_STOCK_ISOAUTO_MAX_FIELDS, FM_STOCK_ISOAUTO_LOWSPD_SHUT_FIELDS};
#else
#define WB 0u
#define WB_COUNT 0u
#define KELVIN 0u
#define SHIFT_RED 0u
#define SHIFT_BLUE 0u
#define SHARPNESS 0u
#define NR 0u
#define ISO_PICKER 0u
static const unsigned int dr_banks[2] = {0}, iso_banks[3] = {0};
static const unsigned short iso_auto_fields[3][3][3] = {{{0}}};
#endif
#define BANKED (WB_COUNT != 0)

/* Distinct settings answer distinct references. */
#define DISTINCT(a, b) _Static_assert(!(a) || (a) != (b), #a " and " #b " name one stock setting")
DISTINCT(LCD_COLOR, LCD_BRIGHTNESS);
DISTINCT(QUALITY, LCD_BRIGHTNESS); DISTINCT(QUALITY, LCD_COLOR);
DISTINCT(TELE, LCD_BRIGHTNESS); DISTINCT(TELE, LCD_COLOR); DISTINCT(TELE, QUALITY);
DISTINCT(WB, LCD_BRIGHTNESS); DISTINCT(WB, LCD_COLOR); DISTINCT(WB, QUALITY); DISTINCT(WB, TELE);
DISTINCT(KELVIN, WB); DISTINCT(SHIFT_RED, SHIFT_BLUE); DISTINCT(SHIFT_RED, WB); DISTINCT(SHIFT_BLUE, WB);
DISTINCT(SHARPNESS, NR); DISTINCT(SHARPNESS, WB); DISTINCT(NR, WB);
DISTINCT(PHOTOMETRY, WB); DISTINCT(PHOTOMETRY, QUALITY); DISTINCT(PHOTOMETRY, TELE);
DISTINCT(GUIDE, ADVANCED); DISTINCT(GUIDE, BRACKET); DISTINCT(ADVANCED, BRACKET);
_Static_assert(!WB_COUNT || WB_COUNT == 11, "stock WHITE BALANCE has 11 choices");
_Static_assert(FN_BUTTONS <= 32, "Fn buttons are a 32-bit set");

enum { LCD_COUNT = 11, LCD_NEUTRAL = 5, STOCK_UNAVAILABLE = 0x7ffffffeu };
enum { INTERVAL_UNLIMITED = 0xffff, INTERVAL_STOCK_MAX = 999, INTERVAL_CHOICE_COUNT = 1000 };

/* ---- Stock calls. A group a body lacks has stand-ins its code never reaches. ---- */

extern int ui_setting_availability(unsigned int setting, unsigned int key);
extern void ui_apply_setting(unsigned int setting, unsigned int key);
extern unsigned int ui_setting_current_value(unsigned int setting);
extern int ui_setting_get_current_profile_value(int setting, int image);
extern int ui_setting_get_current_profile_value_forward(int setting, int image);
extern void ui_setting_set_current_profile_value(int setting, int value, int image);
extern void ui_setting_set_current_profile_value_forward(int setting, int value, int image);
extern int uicom_map_setting_code(unsigned int setting, int value, int from, int to);

#ifdef FM_STOCK_SETTINGS_TASK_TEST
extern unsigned int FM_StockSettingsTest_status(void);
extern unsigned int dispatch_current_task(void);
extern unsigned char interface_core_index(void);
static unsigned int read_status(void) { return FM_StockSettingsTest_status(); }
static unsigned int current_task(void) { return dispatch_current_task(); }
static unsigned int current_core(void) { return interface_core_index(); }
#else
static unsigned int read_status(void)
{
    unsigned int status;
    __asm__ volatile("mrs %0, cpsr" : "=r" (status));
    return status;
}
static unsigned int current_task(void)
{
    return ((unsigned int (*)(void))(uintptr_t)FM_STOCK_UI_CURRENT_TASK_ADDRESS)();
}
static unsigned int current_core(void)
{
    return ((unsigned char (*)(void))(uintptr_t)FM_STOCK_UI_CORE_INDEX_ADDRESS)();
}
#endif

/* Stock's UI task, in supervisor mode with interrupts on. */
static bool on_ui_task(void)
{
    unsigned int status = read_status();
    return FM_STOCK_UI_TASK_NUMBER && FM_STOCK_UI_CURRENT_TASK_ADDRESS && FM_STOCK_UI_CORE_INDEX_ADDRESS &&
        current_core() == 0 && current_task() == FM_STOCK_UI_TASK_NUMBER &&
        (status & 0x1fu) == 0x13u && !(status & 0x80u);
}

/* Stock's availability entry, a checked target symbol. On a body whose menu
 * frontend installs the mod row gate, the call lands in that gate; the guard in
 * lib/resources settings.c answers a row's query for its own stock key from
 * stock past the gate instead of dispatching the row again. */
#if FM_STOCK_TELE_SETTING
extern int ui_apply_record_params_after_avout(void);
extern int ui_super_resolution_zoom_is_available(void);
#endif
static int stock_availability(unsigned int setting, uint32_t key)
{
#if FM_STOCK_TELE_SETTING
    if (setting == TELE && !ui_super_resolution_zoom_is_available()) return 2;
    if (setting == TELE && key < 3) {
        int native_key = uicom_map_setting_code(setting, (int)key, 3, 0);
        if (native_key < 0 || (unsigned int)native_key == STOCK_UNAVAILABLE) return 2;
        key = (uint32_t)native_key;
    }
#endif
    return ui_setting_availability(setting, key);
}

static uint32_t current_value(unsigned int setting) { return ui_setting_current_value(setting); }
static bool apply_value(unsigned int setting, uint32_t key) { ui_apply_setting(setting, key); return true; }

/* A profile value in the setting's menu keys, and its restore without the
 * apply's side effects. */
static uint32_t profile_current(unsigned int setting)
{
    return (uint32_t)uicom_map_setting_code(setting, ui_setting_get_current_profile_value((int)setting, 0), 1, 0);
}
static bool profile_restore(unsigned int setting, uint32_t key)
{
    int value = uicom_map_setting_code(setting, (int)key, 0, 1);
    if (value < 0 || (unsigned int)value == STOCK_UNAVAILABLE) return false;
    ui_setting_set_current_profile_value((int)setting, value, 0);
    return true;
}

static uint32_t interval_count_current(unsigned int setting)
{ return (uint32_t)ui_setting_get_current_profile_value((int)setting, 0) & 0xffff; }
static bool interval_count_restore(unsigned int setting, uint32_t key)
{ ui_setting_set_current_profile_value((int)setting, (int)key, 0); return true; }

static uint32_t advanced_current(unsigned int setting)
{ return (uint32_t)ui_setting_get_current_profile_value((int)setting, 0); }

static uint32_t bracket_current(void)
{
#if FM_STOCK_BRACKET_SETTING
    return ui_setting_current_value(FM_STOCK_DRIVE_SETTING) == 6 ? 0 : FM_STOCK_SETTINGS_EXR2_NO_KEY;
#else
    return FM_STOCK_SETTINGS_EXR2_NO_KEY;
#endif
}

#if FM_STOCK_TELE_SETTING
static uint32_t tele_current(void)
{
    return (uint32_t)uicom_map_setting_code(TELE, ui_setting_get_current_profile_value((int)TELE, 0), 1, 3);
}
static uint32_t tele_effective(void)
{
    unsigned int key = ui_setting_current_value(TELE);
    if (key == STOCK_UNAVAILABLE) return key;
    return (uint32_t)uicom_map_setting_code(TELE, (int)key, 0, 3);
}
static bool tele_apply(uint32_t key)
{
    int native_key = uicom_map_setting_code(TELE, (int)key, 3, 0);
    if (native_key < 0 || (unsigned int)native_key == STOCK_UNAVAILABLE) return false;
    ui_apply_setting(TELE, (unsigned int)native_key);
    ui_apply_record_params_after_avout();
    return true;
}
static bool tele_restore(uint32_t key)
{
    int native_value = uicom_map_setting_code(TELE, (int)key, 3, 1);
    if (native_value < 0 || (unsigned int)native_value == STOCK_UNAVAILABLE) return false;
    ui_setting_set_current_profile_value((int)TELE, native_value, 0);
    return true;
}
#else
static uint32_t tele_current(void) { return STOCK_UNAVAILABLE; }
static uint32_t tele_effective(void) { return STOCK_UNAVAILABLE; }
static bool tele_apply(uint32_t key) { (void)key; return false; }
static bool tele_restore(uint32_t key) { (void)key; return false; }
#endif

#if FM_STOCK_WB_COUNT
#include "ui/record/ui_input_settings.h"
extern int ui_read_available_iso_profile_code(int record_mode);
static const unsigned short shift_red_fields[] = FM_STOCK_WB_SHIFT_R_FIELDS;
static const unsigned short shift_blue_fields[] = FM_STOCK_WB_SHIFT_B_FIELDS;
static unsigned int record_mode(void) { return (unsigned int)*(volatile int *)&ui_input_settings.record_mode; }
static uint32_t dr_active_bank(void)
{
    return record_mode() == FM_STOCK_DR_MULTIPLE_RECORD_MODE ? FM_SETTING_RECORD_BANK_MULTIPLE_EXPOSURE :
        FM_SETTING_RECORD_BANK_STANDARD;
}
static uint32_t iso_active_bank(void)
{
    unsigned int mode = record_mode();
    return mode == FM_STOCK_DR_MULTIPLE_RECORD_MODE ? FM_SETTING_RECORD_BANK_MULTIPLE_EXPOSURE :
        mode == FM_STOCK_PANORAMA_RECORD_MODE ? FM_SETTING_RECORD_BANK_PANORAMA : FM_SETTING_RECORD_BANK_STANDARD;
}
static uint32_t iso_effective(void) { return (uint32_t)ui_read_available_iso_profile_code((int)record_mode()); }
/* The WB shift a WHITE BALANCE mode keeps, in the shift's menu keys. */
static uint32_t shift_mode(void)
{
    return (uint32_t)uicom_map_setting_code(WB, ui_setting_get_current_profile_value((int)WB, 0), 1, 3);
}
static unsigned int shift_field(unsigned int setting, uint32_t mode)
{
    if (mode >= sizeof shift_red_fields / sizeof shift_red_fields[0]) return 0;
    return setting == SHIFT_RED ? shift_red_fields[mode] : setting == SHIFT_BLUE ? shift_blue_fields[mode] : 0;
}
static uint32_t shift_current(unsigned int setting, uint32_t mode)
{
    unsigned int field = shift_field(setting, mode);
    return field ? (uint32_t)uicom_map_setting_code(setting,
        ui_setting_get_current_profile_value((int)field, 0), 1, 0) : FM_STOCK_SETTINGS_EXR2_NO_KEY;
}
static bool shift_restore(unsigned int setting, uint32_t mode, uint32_t key)
{
    unsigned int field = shift_field(setting, mode);
    int value = uicom_map_setting_code(setting, (int)key, 0, 1);
    if (!field || value < 0 || (unsigned int)value == STOCK_UNAVAILABLE) return false;
    ui_setting_set_current_profile_value((int)field, value, 0);
    return true;
}
#else
static uint32_t dr_active_bank(void) { return 0; }
static uint32_t iso_active_bank(void) { return 0; }
static uint32_t iso_effective(void) { return STOCK_UNAVAILABLE; }
static uint32_t shift_mode(void) { return 11; }
static uint32_t shift_current(unsigned int setting, uint32_t mode)
{ (void)setting; (void)mode; return FM_STOCK_SETTINGS_EXR2_NO_KEY; }
static bool shift_restore(unsigned int setting, uint32_t mode, uint32_t key)
{ (void)setting; (void)mode; (void)key; return false; }
#endif

#if FM_STOCK_LEVEL_BRIGHTNESS_SETTING
static bool lcd_preview(unsigned int setting, uint32_t key) { return FM_StockSettingsExr2_lcdPreview(setting, key); }
static bool lcd_apply(unsigned int setting, uint32_t key) { return FM_StockSettingsExr2_lcdApply(setting, key); }
#else
static bool lcd_preview(unsigned int setting, uint32_t key) { (void)setting; (void)key; return false; }
static bool lcd_apply(unsigned int setting, uint32_t key) { (void)setting; (void)key; return false; }
#endif

#if FM_STOCK_QUALITY_NAME_COUNT
static const char *quality_name(uint32_t key) { return FM_StockSettingsExr2_qualityName(key); }
static bool quality_preview(uint32_t key) { return FM_StockSettingsExr2_qualityPreview(QUALITY, key); }
static bool quality_apply(uint32_t key) { return FM_StockSettingsExr2_qualityApply(QUALITY, key); }
static bool quality_resumed(void) { return FM_StockSettingsExr2_qualityResumed() != 0; }
#else
static const char *quality_name(uint32_t key) { (void)key; return 0; }
static bool quality_preview(uint32_t key) { (void)key; return false; }
static bool quality_apply(uint32_t key) { (void)key; return false; }
static bool quality_resumed(void) { return false; }
#endif

#if FM_STOCK_FN_BUTTON_COUNT
#include "fm_stock_settings_exr2_popup.h"

struct FnNode;
struct FnChild { int key; const struct FnNode *node; };
struct FnNode {
    uint32_t prefix[6];
    const struct FnChild *children;
    const void *records;
};
static const struct FnNode *fn_node(unsigned int button)
{
    const struct FnNode *buttons = (const void *)(uintptr_t)FM_STOCK_FN_BUTTONS_ADDRESS;
    if (button >= FM_STOCK_FN_BUTTON_COUNT || !buttons->children ||
        buttons->children[button].key != (int)button) return 0;
    const struct FnNode *node = buttons->children[button].node;
    /* Q/Fn can replace the stock node with its registered assignment node,
     * whose setting dispatches both stock and mod-owned choices. */
    return node && node->prefix[2] && node->children && node->records ? node : 0;
}
static int fn_count(unsigned int button)
{
    const struct FnNode *node = fn_node(button);
    return node ? FM_StockSettingsExr2_popupCount(node->children, node->records, 0, 0) : -1;
}
static uint32_t fn_identity(unsigned int button)
{
    const struct FnNode *node = fn_node(button);
    return node ? node->prefix[2] : 0;
}
static int fn_option(unsigned int button, unsigned int index, uint32_t *key)
{
    const struct FnNode *node = fn_node(button);
    if (!node || !key || index >= FM_STOCK_SETTINGS_EXR2_POPUP_LIMIT || !node->children) return -1;
    *key = (uint32_t)node->children[index].key;
    if (*key == STOCK_UNAVAILABLE) return -1;
    return FM_StockSettingsExr2_fnStatus(node->prefix[2], button, *key);
}
static uint32_t fn_current(unsigned int button)
{
    const struct FnNode *node = fn_node(button);
    return node ? FM_StockSettingsExr2_fnCurrent(node->prefix[2], button) : FM_STOCK_SETTINGS_EXR2_NO_KEY;
}
static bool fn_apply(unsigned int button, uint32_t key)
{
    const struct FnNode *node = fn_node(button);
    return node && FM_StockSettingsExr2_fnApply(node->prefix[2], button, key);
}
#else
static int fn_count(unsigned int button) { (void)button; return -1; }
static uint32_t fn_identity(unsigned int button) { (void)button; return 0; }
static int fn_option(unsigned int button, unsigned int index, uint32_t *key)
{ (void)button; (void)index; (void)key; return -1; }
static uint32_t fn_current(unsigned int button) { (void)button; return FM_STOCK_SETTINGS_EXR2_NO_KEY; }
static bool fn_apply(unsigned int button, uint32_t key) { (void)button; (void)key; return false; }
#endif

/* Stock popups whose keys the service exposes without interpreting them. The
 * binding's checked table supplies the keys and keeps their captions. */
struct ChoiceTable {
    enum FM_SettingId id;
    unsigned int setting;
    const uint32_t *keys;
    const char *const *names;
    const uint32_t *captions;   /* stock popup caption resource per key */
    size_t count;
};
#if FM_STOCK_CHOICE_TABLE_COUNT
#if FM_STOCK_AELOCK_MODE_SETTING
static const uint32_t aelock_mode_keys[] = FM_STOCK_AELOCK_MODE_KEYS;
static const char *const aelock_mode_names[] = FM_STOCK_AELOCK_MODE_NAMES;
static const uint32_t aelock_mode_captions[] = FM_STOCK_AELOCK_MODE_CAPTIONS;
#endif
#if FM_STOCK_AEAF_LOCK_BUTTON_SETTING
static const uint32_t aeaf_lock_button_keys[] = FM_STOCK_AEAF_LOCK_BUTTON_KEYS;
static const char *const aeaf_lock_button_names[] = FM_STOCK_AEAF_LOCK_BUTTON_NAMES;
static const uint32_t aeaf_lock_button_captions[] = FM_STOCK_AEAF_LOCK_BUTTON_CAPTIONS;
#endif
#if FM_STOCK_SCENE_POSITION_SETTING
static const uint32_t scene_position_keys[] = FM_STOCK_SCENE_POSITION_KEYS;
static const char *const scene_position_names[] = FM_STOCK_SCENE_POSITION_NAMES;
static const uint32_t scene_position_captions[] = FM_STOCK_SCENE_POSITION_CAPTIONS;
#endif
#if FM_STOCK_LONG_NR_SETTING
static const uint32_t long_nr_keys[] = FM_STOCK_LONG_NR_KEYS;
static const char *const long_nr_names[] = FM_STOCK_LONG_NR_NAMES;
static const uint32_t long_nr_captions[] = FM_STOCK_LONG_NR_CAPTIONS;
#endif
#if FM_STOCK_LMO_SETTING
static const uint32_t lmo_keys[] = FM_STOCK_LMO_KEYS;
static const char *const lmo_names[] = FM_STOCK_LMO_NAMES;
static const uint32_t lmo_captions[] = FM_STOCK_LMO_CAPTIONS;
#endif
#if FM_STOCK_WITHOUT_LENS_SETTING
static const uint32_t without_lens_keys[] = FM_STOCK_WITHOUT_LENS_KEYS;
static const char *const without_lens_names[] = FM_STOCK_WITHOUT_LENS_NAMES;
static const uint32_t without_lens_captions[] = FM_STOCK_WITHOUT_LENS_CAPTIONS;
#endif
#if FM_STOCK_APERTURE_SETTING
static const uint32_t aperture_keys[] = FM_STOCK_APERTURE_KEYS;
static const char *const aperture_names[] = FM_STOCK_APERTURE_NAMES;
static const uint32_t aperture_captions[] = FM_STOCK_APERTURE_CAPTIONS;
#endif
#if FM_STOCK_AE_BKT_STEP_SETTING
static const uint32_t ae_bkt_step_keys[] = FM_STOCK_AE_BKT_STEP_KEYS;
static const char *const ae_bkt_step_names[] = FM_STOCK_AE_BKT_STEP_NAMES;
static const uint32_t ae_bkt_step_captions[] = FM_STOCK_AE_BKT_STEP_CAPTIONS;
#endif
static const struct ChoiceTable choice_tables[] = {
#if FM_STOCK_AELOCK_MODE_SETTING
    {FM_Setting_AeAfLockMode, FM_STOCK_AELOCK_MODE_SETTING, aelock_mode_keys, aelock_mode_names,
     aelock_mode_captions, sizeof aelock_mode_keys / sizeof aelock_mode_keys[0]},
#endif
#if FM_STOCK_AEAF_LOCK_BUTTON_SETTING
    {FM_Setting_AeAfLockButton, FM_STOCK_AEAF_LOCK_BUTTON_SETTING, aeaf_lock_button_keys,
     aeaf_lock_button_names, aeaf_lock_button_captions,
     sizeof aeaf_lock_button_keys / sizeof aeaf_lock_button_keys[0]},
#endif
#if FM_STOCK_SCENE_POSITION_SETTING
    {FM_Setting_ScenePosition, FM_STOCK_SCENE_POSITION_SETTING, scene_position_keys, scene_position_names,
     scene_position_captions, sizeof scene_position_keys / sizeof scene_position_keys[0]},
#endif
#if FM_STOCK_LONG_NR_SETTING
    {FM_Setting_LongExposureNoiseReduction, FM_STOCK_LONG_NR_SETTING, long_nr_keys, long_nr_names,
     long_nr_captions, sizeof long_nr_keys / sizeof long_nr_keys[0]},
#endif
#if FM_STOCK_LMO_SETTING
    {FM_Setting_Lmo, FM_STOCK_LMO_SETTING, lmo_keys, lmo_names,
     lmo_captions, sizeof lmo_keys / sizeof lmo_keys[0]},
#endif
#if FM_STOCK_WITHOUT_LENS_SETTING
    {FM_Setting_WithoutLens, FM_STOCK_WITHOUT_LENS_SETTING, without_lens_keys, without_lens_names,
     without_lens_captions, sizeof without_lens_keys / sizeof without_lens_keys[0]},
#endif
#if FM_STOCK_APERTURE_SETTING
    {FM_Setting_Aperture, FM_STOCK_APERTURE_SETTING, aperture_keys, aperture_names,
     aperture_captions, sizeof aperture_keys / sizeof aperture_keys[0]},
#endif
#if FM_STOCK_AE_BKT_STEP_SETTING
    {FM_Setting_AeBracketStep, FM_STOCK_AE_BKT_STEP_SETTING, ae_bkt_step_keys, ae_bkt_step_names,
     ae_bkt_step_captions, sizeof ae_bkt_step_keys / sizeof ae_bkt_step_keys[0]},
#endif
};
#define CHOICE_TABLE_COUNT (sizeof choice_tables / sizeof choice_tables[0])
#else
static const struct ChoiceTable *const choice_tables = 0;
#define CHOICE_TABLE_COUNT 0u
#endif

/* A stock profile scalar: the menu's own value is the key, 0..count-1. The
 * write says how stock stores it: through ui_apply_setting with that case's
 * side effects, or directly in the profile. */
enum ProfileWrite { PROFILE_WRITE_NONE, PROFILE_WRITE_APPLY, PROFILE_WRITE_STORE };
struct ProfileSetting {
    enum FM_SettingId id;
    unsigned int setting;
    uint32_t count;
    enum ProfileWrite write;
};
/* The editor ranges stock's own DATE TIME, TIME DIFFERENCE and INTERVAL
 * overlays use (editor_date_time/editor_interval/editor_time_difference).
 * INTERVAL STATUS is the profile's 5-bit run flag (0 or 1). */
enum {
    PROFILE_DATE_FORMAT_COUNT = 3,
    PROFILE_CLOCK_SET_COUNT = 2,
    PROFILE_TIME_DIFFERENCE_ZONE_COUNT = 2,
    PROFILE_TIME_DIFFERENCE_SIGN_COUNT = 2,
    PROFILE_HOURS_COUNT = 24,
    PROFILE_QUARTER_HOURS_COUNT = 4,
    PROFILE_INTERVAL_HOURS_COUNT = 25,
    PROFILE_MINUTES_COUNT = 60,
};
static const struct ProfileSetting profile_settings[] = {
    {FM_Setting_DateFormat, FM_STOCK_SETTING_DATE_FORMAT, PROFILE_DATE_FORMAT_COUNT, PROFILE_WRITE_STORE},
    {FM_Setting_ClockSet, FM_STOCK_SETTING_DATETIME_SET, PROFILE_CLOCK_SET_COUNT, PROFILE_WRITE_STORE},
    {FM_Setting_TimeDifferenceZone, FM_STOCK_SETTING_WORLDSELECT,
     PROFILE_TIME_DIFFERENCE_ZONE_COUNT, PROFILE_WRITE_APPLY},
    {FM_Setting_TimeDifferenceSign, FM_STOCK_SETTING_WORLDSIGN,
     PROFILE_TIME_DIFFERENCE_SIGN_COUNT, PROFILE_WRITE_APPLY},
    {FM_Setting_TimeDifferenceHours, FM_STOCK_SETTING_WORLDHOUR, PROFILE_HOURS_COUNT, PROFILE_WRITE_APPLY},
    {FM_Setting_TimeDifferenceQuarterHours, FM_STOCK_SETTING_WORLDMINUTES,
     PROFILE_QUARTER_HOURS_COUNT, PROFILE_WRITE_APPLY},
    {FM_Setting_IntervalHours, FM_STOCK_SETTING_INTERVAL_HOUR, PROFILE_INTERVAL_HOURS_COUNT, PROFILE_WRITE_APPLY},
    {FM_Setting_IntervalMinutes, FM_STOCK_SETTING_INTERVAL_MINUTE, PROFILE_MINUTES_COUNT, PROFILE_WRITE_APPLY},
    {FM_Setting_IntervalSeconds, FM_STOCK_SETTING_INTERVAL_SECOND, PROFILE_MINUTES_COUNT, PROFILE_WRITE_APPLY},
    {FM_Setting_IntervalStartHours, FM_STOCK_SETTING_INTERVAL_START_HOUR,
     PROFILE_INTERVAL_HOURS_COUNT, PROFILE_WRITE_APPLY},
    {FM_Setting_IntervalStartMinutes, FM_STOCK_SETTING_INTERVAL_START_MINUTE,
     PROFILE_MINUTES_COUNT, PROFILE_WRITE_APPLY},
    {FM_Setting_IntervalStatus, FM_STOCK_SETTING_INTERVAL_STATUS, 0, PROFILE_WRITE_NONE},
    {FM_Setting_IntervalRunCount, FM_STOCK_SETTING_INTERVAL_COUNT, 0, PROFILE_WRITE_NONE},
    {FM_Setting_FnCrossKey, FM_STOCK_SETTING_CROSSKEY_SET, 0, PROFILE_WRITE_NONE},
};
#define PROFILE_SETTING_COUNT (sizeof profile_settings / sizeof profile_settings[0])
static uint32_t profile_setting_current(unsigned int setting)
{ return (uint32_t)ui_setting_get_current_profile_value_forward((int)setting, 0); }
static bool profile_setting_write(unsigned int setting, uint32_t key, enum ProfileWrite write)
{
    if (write == PROFILE_WRITE_APPLY)
        ui_apply_setting(setting, key);
    else
        ui_setting_set_current_profile_value_forward((int)setting, (int)key, 0);
    return true;
}

/* ---- The service. ---- */

static const FM_SettingRevision lcd_revision = 1;
static const char *const tele_names[] = {"28mm", "35mm", "50mm"};
static const char *const photometry_names[] = {"multi", "spot", "average"};
/* The FRAMING GUIDELINE profile keys: 0 GRID 9, 1 HD, 3 GRID 24; key 2 has no row. */
static const uint32_t guide_keys[] = {
    [FM_GUIDE_GRID_9] = 0, [FM_GUIDE_HD_FRAMING] = 1, [FM_GUIDE_GRID_24] = 3,
};
#define GUIDE_COUNT (sizeof guide_keys / sizeof guide_keys[0])
static const char *const guide_names[] = {"grid9", "hd_framing", "grid24"};
static const uint32_t step_keys[] = {0, 1, 2};
static const char *const advanced_names[] = {"panorama", "multiple_exposure"};
static const char *const bracket_names[] = {"on"};
static const char *const dr_names[] = {"dr_auto", "dr100", "dr200", "dr400"};
static const unsigned int iso_values[] = {80, 100, 200, 250, 320, 400, 500, 640, 800, 1000, 1250,
    1600, 2000, 2500, 3200, 4000, 5000, 6400, 10000, 12800, 25600, 51200};
static const char *const iso_auto_names[] = {"auto1", "auto2", "auto3"};
static const unsigned short iso_auto_base[] = {6400, 5000, 4000, 3200, 2500, 2000, 1600, 1250, 1000,
    800, 640, 500, 400, 320, 250, 200, 100};
static const unsigned short iso_auto_max[] = {6400, 3200, 1600, 800, 400};
static const unsigned short iso_auto_shutter[] = {500, 400, 320, 250, 200, 160, 125, 100, 80, 60, 40, 30, 15, 8, 4};
static const char *const wb_names[] = {"auto", "custom_1", "custom_2", "kelvin", "daylight", "shade",
    "fluorescent_1", "fluorescent_2", "fluorescent_3", "incandescent", "underwater"};
static const unsigned short kelvins[] = {10000, 9100, 8300, 7700, 7100, 6700, 6300, 5900, 5600, 5300,
    5000, 4800, 4500, 4300, 4200, 4000, 3800, 3700, 3600, 3400, 3300, 3200, 3100, 3000,
    2950, 2850, 2800, 2700, 2650, 2550, 2500};
static const char *const captions[LCD_COUNT] = {
    "-5", "-4", "-3", "-2", "-1", "0", "+1", "+2", "+3", "+4", "+5",
};
/* IMAGE SIZE and ASPECT RATIO are separate axes of stock's combined PIXEL
 * setting. The generated bindings check that these keys are its rows. */
static const uint32_t size_keys[] = FM_STOCK_SIZE_KEYS;
static const char *const size_names[] = {"large", "medium", "small"};
static const uint32_t aspect_keys[] = FM_STOCK_ASPECT_KEYS;
static const char *const aspect_names[] = {"3:2", "16:9", "1:1"};
static const struct { uint32_t width, height; } aspect_dimensions[] = {{3, 2}, {16, 9}, {1, 1}};

static int key_index(const uint32_t *keys, size_t count, uint32_t key)
{
    for (size_t index = 0; index < count; ++index)
        if (keys[index] == key) return (int)index;
    return -1;
}

/* Live choices have fixed names and no stock caption resources. The bank
 * codec uses the same key mapping even when the live setting is absent. */
static const struct ChoiceTable *named_table(enum FM_SettingId id)
{
    static const struct ChoiceTable tables[] = {
        {FM_Setting_DigitalFocalLength, TELE, step_keys, tele_names, 0, 3},
        {FM_Setting_FramingGuideline, GUIDE, guide_keys, guide_names, 0, GUIDE_COUNT},
        {FM_Setting_AdvancedMode, ADVANCED, step_keys, advanced_names, 0, 2},
        {FM_Setting_FilmSimulationBracket, BRACKET, step_keys, bracket_names, 0, 1},
    };
    for (size_t i = 0; i < sizeof tables / sizeof tables[0]; ++i)
        if (tables[i].id == id) return &tables[i];
    return 0;
}

/* The checked choice catalog is also used by off-task bank codecs. */
bool FM_StockSettingsExr2_catalogValue(enum FM_SettingId id, uint32_t key, struct FM_SettingValue *out)
{
    if (!out) return false;
    if (id == FM_Setting_WhiteBalance && key < sizeof wb_names / sizeof wb_names[0])
        *out = (struct FM_SettingValue){FM_SETTING_NAME, {.name = wb_names[key]}};
    else if (id == FM_Setting_FramingGuideline || id == FM_Setting_AdvancedMode ||
        id == FM_Setting_FilmSimulationBracket) {
        const struct ChoiceTable *table = named_table(id);
        int index = key_index(table->keys, table->count, key);
        if (index < 0) return false;
        *out = (struct FM_SettingValue){FM_SETTING_NAME, {.name = table->names[index]}};
    }
    else if (id == FM_Setting_Photometry && key < 3)
        *out = (struct FM_SettingValue){FM_SETTING_NAME, {.name = photometry_names[key]}};
    else if (id == FM_Setting_DynamicRange && key < sizeof dr_names / sizeof dr_names[0])
        *out = (struct FM_SettingValue){FM_SETTING_NAME, {.name = dr_names[key]}};
    else if (id == FM_Setting_Iso && key == 0)
        *out = (struct FM_SettingValue){FM_SETTING_NAME, {.name = "auto"}};
    else if (id == FM_Setting_Iso && key >= 6 && key <= 27)
        *out = (struct FM_SettingValue){FM_SETTING_SENSITIVITY, {.number = (int32_t)iso_values[key - 6]}};
    else if (id == FM_Setting_Iso && key >= 28 && key <= 30)
        *out = (struct FM_SettingValue){FM_SETTING_NAME, {.name = iso_auto_names[key - 28]}};
    else if (id == FM_Setting_WhiteBalanceTemperature && key < sizeof kelvins / sizeof kelvins[0])
        *out = (struct FM_SettingValue){FM_SETTING_KELVIN, {.number = kelvins[key]}};
    else if ((id == FM_Setting_WhiteBalanceRed || id == FM_Setting_WhiteBalanceBlue) && key < 19)
        *out = (struct FM_SettingValue){id == FM_Setting_WhiteBalanceRed ? FM_SETTING_WB_RED_SHIFT :
            FM_SETTING_WB_BLUE_SHIFT, {.number = 9 - (int32_t)key}};
    else if ((id == FM_Setting_HighlightTone || id == FM_Setting_ShadowTone || id == FM_Setting_Color ||
              id == FM_Setting_Sharpness) && key < 5)
        *out = (struct FM_SettingValue){FM_SETTING_STEP_TENTHS, {.number = 20 - 10 * (int32_t)key}};
    else if (id == FM_Setting_IntervalCount) {
        if (key >= 1 && key <= INTERVAL_STOCK_MAX)
            *out = (struct FM_SettingValue){FM_SETTING_COUNT, {.number = (int32_t)key}};
        else if (key == INTERVAL_UNLIMITED)
            *out = (struct FM_SettingValue){FM_SETTING_NAME, {.name = "unlimited"}};
        else return false;
    }
    else if (id == FM_Setting_NoiseReduction && key < 5)
        *out = (struct FM_SettingValue){FM_SETTING_NOISE_REDUCTION_STEPS, {.number = (int32_t)key - 2}};
    else if (id == FM_Setting_IsoAutoBase && key < sizeof iso_auto_base / sizeof iso_auto_base[0])
        *out = (struct FM_SettingValue){FM_SETTING_SENSITIVITY, {.number = iso_auto_base[key]}};
    else if (id == FM_Setting_IsoAutoMaximum && key < sizeof iso_auto_max / sizeof iso_auto_max[0])
        *out = (struct FM_SettingValue){FM_SETTING_SENSITIVITY, {.number = iso_auto_max[key]}};
    else if (id == FM_Setting_IsoAutoMinimumShutter && key < sizeof iso_auto_shutter / sizeof iso_auto_shutter[0])
        *out = (struct FM_SettingValue){FM_SETTING_SHUTTER_SECONDS, {.fraction = {1, iso_auto_shutter[key]}}};
    else return false;
    return true;
}

bool FM_StockSettingsExr2_catalogKey(enum FM_SettingId id, struct FM_SettingValue value, uint32_t *out)
{
    if (!out) return false;
    for (uint32_t key = 0; key <= 30; ++key) {
        struct FM_SettingValue candidate;
        if (!FM_StockSettingsExr2_catalogValue(id, key, &candidate) || candidate.form != value.form) continue;
        bool equal = candidate.form == FM_SETTING_NAME ? value.name && !strcmp(candidate.name, value.name) :
            candidate.form == FM_SETTING_SHUTTER_SECONDS ?
                value.fraction.numerator && value.fraction.denominator &&
                (uint64_t)candidate.fraction.numerator * value.fraction.denominator ==
                (uint64_t)value.fraction.numerator * candidate.fraction.denominator : candidate.number == value.number;
        if (equal) { *out = key; return true; }
    }
    return false;
}

static int tone_index(enum FM_SettingId id)
{
    return !TONES ? -1 : id == FM_Setting_HighlightTone ? 0 : id == FM_Setting_ShadowTone ? 1 :
        id == FM_Setting_Color ? 2 : -1;
}
static int iso_auto_axis(enum FM_SettingId id)
{
    return !BANKED ? -1 : id == FM_Setting_IsoAutoBase ? 0 : id == FM_Setting_IsoAutoMaximum ? 1 :
        id == FM_Setting_IsoAutoMinimumShutter ? 2 : -1;
}

static unsigned int native_setting(enum FM_SettingId id)
{
    switch (id) {
    case FM_Setting_ImageSize: return SIZE_SETTING;
    case FM_Setting_AspectRatio: return ASPECT_SETTING;
    case FM_Setting_Photometry: return PHOTOMETRY;
    case FM_Setting_WhiteBalance: return WB;
    case FM_Setting_WhiteBalanceTemperature: return KELVIN;
    case FM_Setting_WhiteBalanceRed: return SHIFT_RED;
    case FM_Setting_WhiteBalanceBlue: return SHIFT_BLUE;
    case FM_Setting_Sharpness: return SHARPNESS;
    case FM_Setting_NoiseReduction: return NR;
    case FM_Setting_IntervalCount: return INTERVAL_COUNT_SETTING;
    case FM_Setting_DynamicRange: return dr_banks[0];
    case FM_Setting_Iso: return iso_banks[0];
    default: break;
    }
    int axis = iso_auto_axis(id);
    if (axis >= 0) return iso_auto_fields[axis][0][0];
    int tone = tone_index(id);
    return tone >= 0 ? tones[tone] : 0;
}

static const struct ChoiceTable *choice_table(enum FM_SettingId id)
{
    for (size_t i = 0; i < CHOICE_TABLE_COUNT; ++i)
        if (choice_tables[i].id == id) return &choice_tables[i];
    return 0;
}

static int profile_index(enum FM_SettingId id)
{
    for (size_t i = 0; i < PROFILE_SETTING_COUNT; ++i)
        if (profile_settings[i].id == id && profile_settings[i].setting) return (int)i;
    return -1;
}

static const struct ProfileSetting *profile_setting(enum FM_SettingId id)
{
    int index = profile_index(id);
    return index < 0 ? 0 : &profile_settings[index];
}

/* DRIVE, when the body's facts describe it (drive.c). */
static struct FM_SettingDescription drive_describe(void)
{
#if FM_STOCK_DRIVE_CHOICE_COUNT
    return FM_StockSettingsExr2_driveDescribe();
#else
    return (struct FM_SettingDescription){0};
#endif
}
static enum FM_SettingReadResult drive_read(enum FM_SettingReadContext mode, struct FM_SettingRead *out)
{
#if FM_STOCK_DRIVE_CHOICE_COUNT
    return FM_StockSettingsExr2_driveRead(mode, out);
#else
    (void)mode; (void)out; return FM_SETTING_READ_INVALID;
#endif
}
static enum FM_SettingReadResult drive_choice(FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out)
{
#if FM_STOCK_DRIVE_CHOICE_COUNT
    return FM_StockSettingsExr2_driveChoice(revision, index, out);
#else
    (void)revision; (void)index; (void)out; return FM_SETTING_READ_INVALID;
#endif
}
static enum FM_SettingReason drive_apply(struct FM_SettingSelection selection, bool *committed)
{
#if FM_STOCK_DRIVE_CHOICE_COUNT
    return FM_StockSettingsExr2_driveApply(selection, committed);
#else
    (void)selection; (void)committed; return FM_SETTING_INVALID_REFERENCE;
#endif
}

static uint32_t lcd_current(unsigned int setting)
{
#if FM_STOCK_LEVEL_BRIGHTNESS_SETTING || FM_STOCK_LEVEL_COLOR_SETTING
    return FM_StockSettingsExr2_lcdCurrent(setting);
#else
    (void)setting; return FM_STOCK_SETTINGS_EXR2_NO_KEY;
#endif
}

static uint32_t dr_bank(struct FM_SettingRef ref)
{
    if (ref.instance == FM_SETTING_RECORD_MODE_BANK) return ref.target;
    if (ref.instance == FM_SETTING_LIVE) return dr_active_bank();
    return 0;
}
static uint32_t iso_bank(struct FM_SettingRef ref)
{
    if (ref.instance == FM_SETTING_RECORD_MODE_BANK) return ref.target;
    if (ref.instance == FM_SETTING_LIVE) return iso_active_bank();
    return 0;
}
static uint32_t shift_mode_of(struct FM_SettingRef ref)
{
    return ref.instance == FM_SETTING_WHITE_BALANCE_MODE ? ref.target - 1 : shift_mode();
}
static bool iso_auto_coordinates(struct FM_SettingRef ref, unsigned int *bank, unsigned int *profile)
{
    if (ref.instance == FM_SETTING_ISO_AUTO_PROFILE) {
        *bank = iso_active_bank();
        *profile = ref.target - 1;
    } else if (ref.instance == FM_SETTING_ISO_AUTO_RECORD_BANK) {
        *bank = (ref.target - 1) / 3 + 1;
        *profile = (ref.target - 1) % 3;
    } else return false;
    return *bank >= 1 && *bank <= 3 && *profile < 3;
}
static size_t iso_auto_count(int axis)
{ return axis == 0 ? sizeof iso_auto_base / sizeof iso_auto_base[0] : axis == 1 ?
    sizeof iso_auto_max / sizeof iso_auto_max[0] : sizeof iso_auto_shutter / sizeof iso_auto_shutter[0]; }

static bool fn_inventory(unsigned int button, size_t *count, FM_SettingRevision *revision)
{
    int n = fn_count(button);
    uint32_t hash = 2166136261u;
    if (n < 0 || n > 256) return false;
    hash = (hash ^ fn_identity(button)) * 16777619u;
    for (int i = 0; i < n; ++i) {
        uint32_t key;
        int status = fn_option(button, (unsigned int)i, &key);
        if (status < 0 || status > 3) return false;
        hash = (hash ^ key) * 16777619u;
        hash = (hash ^ (uint32_t)status) * 16777619u;
    }
    *count = (size_t)n;
    *revision = hash ? hash : 1;
    return true;
}

static bool stock_allowed(int status)
{
    return status == 0 || status == 1;
}

static struct FM_SettingAvailability stock_status(int status)
{
    bool shown = status >= 0 && status < 3;
    return (struct FM_SettingAvailability){.requested_shown = shown, .shown = shown,
        .allowed = stock_allowed(status)};
}

static struct FM_SettingAvailability availability(const struct FM_StockSettings *provider,
    unsigned int setting, uint32_t key)
{
    if (QUALITY && setting == QUALITY) {
        for (unsigned int i = 0; i < provider->quality_extra_count; ++i) {
            const struct FM_SettingChoice *extra = &provider->quality_extra[i];
            if (extra->key != key) continue;
            for (unsigned int j = 0; j < QUALITY_COUNT; ++j) {
                const char *name = quality_name(j);
                if (name && !strcmp(name, extra->extension.stand_in)) { key = j; break; }
            }
            break;
        }
    }
    return stock_status(stock_availability(setting, key));
}

/* Only added photometry choices combine the native hold with a stand-in.
 * Stock rows and other bindings do not need that catalog. */
static struct FM_SettingAvailability photometry_availability(const struct FM_StockSettings *provider, uint32_t key)
{
    unsigned int setting = PHOTOMETRY;
    for (unsigned int i = 0; i < provider->photometry_extra_count; ++i) {
        const struct FM_SettingChoice *extra = &provider->photometry_extra[i];
        if (extra->key != key) continue;
        unsigned int stand_in = 0;
        while (stand_in < 3 && strcmp(photometry_names[stand_in], extra->extension.stand_in)) ++stand_in;
        int stock = stock_availability(setting, stand_in);
        int native = stock_availability(setting, key);
        bool shown = stock >= 0 && stock < 3 && native >= 0 && native < 3;
        bool hidden = provider->photometry_hide_owner[i] != 0;
        return (struct FM_SettingAvailability){.requested_shown = !hidden,
            .shown = shown && !hidden, .allowed = !hidden &&
                (stock == 0 || stock == 1) && (native == 0 || native == 1)};
    }
    return stock_status(stock_availability(setting, key));
}

/* A value read only wants the selected choice; asking stock's row query for
 * every choice is what overruns the UI task's stack during boot. */
static struct FM_SettingAvailability read_availability(const struct FM_StockSettings *provider,
    enum FM_SettingReadContext mode, unsigned int setting, uint32_t key)
{
    return mode == FM_SETTING_VALUE_READ ? (struct FM_SettingAvailability){0} :
        availability(provider, setting, key);
}

static struct FM_SettingAvailability choice_availability(bool with_availability,
    const struct FM_StockSettings *provider, unsigned int setting, uint32_t key)
{
    return with_availability ? availability(provider, setting, key) : (struct FM_SettingAvailability){0};
}

int FM_StockSettings_providerNativeAvailability(const struct FM_StockSettings *provider, unsigned int setting,
    uint32_t key)
{
    struct FM_SettingAvailability status;
    if (!setting || !on_ui_task()) return -1;
    status = setting == PHOTOMETRY ? photometry_availability(provider, key) :
        availability(provider, setting, key);
    return status.allowed ? 0 : status.shown ? 2 : 3;
}

static enum FM_SettingReason enroll_photometry(struct FM_StockSettings *provider,
    const struct FM_SettingChoice *entry)
{
    if (!entry->added || !entry->saved_name || !entry->saved_name[0] || strlen(entry->saved_name) >= 64 ||
        entry->value.form != FM_SETTING_NAME || !entry->value.name || strcmp(entry->value.name, entry->saved_name) ||
        entry->alias_count || entry->extension.live != FM_SETTING_EXTENSION_IN_FIELD ||
        entry->extension.durable != FM_SETTING_EXTENSION_SAVED_NAME || !entry->extension.stand_in ||
        entry->key < 3 || entry->key > 4 || provider->photometry_extra_count == 2)
        return FM_SETTING_INVALID_CHOICE;
    unsigned int stand_in = 0;
    while (stand_in < 3 && strcmp(photometry_names[stand_in], entry->extension.stand_in)) ++stand_in;
    if (stand_in == 3) return FM_SETTING_INVALID_CHOICE;
    for (unsigned int i = 0; i < 3; ++i)
        if (!strcmp(entry->saved_name, photometry_names[i])) return FM_SETTING_INVALID_CHOICE;
    for (unsigned int i = 0; i < provider->photometry_extra_count; ++i)
        if (entry->key == provider->photometry_extra[i].key ||
            !strcmp(entry->saved_name, provider->photometry_extra[i].saved_name)) return FM_SETTING_INVALID_CHOICE;
    unsigned int index = provider->photometry_extra_count++;
    provider->photometry_extra[index] = *entry;
    strcpy(provider->photometry_extra_name[index], entry->saved_name);
    provider->photometry_extra[index].saved_name = provider->photometry_extra_name[index];
    provider->photometry_extra[index].value.name = provider->photometry_extra_name[index];
    provider->photometry_extra[index].extension.stand_in = photometry_names[stand_in];
    return FM_SETTING_REASON_NONE;
}

bool FM_StockSettings_providerObserve(struct FM_StockSettings *provider, const struct FM_SettingObserver *observer)
{
    (void)provider;
#if FM_STOCK_DRIVE_CHOICE_COUNT
    FM_StockSettingsExr2_driveObserve(observer);
    return true;
#else
    (void)observer;
    return false;
#endif
}

static struct FM_SettingRequest refused(enum FM_SettingAdmission admission, enum FM_SettingReason reason)
{ return (struct FM_SettingRequest){admission, reason, 0}; }

static struct FM_SettingRequest settled(struct FM_StockSettings *provider,
    enum FM_SettingCompletion completion, enum FM_SettingFailureState failure, enum FM_SettingSave save)
{
    FM_SettingToken token = ++provider->last_token;
    if (!token) token = ++provider->last_token;
    provider->outcomes[token % 8] = (struct FM_SettingOutcome){completion, failure, save};
    return (struct FM_SettingRequest){FM_SETTING_ACCEPTED, FM_SETTING_REASON_NONE, token};
}

/* A write stock accepted settles by its readback. */
static struct FM_SettingRequest verified(struct FM_StockSettings *provider, bool matches, bool *unresolved,
    enum FM_SettingFailureState success)
{
    if (matches) return settled(provider, FM_SETTING_COMMITTED, success, FM_SETTING_SAVE_PENDING);
    if (unresolved) *unresolved = true;
    return settled(provider, FM_SETTING_FAILED, FM_SETTING_UNRESOLVED, FM_SETTING_SAVE_PENDING);
}

bool FM_StockSettings_providerOutcome(const struct FM_StockSettings *provider, FM_SettingToken token,
    struct FM_SettingOutcome *out)
{
    if (!token || token > provider->last_token || provider->last_token - token >= 8) return false;
    *out = provider->outcomes[token % 8];
    return true;
}

static struct FM_SettingRequest quality_result(struct FM_StockSettings *provider, uint32_t expected,
    enum FM_SettingFailureState success)
{
    return verified(provider, current_value(QUALITY) == expected, &provider->quality_unresolved, success);
}

/* ---- The settings' bindings. Each group of settings is its own binding,
 * linked only when a caller names one of its settings. ---- */

struct FM_StockSettingBinding {
    struct FM_SettingDescription (*describe)(const struct FM_StockSettings *, enum FM_SettingId);
    struct FM_SettingDescription (*describe_ref)(const struct FM_StockSettings *, struct FM_SettingRef);
    enum FM_SettingReadResult (*read)(const struct FM_StockSettings *, struct FM_SettingRef,
        enum FM_SettingReadContext, struct FM_SettingRead *);
    enum FM_SettingReadResult (*choice)(const struct FM_StockSettings *, struct FM_SettingRef,
        FM_SettingRevision, size_t, struct FM_SettingChoice *, bool availability);
    struct FM_SettingRequest (*apply)(struct FM_StockSettings *, struct FM_SettingRef, struct FM_SettingSelection);
    struct FM_SettingRequest (*restore)(struct FM_StockSettings *, struct FM_SettingRef, struct FM_SettingSelection);
    struct FM_SettingRequest (*preview)(struct FM_StockSettings *, enum FM_SettingId, struct FM_SettingSelection,
        bool commit);
    struct FM_SettingRequest (*cancel)(struct FM_StockSettings *, enum FM_SettingId);
    enum FM_SettingReason (*enroll)(struct FM_StockSettings *, struct FM_SettingRef, const struct FM_SettingChoice *);
    enum FM_SettingReason (*rule)(struct FM_StockSettings *, struct FM_SettingRef,
        const struct FM_SettingRuleRequest *);
    void (*shows)(struct FM_SettingRef, uint32_t key);
    void (*list)(struct FM_SettingRef, bool open);
    bool (*resumed)(struct FM_SettingRef);
};

static struct FM_SettingDescription unsupported_description(void)
{
    struct FM_SettingDescription result = {0};
    for (size_t i = 0; i < FM_SETTING_OPERATION_COUNT; ++i)
        result.support[i] = FM_SETTING_UNSUPPORTED;
    return result;
}

static struct FM_SettingDescription readable_description(void)
{
    struct FM_SettingDescription result = unsupported_description();
    result.support[FM_SETTING_READ] = FM_SETTING_SUPPORTED;
    result.support[FM_SETTING_CHOICES] = FM_SETTING_SUPPORTED;
    result.selected_read = true;
    return result;
}

/* DRIVE, when the body's facts describe it (drive.c). */
static struct FM_SettingDescription drive_setting_describe(const struct FM_StockSettings *provider,
    enum FM_SettingId id)
{
    (void)provider; (void)id;
    return DRIVE ? drive_describe() : (struct FM_SettingDescription){0};
}

static enum FM_SettingReadResult drive_setting_read(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref, enum FM_SettingReadContext mode, struct FM_SettingRead *out)
{
    (void)provider;
    if (!DRIVE || ref.instance != FM_SETTING_LIVE || ref.target) return FM_SETTING_READ_INVALID;
    if (!on_ui_task()) return FM_SETTING_READ_DENIED;
    return drive_read(mode, out);
}

static enum FM_SettingReadResult drive_setting_choice(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref, FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out,
    bool with_availability)
{
    (void)provider; (void)with_availability;
    if (!DRIVE || ref.instance != FM_SETTING_LIVE || ref.target) return FM_SETTING_READ_INVALID;
    if (!on_ui_task()) return FM_SETTING_READ_DENIED;
    return drive_choice(revision, index, out);
}

static struct FM_SettingRequest drive_setting_apply(struct FM_StockSettings *provider, struct FM_SettingRef ref,
    struct FM_SettingSelection selection)
{
    bool committed = false;
    if (!DRIVE || ref.instance != FM_SETTING_LIVE || ref.target)
        return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
    enum FM_SettingReason reason = drive_apply(selection, &committed);
    if (reason != FM_SETTING_REASON_NONE) return refused(FM_SETTING_REJECTED, reason);
    return settled(provider, committed ? FM_SETTING_COMMITTED : FM_SETTING_FAILED,
        committed ? FM_SETTING_UNCHANGED : FM_SETTING_UNRESOLVED, FM_SETTING_SAVE_NONE);
}

static const struct FM_StockSettingBinding drive_binding = {
    .describe = drive_setting_describe, .read = drive_setting_read,
    .choice = drive_setting_choice, .apply = drive_setting_apply,
};

/* IMAGE QUALITY, with the choices mods add beside stock's own. */
static struct FM_SettingDescription quality_setting_describe(const struct FM_StockSettings *provider,
    enum FM_SettingId id)
{
    (void)id;
    if (!QUALITY) return (struct FM_SettingDescription){0};
    struct FM_SettingDescription result = readable_description();
    result.support[FM_SETTING_APPLY] = FM_SETTING_SUPPORTED;
    result.support[FM_SETTING_PREVIEW] = FM_SETTING_SUPPORTED;
    result.support[FM_SETTING_EXTEND] = FM_SETTING_SUPPORTED;
    /* Stored readback is the current witness; dependent publication and
     * preview persistence remain provisional. Added choices can live
     * beside a stock stand-in, so their logical readback alone does not
     * witness a stored or processing value. */
    result.witness = provider->quality_extra_count ? 0 : FM_SETTING_WITNESS_STORED;
    result.value_forms = FM_SETTING_VALUE_FORM(FM_SETTING_NAME);
    return result;
}

static enum FM_SettingReadResult quality_setting_read(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref, enum FM_SettingReadContext mode, struct FM_SettingRead *out)
{
    if ((mode != FM_SETTING_UI_READ && mode != FM_SETTING_VALUE_READ) || !on_ui_task())
        return FM_SETTING_READ_DENIED;
    if (!QUALITY || ref.instance != FM_SETTING_LIVE) return FM_SETTING_READ_INVALID;
    uint32_t selected = current_value(QUALITY);
    *out = (struct FM_SettingRead){.revision = 1 + provider->quality_extra_count,
        .choice_count = QUALITY_COUNT + provider->quality_extra_count,
        .unresolved = provider->quality_unresolved,
        /* Stock reserves QUALITY key 5 for row-wide queries. */
        .availability = read_availability(provider, mode, QUALITY, 5)};
    bool known = quality_name(selected) != 0;
    for (unsigned int i = 0; i < provider->quality_extra_count; ++i)
        if (provider->quality_extra[i].key == selected) known = true;
    if (selected != STOCK_UNAVAILABLE && known) {
        out->has_selected = true;
        out->selected = selected;
    }
    return FM_SETTING_READ_OK;
}

static enum FM_SettingReadResult quality_setting_choice(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref, FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out,
    bool with_availability)
{
    if (!on_ui_task()) return FM_SETTING_READ_DENIED;
    if (!QUALITY || ref.instance != FM_SETTING_LIVE) return FM_SETTING_READ_INVALID;
    if (index >= QUALITY_COUNT + provider->quality_extra_count) return FM_SETTING_READ_INVALID;
    if (revision != 1 + provider->quality_extra_count) return FM_SETTING_READ_STALE;
    if (index >= QUALITY_COUNT) {
        *out = provider->quality_extra[index - QUALITY_COUNT];
        out->availability = choice_availability(with_availability, provider, QUALITY, out->key);
        return FM_SETTING_READ_OK;
    }
    const char *name = quality_name((uint32_t)index);
    if (!name) return FM_SETTING_READ_INVALID;
    *out = (struct FM_SettingChoice){.key = (uint32_t)index, .saved_name = name,
        .value = {FM_SETTING_NAME, {.name = name}},
        .availability = choice_availability(with_availability, provider, QUALITY, (uint32_t)index),
        .presentation = {.caption = {.resource = QUALITY_CAPTION_FIRST + (uint32_t)index}}};
    return FM_SETTING_READ_OK;
}

static struct FM_SettingRequest quality_setting_apply(struct FM_StockSettings *provider, struct FM_SettingRef ref,
    struct FM_SettingSelection selection)
{
    if (!QUALITY || ref.instance != FM_SETTING_LIVE)
        return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
    if (!quality_apply(selection.key)) return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    return quality_result(provider, selection.key, FM_SETTING_UNCHANGED);
}

static struct FM_SettingRequest quality_setting_preview(struct FM_StockSettings *provider, enum FM_SettingId id,
    struct FM_SettingSelection selection, bool commit)
{
    (void)id;
    bool ok = commit ? quality_apply(selection.key) : quality_preview(selection.key);
    if (!ok) return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    if (commit) provider->preview = 0;
    return quality_result(provider, selection.key, FM_SETTING_UNCHANGED);
}

static struct FM_SettingRequest quality_setting_cancel(struct FM_StockSettings *provider, enum FM_SettingId id)
{
    (void)id;
    if (!quality_preview(UINT32_MAX)) return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    provider->preview = 0;
    return quality_result(provider, provider->preview_opening, FM_SETTING_RESTORED);
}

static enum FM_SettingReason quality_setting_enroll(struct FM_StockSettings *provider, struct FM_SettingRef ref,
    const struct FM_SettingChoice *entry)
{
    if (!QUALITY || ref.instance != FM_SETTING_LIVE || !on_ui_task()) return FM_SETTING_INVALID_REFERENCE;
    if (provider->preview) return FM_SETTING_BUSY;
    if (!entry->added || !entry->saved_name || !entry->saved_name[0] || strlen(entry->saved_name) >= 64 ||
        entry->value.form != FM_SETTING_NAME || !entry->value.name ||
        strcmp(entry->value.name, entry->saved_name) || entry->alias_count ||
        entry->extension.live != FM_SETTING_EXTENSION_BESIDE_FIELD ||
        entry->extension.durable != FM_SETTING_EXTENSION_SAVED_NAME ||
        !entry->extension.stand_in || !entry->extension.stand_in[0] || strlen(entry->extension.stand_in) >= 64 ||
        entry->key <= QUALITY_COUNT || quality_name(entry->key) ||
        provider->quality_extra_count == sizeof provider->quality_extra / sizeof provider->quality_extra[0])
        return FM_SETTING_INVALID_CHOICE;
    bool stand_in = false;
    for (unsigned int i = 0; i < QUALITY_COUNT; ++i) {
        const char *name = quality_name(i);
        if (name && !strcmp(name, entry->saved_name)) return FM_SETTING_INVALID_CHOICE;
        if (name && !strcmp(name, entry->extension.stand_in)) stand_in = true;
    }
    if (!stand_in) return FM_SETTING_INVALID_CHOICE;
    for (unsigned int i = 0; i < provider->quality_extra_count; ++i)
        if (provider->quality_extra[i].key == entry->key ||
            !strcmp(provider->quality_extra[i].saved_name, entry->saved_name))
            return FM_SETTING_INVALID_CHOICE;
    unsigned int index = provider->quality_extra_count++;
    provider->quality_extra[index] = *entry;
    strcpy(provider->quality_extra_name[index], entry->saved_name);
    strcpy(provider->quality_extra_stand_in[index], entry->extension.stand_in);
    provider->quality_extra[index].saved_name = provider->quality_extra_name[index];
    provider->quality_extra[index].value.name = provider->quality_extra_name[index];
    provider->quality_extra[index].extension.stand_in = provider->quality_extra_stand_in[index];
    return FM_SETTING_REASON_NONE;
}

static void quality_setting_shows(struct FM_SettingRef ref, uint32_t key)
{
#if FM_STOCK_QUALITY_NAME_COUNT
    if (ref.instance == FM_SETTING_LIVE && on_ui_task())
        FM_StockSettingsExr2_qualityStockShows(QUALITY, key);
#else
    (void)ref; (void)key;
#endif
}

static void quality_setting_list(struct FM_SettingRef ref, bool open)
{
#if FM_STOCK_QUALITY_NAME_COUNT
    if (ref.instance == FM_SETTING_LIVE && on_ui_task())
        FM_StockSettingsExr2_qualityStockList(open);
#else
    (void)ref; (void)open;
#endif
}

static bool quality_setting_resumed(struct FM_SettingRef ref)
{
    return ref.instance == FM_SETTING_LIVE && quality_resumed();
}

static const struct FM_StockSettingBinding quality_binding = {
    .describe = quality_setting_describe, .read = quality_setting_read,
    .choice = quality_setting_choice, .apply = quality_setting_apply, .preview = quality_setting_preview,
    .cancel = quality_setting_cancel, .enroll = quality_setting_enroll, .shows = quality_setting_shows,
    .list = quality_setting_list, .resumed = quality_setting_resumed,
};

/* The display brightness and color levels. */
static unsigned int lcd_setting(enum FM_SettingId id)
{
#ifdef FM_STOCK_LEVEL_EVF_SETTING
    if (id == FM_Setting_EvfBrightness) return FM_STOCK_LEVEL_EVF_SETTING;
#endif
    if (id == FM_Setting_LcdBrightness) return LCD_BRIGHTNESS;
    return id == FM_Setting_LcdColor ? LCD_COLOR : 0;
}

static struct FM_SettingDescription lcd_setting_describe(const struct FM_StockSettings *provider,
    enum FM_SettingId id)
{
    (void)provider;
    if (!lcd_setting(id)) return (struct FM_SettingDescription){0};
    struct FM_SettingDescription result = readable_description();
    if (LCD_WRITES) {
        result.support[FM_SETTING_APPLY] = FM_SETTING_SUPPORTED;
        result.support[FM_SETTING_PREVIEW] = FM_SETTING_SUPPORTED;
    }
    result.value_forms = result.ordered_forms = FM_SETTING_VALUE_FORM(FM_SETTING_LCD_LEVEL);
    return result;
}

static enum FM_SettingReadResult lcd_setting_read(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref, enum FM_SettingReadContext mode, struct FM_SettingRead *out)
{
    if ((mode != FM_SETTING_UI_READ && mode != FM_SETTING_VALUE_READ) || !on_ui_task())
        return FM_SETTING_READ_DENIED;
    unsigned int setting = lcd_setting(ref.setting->id);
    if (!setting || ref.instance != FM_SETTING_LIVE) return FM_SETTING_READ_INVALID;
    uint32_t selected = lcd_current(setting);
    *out = (struct FM_SettingRead){.revision = lcd_revision, .choice_count = LCD_COUNT};
    if (selected != STOCK_UNAVAILABLE && selected < LCD_COUNT) {
        out->has_selected = true;
        out->selected = selected;
        out->availability = read_availability(provider, mode, setting, selected);
    }
    return FM_SETTING_READ_OK;
}

static enum FM_SettingReadResult lcd_setting_choice(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref, FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out,
    bool with_availability)
{
    if (!on_ui_task()) return FM_SETTING_READ_DENIED;
    unsigned int setting = lcd_setting(ref.setting->id);
    if (!setting || ref.instance != FM_SETTING_LIVE || index >= LCD_COUNT) return FM_SETTING_READ_INVALID;
    if (revision != lcd_revision) return FM_SETTING_READ_STALE;
    *out = (struct FM_SettingChoice){.key = (uint32_t)index,
        .value = {FM_SETTING_LCD_LEVEL, {.number = (int32_t)index - LCD_NEUTRAL}},
        .availability = choice_availability(with_availability, provider, setting, (uint32_t)index)};
    memcpy(out->presentation.caption.utf8, captions[index], strlen(captions[index]) + 1);
    return FM_SETTING_READ_OK;
}

static struct FM_SettingRequest lcd_setting_apply(struct FM_StockSettings *provider, struct FM_SettingRef ref,
    struct FM_SettingSelection selection)
{
    unsigned int setting = lcd_setting(ref.setting->id);
    if (!LCD_WRITES || !setting || ref.instance != FM_SETTING_LIVE)
        return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
    if (!lcd_apply(setting, selection.key)) return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    return settled(provider, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_PENDING);
}

static struct FM_SettingRequest lcd_setting_preview(struct FM_StockSettings *provider, enum FM_SettingId id,
    struct FM_SettingSelection selection, bool commit)
{
    unsigned int setting = lcd_setting(id);
    bool ok = commit ? lcd_apply(setting, selection.key) : lcd_preview(setting, selection.key);
    if (!ok) return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    if (commit) provider->preview = 0;
    return settled(provider, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED,
        commit ? FM_SETTING_SAVE_PENDING : FM_SETTING_SAVE_NONE);
}

static struct FM_SettingRequest lcd_setting_cancel(struct FM_StockSettings *provider, enum FM_SettingId id)
{
    if (!lcd_preview(lcd_setting(id), UINT32_MAX)) return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    provider->preview = 0;
    return settled(provider, FM_SETTING_COMMITTED, FM_SETTING_RESTORED, FM_SETTING_SAVE_PENDING);
}

static const struct FM_StockSettingBinding lcd_binding = {
    .describe = lcd_setting_describe, .read = lcd_setting_read,
    .choice = lcd_setting_choice, .apply = lcd_setting_apply, .preview = lcd_setting_preview,
    .cancel = lcd_setting_cancel,
};

/* The function buttons' assignments, one instance per button. */
static bool fn_ref(struct FM_SettingRef ref)
{
    return ref.instance == FM_SETTING_FUNCTION_BUTTON && ref.target && ref.target <= FN_BUTTONS;
}

static struct FM_SettingDescription fn_setting_describe(const struct FM_StockSettings *provider,
    enum FM_SettingId id)
{
    (void)provider; (void)id;
    if (!FN_BUTTONS) return (struct FM_SettingDescription){0};
    struct FM_SettingDescription result = readable_description();
    result.support[FM_SETTING_APPLY] = FM_SETTING_SUPPORTED;
    return result;
}

static struct FM_SettingDescription fn_setting_describe_ref(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref)
{
    return fn_ref(ref) ? fn_setting_describe(provider, ref.setting->id) : unsupported_description();
}

static enum FM_SettingReadResult fn_setting_read(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref, enum FM_SettingReadContext mode, struct FM_SettingRead *out)
{
    size_t count;
    FM_SettingRevision revision;
    if ((mode != FM_SETTING_UI_READ && mode != FM_SETTING_VALUE_READ) || !on_ui_task())
        return FM_SETTING_READ_DENIED;
    if (!fn_ref(ref) || !fn_inventory(ref.target - 1, &count, &revision)) return FM_SETTING_READ_INVALID;
    uint32_t selected = fn_current(ref.target - 1);
    *out = (struct FM_SettingRead){.revision = revision, .choice_count = count,
        .availability = {.requested_shown = true, .shown = true, .allowed = true},
        .unresolved = (provider->fn_unresolved & (1u << (ref.target - 1))) != 0};
    if (selected != STOCK_UNAVAILABLE && selected != UINT32_MAX) {
        out->has_selected = true; out->selected = selected;
    }
    return FM_SETTING_READ_OK;
}

static enum FM_SettingReadResult fn_setting_choice(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref, FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out,
    bool with_availability)
{
    size_t count;
    FM_SettingRevision current;
    uint32_t key;
    (void)provider; (void)with_availability;
    if (!on_ui_task()) return FM_SETTING_READ_DENIED;
    if (!fn_ref(ref) || !fn_inventory(ref.target - 1, &count, &current)) return FM_SETTING_READ_INVALID;
    if (current != revision) return FM_SETTING_READ_STALE;
    if (index >= count) return FM_SETTING_READ_INVALID;
    int status = fn_option(ref.target - 1, (unsigned int)index, &key);
    if (status < 0 || status > 3) return FM_SETTING_READ_INVALID;
    bool shown = status < 3;
    *out = (struct FM_SettingChoice){.key = key, .availability = {
        .requested_shown = shown, .shown = shown, .allowed = status < 2}};
    return FM_SETTING_READ_OK;
}

static struct FM_SettingRequest fn_setting_apply(struct FM_StockSettings *provider, struct FM_SettingRef ref,
    struct FM_SettingSelection selection)
{
    if (!fn_ref(ref)) return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
    unsigned int button = ref.target - 1;
    if (!fn_apply(button, selection.key)) return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    if (fn_current(button) != selection.key) {
        provider->fn_unresolved |= 1u << button;
        return settled(provider, FM_SETTING_FAILED, FM_SETTING_UNRESOLVED, FM_SETTING_SAVE_PENDING);
    }
    return settled(provider, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_PENDING);
}

static const struct FM_StockSettingBinding fn_binding = {
    .describe = fn_setting_describe, .describe_ref = fn_setting_describe_ref, .read = fn_setting_read,
    .choice = fn_setting_choice, .apply = fn_setting_apply,
};

/* The fixed guide list never changes revision. Its keys and readback are
 * the same as the named choices, without linking the other live settings. */
bool FM_StockSettingsReadGuide(const struct FM_StockSettings *settings, enum FM_FramingGuide *out)
{
    if (!GUIDE || !settings || !out || !on_ui_task()) return false;
    int index = key_index(guide_keys, GUIDE_COUNT, current_value(GUIDE));
    if (index < 0) return false;
    *out = (enum FM_FramingGuide)index;
    return true;
}

bool FM_StockSettingsCommitGuide(struct FM_StockSettings *settings, enum FM_FramingGuide guide)
{
    if (!GUIDE || !settings || (unsigned int)guide >= GUIDE_COUNT || !on_ui_task()) return false;
    uint32_t key = guide_keys[guide];
    if (!stock_allowed(stock_availability(GUIDE, current_value(GUIDE))) ||
        !stock_allowed(stock_availability(GUIDE, key)) || settings->preview)
        return false;
    apply_value(GUIDE, key);
    return current_value(GUIDE) == key;
}

/* Fixed, named live choices. Keep these independent of the banked settings
 * and profile tables so a menu or DRIVE caller links only this group. */
static struct FM_SettingDescription named_describe(const struct FM_StockSettings *provider,
    enum FM_SettingId id)
{
    (void)provider;
    struct FM_SettingDescription result = readable_description();
    result.support[FM_SETTING_APPLY] = FM_SETTING_SUPPORTED;
    result.value_forms = FM_SETTING_VALUE_FORM(FM_SETTING_NAME);
    if (id == FM_Setting_DigitalFocalLength) {
        result.support[FM_SETTING_RESTORE_PREFERENCE] = FM_SETTING_SUPPORTED;
        result.effective_read = true;
    }
    return result;
}

static uint32_t named_current(enum FM_SettingId id, unsigned int setting)
{
    if (id == FM_Setting_DigitalFocalLength) return tele_current();
    if (id == FM_Setting_FilmSimulationBracket) return bracket_current();
    if (id == FM_Setting_AdvancedMode) return advanced_current(setting);
    return current_value(setting);
}

static enum FM_SettingReadResult named_read(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref, enum FM_SettingReadContext mode, struct FM_SettingRead *out)
{
    if ((mode != FM_SETTING_UI_READ && mode != FM_SETTING_VALUE_READ) || !on_ui_task())
        return FM_SETTING_READ_DENIED;
    if (ref.instance != FM_SETTING_LIVE) return FM_SETTING_READ_INVALID;
    enum FM_SettingId id = ref.setting->id;
    const struct ChoiceTable *table = named_table(id);
    uint32_t selected = named_current(id, table->setting);
    *out = (struct FM_SettingRead){.revision = 1, .choice_count = table->count};
    if (key_index(table->keys, table->count, selected) >= 0) {
        out->has_selected = true;
        out->selected = selected;
    }
    if (id == FM_Setting_DigitalFocalLength) {
        out->unresolved = provider->tele_unresolved;
        /* Key 3 is stock's row-wide query. */
        if (out->has_selected) out->availability = read_availability(provider, mode, table->setting, 3);
        uint32_t effective = tele_effective();
        if (effective < table->count) {
            out->has_effective = true;
            out->effective = (struct FM_SettingValue){FM_SETTING_NAME, {.name = table->names[effective]}};
        }
    } else out->availability = read_availability(provider, mode, table->setting, selected);
    return FM_SETTING_READ_OK;
}

static enum FM_SettingReadResult named_choice(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref, FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out,
    bool with_availability)
{
    if (!on_ui_task()) return FM_SETTING_READ_DENIED;
    enum FM_SettingId id = ref.setting->id;
    if (ref.instance != FM_SETTING_LIVE) return FM_SETTING_READ_INVALID;
    if (revision != 1) return FM_SETTING_READ_STALE;
    const struct ChoiceTable *table = named_table(id);
    if (index >= table->count) return FM_SETTING_READ_INVALID;
    const char *name = table->names[index];
    uint32_t key = table->keys[index];
    *out = (struct FM_SettingChoice){.key = key, .saved_name = name,
        .value = {FM_SETTING_NAME, {.name = name}},
        .availability = choice_availability(with_availability, provider, table->setting, key)};
    if (id == FM_Setting_DigitalFocalLength) strcpy(out->presentation.caption.utf8, name);
    return FM_SETTING_READ_OK;
}

static struct FM_SettingRequest named_apply(struct FM_StockSettings *provider, struct FM_SettingRef ref,
    struct FM_SettingSelection selection)
{
    enum FM_SettingId id = ref.setting->id;
    unsigned int setting = named_table(id)->setting;
    if (id == FM_Setting_DigitalFocalLength) {
        if (!tele_apply(selection.key)) return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    } else apply_value(setting, selection.key);
    return verified(provider, named_current(id, setting) == selection.key,
        id == FM_Setting_DigitalFocalLength ? &provider->tele_unresolved : 0, FM_SETTING_UNCHANGED);
}

/* Reconciliation can run before the live menu and enrollment code is resident.
 * Share the body state with FM_StockSettingsBody without emitting its event. */
static struct FM_StockSettings body_settings;

static enum FM_SettingSyncResult restore_focal_length(struct FM_StockSettings *settings, uint32_t step)
{
    if (settings->preview || !tele_restore(step)) return FM_SETTING_SYNC_BUSY;
    if (tele_current() == step) return FM_SETTING_SYNC_COMMITTED;
    settings->tele_unresolved = true;
    return FM_SETTING_SYNC_FAILED;
}

enum FM_SettingSyncResult FM_StockSettingsRestoreFocalLength(unsigned int step)
{
    if (!TELE || step >= 3 || !on_ui_task() || body_settings.tele_unresolved) return FM_SETTING_SYNC_FAILED;
    return restore_focal_length(&body_settings, step);
}

static struct FM_SettingRequest named_restore(struct FM_StockSettings *provider,
    struct FM_SettingRef ref, struct FM_SettingSelection selection)
{
    if (ref.setting->id != FM_Setting_DigitalFocalLength || ref.instance != FM_SETTING_LIVE || !on_ui_task())
        return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
    enum FM_SettingSyncResult result = restore_focal_length(provider, selection.key);
    if (result == FM_SETTING_SYNC_BUSY) return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    return verified(provider, result == FM_SETTING_SYNC_COMMITTED, 0, FM_SETTING_UNCHANGED);
}

static const struct FM_StockSettingBinding named_binding = {
    .describe = named_describe, .read = named_read,
    .choice = named_choice, .apply = named_apply, .restore = named_restore,
};

/* Every other setting the body's facts name: profile scalars, stock choice
 * tables and the WHITE BALANCE, ISO and tone groups. */
static struct FM_SettingDescription general_setting_describe(const struct FM_StockSettings *provider,
    enum FM_SettingId id)
{
    (void)provider;
    struct FM_SettingDescription result = {0};
    const struct ChoiceTable *table = choice_table(id);
    const struct ProfileSetting *profile = profile_setting(id);
    if (profile) {
        result = unsupported_description();
        result.support[FM_SETTING_READ] = FM_SETTING_SUPPORTED;
        if (profile->count) {
            result.support[FM_SETTING_CHOICES] = FM_SETTING_SUPPORTED;
            if (profile->write != PROFILE_WRITE_NONE)
                result.support[FM_SETTING_APPLY] = FM_SETTING_SUPPORTED;
            result.value_forms = result.ordered_forms = FM_SETTING_VALUE_FORM(FM_SETTING_COUNT);
        }
        result.selected_read = true;
        return result;
    }
    if (!table && !native_setting(id)) return result;
    result = readable_description();
    /* Every setting the facts name has its stock apply or profile restore. */
    if (table || id == FM_Setting_ImageSize || id == FM_Setting_AspectRatio ||
        id == FM_Setting_WhiteBalance || id == FM_Setting_Iso || tone_index(id) >= 0 ||
        id == FM_Setting_IntervalCount)
        result.support[FM_SETTING_APPLY] = FM_SETTING_SUPPORTED;
    if (id == FM_Setting_Photometry) {
        result.support[FM_SETTING_APPLY] = FM_SETTING_SUPPORTED;
        result.support[FM_SETTING_EXTEND] = FM_SETTING_SUPPORTED;
        result.support[FM_SETTING_HIDE_CHOICES] = FM_SETTING_SUPPORTED;
    }
    if (id == FM_Setting_WhiteBalanceTemperature ||
        id == FM_Setting_WhiteBalanceRed || id == FM_Setting_WhiteBalanceBlue ||
        id == FM_Setting_Sharpness || id == FM_Setting_NoiseReduction ||
        id == FM_Setting_DynamicRange || id == FM_Setting_Iso || iso_auto_axis(id) >= 0 ||
        tone_index(id) >= 0 || id == FM_Setting_IntervalCount)
        result.support[FM_SETTING_RESTORE_PREFERENCE] = FM_SETTING_SUPPORTED;
    result.effective_read = id == FM_Setting_Photometry ||
        id == FM_Setting_WhiteBalance || id == FM_Setting_Iso;
    if (table || id == FM_Setting_ImageSize ||
        id == FM_Setting_WhiteBalance ||
        id == FM_Setting_DynamicRange || id == FM_Setting_Photometry)
        result.value_forms = FM_SETTING_VALUE_FORM(FM_SETTING_NAME);
    else if (id == FM_Setting_AspectRatio)
        result.value_forms = FM_SETTING_VALUE_FORM(FM_SETTING_ASPECT_RATIO);
    else if (id == FM_Setting_Iso) {
        result.value_forms = FM_SETTING_VALUE_FORM(FM_SETTING_NAME) | FM_SETTING_VALUE_FORM(FM_SETTING_SENSITIVITY);
        result.ordered_forms = FM_SETTING_VALUE_FORM(FM_SETTING_SENSITIVITY);
    } else if (iso_auto_axis(id) >= 0) {
        result.value_forms = FM_SETTING_VALUE_FORM(id == FM_Setting_IsoAutoMinimumShutter ?
            FM_SETTING_SHUTTER_SECONDS : FM_SETTING_SENSITIVITY);
    } else if (id == FM_Setting_WhiteBalanceTemperature)
        result.value_forms = result.ordered_forms = FM_SETTING_VALUE_FORM(FM_SETTING_KELVIN);
    else if (id == FM_Setting_WhiteBalanceRed || id == FM_Setting_WhiteBalanceBlue)
        result.value_forms = result.ordered_forms = FM_SETTING_VALUE_FORM(
            id == FM_Setting_WhiteBalanceRed ? FM_SETTING_WB_RED_SHIFT : FM_SETTING_WB_BLUE_SHIFT);
    else if (id == FM_Setting_IntervalCount) {
        result.value_forms = FM_SETTING_VALUE_FORM(FM_SETTING_COUNT) | FM_SETTING_VALUE_FORM(FM_SETTING_NAME);
        result.ordered_forms = FM_SETTING_VALUE_FORM(FM_SETTING_COUNT);
    }
    else if (id == FM_Setting_Sharpness || tone_index(id) >= 0)
        result.value_forms = result.ordered_forms = FM_SETTING_VALUE_FORM(FM_SETTING_STEP_TENTHS);
    else if (id == FM_Setting_NoiseReduction)
        result.value_forms = result.ordered_forms = FM_SETTING_VALUE_FORM(FM_SETTING_NOISE_REDUCTION_STEPS);
    return result;
}

static struct FM_SettingDescription general_setting_describe_ref(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref)
{
    enum FM_SettingId id = ref.setting->id;
    if (id == FM_Setting_DynamicRange && ref.instance == FM_SETTING_RECORD_MODE_BANK &&
        ref.target >= FM_SETTING_RECORD_BANK_STANDARD && ref.target <= FM_SETTING_RECORD_BANK_MULTIPLE_EXPOSURE)
        return general_setting_describe(provider, id);
    if (id == FM_Setting_Iso && ref.instance == FM_SETTING_RECORD_MODE_BANK &&
        ref.target >= FM_SETTING_RECORD_BANK_STANDARD && ref.target <= FM_SETTING_RECORD_BANK_PANORAMA) {
        struct FM_SettingDescription result = general_setting_describe(provider, id);
        result.effective_read = false;
        result.support[FM_SETTING_APPLY] = FM_SETTING_UNSUPPORTED;
        return result;
    }
    if (iso_auto_axis(id) >= 0 && (ref.instance == FM_SETTING_ISO_AUTO_PROFILE ||
        ref.instance == FM_SETTING_ISO_AUTO_RECORD_BANK)) return general_setting_describe(provider, id);
    if ((id == FM_Setting_WhiteBalanceRed || id == FM_Setting_WhiteBalanceBlue) &&
        ref.instance == FM_SETTING_WHITE_BALANCE_MODE) return general_setting_describe(provider, id);
    if (ref.instance == FM_SETTING_LIVE) return general_setting_describe(provider, id);
    return unsupported_description();
}

static enum FM_SettingReadResult general_setting_read(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref, enum FM_SettingReadContext mode, struct FM_SettingRead *out)
{
    enum FM_SettingId id = ref.setting->id;
    int profile_slot = profile_index(id);
    if (profile_slot >= 0) {
        const struct ProfileSetting *profile = &profile_settings[profile_slot];
        if (ref.instance != FM_SETTING_LIVE) return FM_SETTING_READ_INVALID;
        if (mode != FM_SETTING_UI_READ && mode != FM_SETTING_PUBLISHED_READ && mode != FM_SETTING_VALUE_READ)
            return FM_SETTING_READ_DENIED;
        if (mode != FM_SETTING_PUBLISHED_READ && !on_ui_task()) return FM_SETTING_READ_DENIED;
        uint32_t selected = profile_setting_current(profile->setting);
        *out = (struct FM_SettingRead){.revision = 1, .choice_count = profile->count,
            .availability = {.requested_shown = true, .shown = true, .allowed = true},
            .unresolved = (provider->profile_unresolved & (1u << profile_slot)) != 0};
        if (!profile->count || selected < profile->count) {
            out->has_selected = true;
            out->selected = selected;
        }
        return FM_SETTING_READ_OK;
    }
    if ((mode != FM_SETTING_UI_READ && mode != FM_SETTING_VALUE_READ) || !on_ui_task())
        return FM_SETTING_READ_DENIED;
    int auto_axis = iso_auto_axis(id);
    if (auto_axis >= 0) {
        unsigned int bank, profile;
        if (!iso_auto_coordinates(ref, &bank, &profile)) return FM_SETTING_READ_INVALID;
        unsigned int setting = iso_auto_fields[auto_axis][bank - 1][profile];
        uint32_t selected = profile_current(setting);
        size_t count = iso_auto_count(auto_axis);
        *out = (struct FM_SettingRead){.revision = (bank - 1) * 3 + profile + 1, .choice_count = count,
            .unresolved = provider->iso_auto_unresolved[auto_axis][bank - 1][profile]};
        if (selected < count) {
            out->has_selected = true;
            out->selected = selected;
            out->availability = read_availability(provider, mode, setting, selected);
        }
        return FM_SETTING_READ_OK;
    }
    bool dr = BANKED && id == FM_Setting_DynamicRange;
    bool iso = BANKED && id == FM_Setting_Iso;
    uint32_t bank = dr ? dr_bank(ref) : iso ? iso_bank(ref) : 0;
    if ((dr && (bank < 1 || bank > 2)) || (iso && (bank < 1 || bank > 3))) return FM_SETTING_READ_INVALID;
    const struct ChoiceTable *table = choice_table(id);
    unsigned int setting = dr ? dr_banks[bank - 1] : iso ? iso_banks[bank - 1] :
        table ? table->setting : native_setting(id);
    if (!setting || (!dr && !iso && ref.instance != FM_SETTING_LIVE &&
        !((id == FM_Setting_WhiteBalanceRed || id == FM_Setting_WhiteBalanceBlue) &&
          ref.instance == FM_SETTING_WHITE_BALANCE_MODE))) return FM_SETTING_READ_INVALID;
    if (table) {
        uint32_t selected = current_value(setting);
        *out = (struct FM_SettingRead){.revision = 1, .choice_count = table->count,
            .availability = read_availability(provider, mode, setting, selected)};
        if (key_index(table->keys, table->count, selected) >= 0) {
            out->has_selected = true;
            out->selected = selected;
        }
        return FM_SETTING_READ_OK;
    }
    if (id == FM_Setting_ImageSize || id == FM_Setting_AspectRatio) {
        bool size = id == FM_Setting_ImageSize;
        const uint32_t *keys = size ? size_keys : aspect_keys;
        size_t count = size ? sizeof size_keys / sizeof size_keys[0] : sizeof aspect_keys / sizeof aspect_keys[0];
        uint32_t selected = current_value(setting);
        *out = (struct FM_SettingRead){.revision = 1, .choice_count = count,
            .availability = read_availability(provider, mode, setting, selected),
            .unresolved = size ? provider->size_unresolved : provider->aspect_unresolved};
        if (key_index(keys, count, selected) >= 0) {
            out->has_selected = true;
            out->selected = selected;
        }
        return FM_SETTING_READ_OK;
    }
    if (id == FM_Setting_IntervalCount) {
        uint32_t selected_count = interval_count_current(setting);
        *out = (struct FM_SettingRead){.revision = 1, .choice_count = INTERVAL_CHOICE_COUNT,
            .unresolved = provider->interval_count_unresolved,
            .availability = read_availability(provider, mode, setting, 1)};
        if ((selected_count >= 1 && selected_count <= INTERVAL_STOCK_MAX) || selected_count == INTERVAL_UNLIMITED) {
            out->has_selected = true;
            out->selected = selected_count;
        }
        return FM_SETTING_READ_OK;
    }
    bool photometry = id == FM_Setting_Photometry;
    bool wb = id == FM_Setting_WhiteBalance;
    bool kelvin = id == FM_Setting_WhiteBalanceTemperature;
    bool shift = id == FM_Setting_WhiteBalanceRed || id == FM_Setting_WhiteBalanceBlue;
    bool sharpness = id == FM_Setting_Sharpness;
    bool nr = id == FM_Setting_NoiseReduction;
    int tone = tone_index(id);
    uint32_t mode_key = shift ? shift_mode_of(ref) : 0;
    if (shift && mode_key >= 11) return FM_SETTING_READ_INVALID;
    uint32_t selected = shift ? shift_current(setting, mode_key) : profile_current(setting);
    size_t count = photometry ? 3 + provider->photometry_extra_count :
        wb ? WB_COUNT : kelvin ? sizeof kelvins / sizeof kelvins[0] : shift ? 19 :
        sharpness || nr || tone >= 0 ? 5 : dr ? 4 : iso ? 26 : 0;
    *out = (struct FM_SettingRead){.revision = photometry ? 1 + provider->photometry_extra_count :
            shift ? 1 + mode_key : dr || iso ? bank : 1,
        .choice_count = count,
        .unresolved = photometry ? provider->photometry_unresolved : wb ? provider->wb_unresolved :
            kelvin ? provider->kelvin_unresolved :
            shift ? provider->shift_unresolved[id == FM_Setting_WhiteBalanceBlue] :
            sharpness ? provider->sharpness_unresolved : nr ? provider->nr_unresolved :
            tone >= 0 ? provider->tone_unresolved[tone] : dr ? provider->dr_unresolved[bank - 1] :
            iso && provider->iso_unresolved[bank - 1]};
    /* Tone rows answer availability for their row key, as stock's row query
     * does; each choice still answers its own key. */
    if (tone >= 0) out->availability = read_availability(provider, mode, setting, 5);
    bool known = iso ? selected == 0 || (selected >= 6 && selected <= 30) : selected < count;
    if (photometry) {
        known = selected < 3;
        for (unsigned int i = 0; i < provider->photometry_extra_count; ++i)
            if (provider->photometry_extra[i].key == selected) known = true;
    }
    /* Stock reserves WB key 11 for row-wide queries. */
    if (photometry) {
        unsigned int row_key = 3;
        for (unsigned int i = 0; i < provider->photometry_extra_count; ++i)
            if (provider->photometry_extra[i].key == 4) row_key = 5;
        if (mode != FM_SETTING_VALUE_READ)
            out->availability = stock_status(stock_availability(setting, row_key));
    }
    if (wb) out->availability = read_availability(provider, mode, setting, 11);
    bool iso_picker = iso && ref.instance == FM_SETTING_LIVE;
    if (iso_picker) out->availability = read_availability(provider, mode, ISO_PICKER, 31);
    if (selected != STOCK_UNAVAILABLE && known) {
        out->has_selected = true;
        out->selected = selected;
        if (tone < 0 && !photometry && !wb && !iso_picker)
            out->availability = read_availability(provider, mode, setting, selected);
    }
    /* A tone row carries the selected choice's value; a row build then does
     * not enumerate the choices, each of which asks stock availability. */
    if (tone >= 0 && out->has_selected)
        out->has_effective = FM_StockSettingsExr2_catalogValue(id, selected, &out->effective);
    if (photometry) {
        uint32_t effective = current_value(setting);
        out->has_effective_key = true;
        out->effective_key = effective;
        out->has_effective = FM_StockSettingsExr2_catalogValue(id, effective, &out->effective);
        for (unsigned int i = 0; i < provider->photometry_extra_count; ++i)
            if (provider->photometry_extra[i].key == effective) {
                out->has_effective = true;
                out->effective = provider->photometry_extra[i].value;
            }
    }
    if (wb) {
        uint32_t effective = current_value(setting);
        out->has_effective_key = true;
        out->effective_key = effective;
        if (effective < WB_COUNT) {
            out->has_effective = true;
            out->effective = (struct FM_SettingValue){FM_SETTING_NAME, {.name = wb_names[effective]}};
        }
    }
    if (iso_picker) {
        out->has_effective_key = true;
        out->effective_key = iso_effective();
    }
    return FM_SETTING_READ_OK;
}

static enum FM_SettingReadResult general_setting_choice(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref, FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out,
    bool with_availability)
{
    enum FM_SettingId id = ref.setting->id;
    const struct ProfileSetting *profile = profile_setting(id);
    if (profile) {
        if (!on_ui_task()) return FM_SETTING_READ_DENIED;
        if (revision != 1) return FM_SETTING_READ_STALE;
        if (!profile->count || index >= profile->count) return FM_SETTING_READ_INVALID;
        *out = (struct FM_SettingChoice){.key = (uint32_t)index,
            .value = {FM_SETTING_COUNT, {.number = (int32_t)index}},
            .availability = {.requested_shown = true, .shown = true, .allowed = true}};
        return FM_SETTING_READ_OK;
    }
    if (!on_ui_task()) return FM_SETTING_READ_DENIED;
    int auto_axis = iso_auto_axis(id);
    if (auto_axis >= 0) {
        unsigned int bank, profile_number;
        if (!iso_auto_coordinates(ref, &bank, &profile_number)) return FM_SETTING_READ_INVALID;
        if (revision != (bank - 1) * 3 + profile_number + 1) return FM_SETTING_READ_STALE;
        if (index >= iso_auto_count(auto_axis)) return FM_SETTING_READ_INVALID;
        unsigned int setting = iso_auto_fields[auto_axis][bank - 1][profile_number];
        *out = (struct FM_SettingChoice){.key = (uint32_t)index,
            .availability = choice_availability(with_availability, provider, setting, (uint32_t)index)};
        (void)FM_StockSettingsExr2_catalogValue(id, (uint32_t)index, &out->value);
        return FM_SETTING_READ_OK;
    }
    bool dr = BANKED && id == FM_Setting_DynamicRange;
    bool iso = BANKED && id == FM_Setting_Iso;
    uint32_t bank = dr ? dr_bank(ref) : iso ? iso_bank(ref) : 0;
    if ((dr && (bank < 1 || bank > 2)) || (iso && (bank < 1 || bank > 3))) return FM_SETTING_READ_INVALID;
    const struct ChoiceTable *table = choice_table(id);
    unsigned int setting = dr ? dr_banks[bank - 1] : iso ? iso_banks[bank - 1] :
        table ? table->setting : native_setting(id);
    if (!setting || (!dr && !iso && ref.instance != FM_SETTING_LIVE &&
        !((id == FM_Setting_WhiteBalanceRed || id == FM_Setting_WhiteBalanceBlue) &&
          ref.instance == FM_SETTING_WHITE_BALANCE_MODE))) return FM_SETTING_READ_INVALID;
    if (table) {
        if (revision != 1) return FM_SETTING_READ_STALE;
        if (index >= table->count) return FM_SETTING_READ_INVALID;
        *out = (struct FM_SettingChoice){.key = table->keys[index], .value = {FM_SETTING_NAME,
            {.name = table->names[index]}},
            .availability = choice_availability(with_availability, provider, setting, table->keys[index]),
            .presentation = {.caption = {.resource = table->captions ? table->captions[index] : 0}}};
        return FM_SETTING_READ_OK;
    }
    if (id == FM_Setting_ImageSize || id == FM_Setting_AspectRatio) {
        bool size = id == FM_Setting_ImageSize;
        const uint32_t *keys = size ? size_keys : aspect_keys;
        size_t count = size ? sizeof size_keys / sizeof size_keys[0] : sizeof aspect_keys / sizeof aspect_keys[0];
        if (revision != 1) return FM_SETTING_READ_STALE;
        if (index >= count) return FM_SETTING_READ_INVALID;
        uint32_t key = keys[index];
        if (size)
            *out = (struct FM_SettingChoice){.key = key, .saved_name = size_names[index],
                .value = {FM_SETTING_NAME, {.name = size_names[index]}},
                .availability = choice_availability(with_availability, provider, setting, key)};
        else
            *out = (struct FM_SettingChoice){.key = key, .saved_name = aspect_names[index],
                .value = {FM_SETTING_ASPECT_RATIO, {.fraction = {
                    aspect_dimensions[index].width, aspect_dimensions[index].height}}},
                .availability = choice_availability(with_availability, provider, setting, key)};
        return FM_SETTING_READ_OK;
    }
    if (id == FM_Setting_IntervalCount) {
        uint32_t key;
        if (revision != 1) return FM_SETTING_READ_STALE;
        if (index >= INTERVAL_CHOICE_COUNT) return FM_SETTING_READ_INVALID;
        key = index < INTERVAL_STOCK_MAX ? INTERVAL_STOCK_MAX - (uint32_t)index : INTERVAL_UNLIMITED;
        *out = (struct FM_SettingChoice){.key = key,
            .availability = choice_availability(with_availability, provider, setting, 1)};
        if (key == INTERVAL_UNLIMITED) {
            out->saved_name = "unlimited";
            out->value = (struct FM_SettingValue){FM_SETTING_NAME, {.name = "unlimited"}};
        } else out->value = (struct FM_SettingValue){FM_SETTING_COUNT, {.number = (int32_t)key}};
        return FM_SETTING_READ_OK;
    }
    bool photometry = id == FM_Setting_Photometry;
    bool wb = id == FM_Setting_WhiteBalance;
    bool kelvin = id == FM_Setting_WhiteBalanceTemperature;
    bool shift = id == FM_Setting_WhiteBalanceRed || id == FM_Setting_WhiteBalanceBlue;
    bool sharpness = id == FM_Setting_Sharpness;
    bool nr = id == FM_Setting_NoiseReduction;
    int tone = tone_index(id);
    if (index >= (photometry ? 3 + provider->photometry_extra_count :
            wb ? WB_COUNT : kelvin ? sizeof kelvins / sizeof kelvins[0] : shift ? 19 :
            sharpness || nr || tone >= 0 ? 5 : dr ? 4 : iso ? 26 : 0))
        return FM_SETTING_READ_INVALID;
    uint32_t mode_key = shift ? shift_mode_of(ref) : 0;
    if (shift && mode_key >= 11) return FM_SETTING_READ_INVALID;
    if (revision != (photometry ? 1 + provider->photometry_extra_count :
            shift ? 1 + mode_key : dr || iso ? bank : 1))
        return FM_SETTING_READ_STALE;
    if (iso) {
        uint32_t key = index ? (uint32_t)index + 5 : 0;
        unsigned int availability_setting = ref.instance == FM_SETTING_LIVE ? ISO_PICKER : setting;
        *out = (struct FM_SettingChoice){.key = key,
            .availability = choice_availability(with_availability, provider, availability_setting, key)};
        if (!index)
            out->saved_name = "auto";
        else if (index > sizeof iso_values / sizeof iso_values[0])
            out->saved_name = iso_auto_names[index - 1 - sizeof iso_values / sizeof iso_values[0]];
        (void)FM_StockSettingsExr2_catalogValue(id, key, &out->value);
        return FM_SETTING_READ_OK;
    }
    if (dr || sharpness || tone >= 0 || nr || shift || kelvin) {
        *out = (struct FM_SettingChoice){.key = (uint32_t)index, .saved_name = dr ? dr_names[index] : 0,
            .availability = choice_availability(with_availability, provider, setting, (uint32_t)index)};
        (void)FM_StockSettingsExr2_catalogValue(id, (uint32_t)index, &out->value);
        return FM_SETTING_READ_OK;
    }
    if (photometry) {
        if (index >= 3) {
            *out = provider->photometry_extra[index - 3];
            out->availability = with_availability ? photometry_availability(provider, out->key) :
                (struct FM_SettingAvailability){0};
            return FM_SETTING_READ_OK;
        }
        *out = (struct FM_SettingChoice){.key = (uint32_t)index, .saved_name = photometry_names[index],
            .availability = choice_availability(with_availability, provider, setting, (uint32_t)index)};
        (void)FM_StockSettingsExr2_catalogValue(id, (uint32_t)index, &out->value);
        return FM_SETTING_READ_OK;
    }
    if (wb) {
        *out = (struct FM_SettingChoice){.key = (uint32_t)index, .saved_name = wb_names[index],
            .availability = choice_availability(with_availability, provider, setting, (uint32_t)index)};
        (void)FM_StockSettingsExr2_catalogValue(id, (uint32_t)index, &out->value);
        return FM_SETTING_READ_OK;
    }
    return FM_SETTING_READ_INVALID;
}

static struct FM_SettingRequest general_setting_apply(struct FM_StockSettings *provider, struct FM_SettingRef ref,
    struct FM_SettingSelection selection)
{
    enum FM_SettingId id = ref.setting->id;
    int profile_slot = profile_index(id);
    if (profile_slot >= 0) {
        const struct ProfileSetting *profile = &profile_settings[profile_slot];
        if (ref.instance != FM_SETTING_LIVE)
            return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
        if (profile->write == PROFILE_WRITE_NONE || !profile->count)
            return refused(FM_SETTING_REJECTED, FM_SETTING_OPERATION_UNSUPPORTED);
        if (selection.key >= profile->count)
            return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_CHOICE);
        if (!profile_setting_write(profile->setting, selection.key, profile->write))
            return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
        if (profile_setting_current(profile->setting) != selection.key) {
            provider->profile_unresolved |= 1u << profile_slot;
            return settled(provider, FM_SETTING_FAILED, FM_SETTING_UNRESOLVED, FM_SETTING_SAVE_PENDING);
        }
        return settled(provider, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_PENDING);
    }
    const struct ChoiceTable *table = choice_table(id);
    if (table) {
        if (ref.instance != FM_SETTING_LIVE)
            return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
        if (key_index(table->keys, table->count, selection.key) < 0)
            return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_CHOICE);
        apply_value(table->setting, selection.key);
        return verified(provider, current_value(table->setting) == selection.key, 0, FM_SETTING_UNCHANGED);
    }
    if (BANKED && id == FM_Setting_Iso && ref.instance == FM_SETTING_LIVE) {
        apply_value(ISO_PICKER, selection.key);
        if (iso_effective() != selection.key) {
            uint32_t bank = iso_bank(ref);
            if (bank >= 1 && bank <= 3) provider->iso_unresolved[bank - 1] = true;
            return settled(provider, FM_SETTING_FAILED, FM_SETTING_UNRESOLVED, FM_SETTING_SAVE_PENDING);
        }
        return settled(provider, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_PENDING);
    }
    if (PHOTOMETRY && id == FM_Setting_Photometry) {
        apply_value(PHOTOMETRY, selection.key);
        return verified(provider, profile_current(PHOTOMETRY) == selection.key, &provider->photometry_unresolved,
            FM_SETTING_UNCHANGED);
    }
    if (WB && id == FM_Setting_WhiteBalance) {
        apply_value(WB, selection.key);
        return verified(provider, profile_current(WB) == selection.key, &provider->wb_unresolved,
            FM_SETTING_UNCHANGED);
    }
    int tone = tone_index(id);
    if (tone >= 0) {
        apply_value(tones[tone], selection.key);
        return verified(provider, profile_current(tones[tone]) == selection.key, &provider->tone_unresolved[tone],
            FM_SETTING_UNCHANGED);
    }
    if ((SIZE_SETTING && id == FM_Setting_ImageSize) || (ASPECT_SETTING && id == FM_Setting_AspectRatio)) {
        bool size = id == FM_Setting_ImageSize;
        unsigned int setting = native_setting(id);
        apply_value(setting, selection.key);
        return verified(provider, current_value(setting) == selection.key,
            size ? &provider->size_unresolved : &provider->aspect_unresolved, FM_SETTING_UNCHANGED);
    }
    if (INTERVAL_COUNT_SETTING && id == FM_Setting_IntervalCount) {
        apply_value(INTERVAL_COUNT_SETTING, selection.key);
        return verified(provider, interval_count_current(INTERVAL_COUNT_SETTING) == selection.key,
            &provider->interval_count_unresolved, FM_SETTING_UNCHANGED);
    }
    return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
}

static struct FM_SettingRequest general_setting_restore(struct FM_StockSettings *provider,
    struct FM_SettingRef ref, struct FM_SettingSelection selection)
{
    enum FM_SettingId id = ref.setting->id;
    if ((id != FM_Setting_WhiteBalanceTemperature &&
            id != FM_Setting_WhiteBalanceRed && id != FM_Setting_WhiteBalanceBlue &&
            id != FM_Setting_Sharpness && id != FM_Setting_NoiseReduction && tone_index(id) < 0 &&
            id != FM_Setting_DynamicRange && id != FM_Setting_Iso &&
            id != FM_Setting_IntervalCount && iso_auto_axis(id) < 0) ||
        (ref.instance != FM_SETTING_LIVE && !((id == FM_Setting_DynamicRange || id == FM_Setting_Iso) &&
            ref.instance == FM_SETTING_RECORD_MODE_BANK) && !(iso_auto_axis(id) >= 0 &&
            (ref.instance == FM_SETTING_ISO_AUTO_PROFILE || ref.instance == FM_SETTING_ISO_AUTO_RECORD_BANK)) &&
            !((id == FM_Setting_WhiteBalanceRed || id == FM_Setting_WhiteBalanceBlue) &&
              ref.instance == FM_SETTING_WHITE_BALANCE_MODE)) ||
        !on_ui_task())
        return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
    if (provider->preview) return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    int auto_axis = iso_auto_axis(id);
    if (auto_axis >= 0) {
        unsigned int bank, profile;
        if (!iso_auto_coordinates(ref, &bank, &profile) || selection.revision != (bank - 1) * 3 + profile + 1)
            return refused(FM_SETTING_REJECTED, FM_SETTING_STALE_REVISION);
        unsigned int setting = iso_auto_fields[auto_axis][bank - 1][profile];
        if (!profile_restore(setting, selection.key)) return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
        return verified(provider, profile_current(setting) == selection.key,
            &provider->iso_auto_unresolved[auto_axis][bank - 1][profile], FM_SETTING_UNCHANGED);
    }
    if (BANKED && (id == FM_Setting_Iso || id == FM_Setting_DynamicRange)) {
        bool iso = id == FM_Setting_Iso;
        uint32_t bank = iso ? iso_bank(ref) : dr_bank(ref);
        if (bank < 1 || bank > (iso ? 3u : 2u) || bank != selection.revision)
            return refused(FM_SETTING_REJECTED, FM_SETTING_STALE_REVISION);
        unsigned int setting = iso ? iso_banks[bank - 1] : dr_banks[bank - 1];
        if (!profile_restore(setting, selection.key)) return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
        return verified(provider, profile_current(setting) == selection.key,
            iso ? &provider->iso_unresolved[bank - 1] : &provider->dr_unresolved[bank - 1], FM_SETTING_UNCHANGED);
    }
    if (INTERVAL_COUNT_SETTING && id == FM_Setting_IntervalCount) {
        if (selection.revision != 1) return refused(FM_SETTING_REJECTED, FM_SETTING_STALE_REVISION);
        if (!interval_count_restore(INTERVAL_COUNT_SETTING, selection.key))
            return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
        return verified(provider, interval_count_current(INTERVAL_COUNT_SETTING) == selection.key,
            &provider->interval_count_unresolved, FM_SETTING_UNCHANGED);
    }
    if (BANKED && (id == FM_Setting_WhiteBalanceRed || id == FM_Setting_WhiteBalanceBlue)) {
        unsigned int setting = native_setting(id);
        uint32_t mode = shift_mode_of(ref);
        if (mode >= 11 || selection.revision != 1 + mode)
            return refused(FM_SETTING_REJECTED, FM_SETTING_STALE_REVISION);
        if (!shift_restore(setting, mode, selection.key)) return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
        return verified(provider, shift_current(setting, mode) == selection.key,
            &provider->shift_unresolved[id == FM_Setting_WhiteBalanceBlue], FM_SETTING_UNCHANGED);
    }
    int tone = tone_index(id);
    bool *unresolved = tone >= 0 ? &provider->tone_unresolved[tone] :
        id == FM_Setting_NoiseReduction ? &provider->nr_unresolved :
        id == FM_Setting_Sharpness ? &provider->sharpness_unresolved :
        id == FM_Setting_WhiteBalanceTemperature ? &provider->kelvin_unresolved : 0;
    if (unresolved) {
        unsigned int setting = native_setting(id);
        if (!setting || !profile_restore(setting, selection.key))
            return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
        return verified(provider, profile_current(setting) == selection.key, unresolved, FM_SETTING_UNCHANGED);
    }
    return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
}

static enum FM_SettingReason general_setting_enroll(struct FM_StockSettings *provider, struct FM_SettingRef ref,
    const struct FM_SettingChoice *entry)
{
    if (PHOTOMETRY && ref.setting->id == FM_Setting_Photometry && ref.instance == FM_SETTING_LIVE && on_ui_task())
        return enroll_photometry(provider, entry);
    return FM_SETTING_INVALID_REFERENCE;
}

static enum FM_SettingReason general_setting_rule(struct FM_StockSettings *provider, struct FM_SettingRef ref,
    const struct FM_SettingRuleRequest *request)
{
    if (!PHOTOMETRY || !on_ui_task() || ref.setting->id != FM_Setting_Photometry ||
        ref.instance != FM_SETTING_LIVE || !request->choice_only) return FM_SETTING_INVALID_REFERENCE;
    if (request->rule != FM_SETTING_HIDE) return FM_SETTING_OPERATION_UNSUPPORTED;
    if (request->selection.revision != 1 + provider->photometry_extra_count) return FM_SETTING_STALE_REVISION;
    for (unsigned int i = 0; i < provider->photometry_extra_count; ++i) {
        if (provider->photometry_extra[i].key != request->selection.key) continue;
        if (provider->photometry_hide_owner[i] && provider->photometry_hide_owner[i] != request->owner)
            return FM_SETTING_BUSY;
        provider->photometry_hide_owner[i] = request->active ? request->owner : 0;
        return FM_SETTING_REASON_NONE;
    }
    return FM_SETTING_INVALID_CHOICE;
}

static const struct FM_StockSettingBinding general_binding = {
    .describe = general_setting_describe, .describe_ref = general_setting_describe_ref,
    .read = general_setting_read, .choice = general_setting_choice, .apply = general_setting_apply,
    .restore = general_setting_restore, .enroll = general_setting_enroll, .rule = general_setting_rule,
};

FM_STOCK_SETTING_DEFINE(FilmSimulation, 0)
FM_STOCK_SETTING_DEFINE(WhiteBalance, &general_binding)
FM_STOCK_SETTING_DEFINE(WhiteBalanceRed, &general_binding)
FM_STOCK_SETTING_DEFINE(WhiteBalanceBlue, &general_binding)
FM_STOCK_SETTING_DEFINE(WhiteBalanceTemperature, &general_binding)
FM_STOCK_SETTING_DEFINE(DynamicRange, &general_binding)
FM_STOCK_SETTING_DEFINE(HighlightTone, &general_binding)
FM_STOCK_SETTING_DEFINE(ShadowTone, &general_binding)
FM_STOCK_SETTING_DEFINE(Color, &general_binding)
FM_STOCK_SETTING_DEFINE(Sharpness, &general_binding)
FM_STOCK_SETTING_DEFINE(NoiseReduction, &general_binding)
FM_STOCK_SETTING_DEFINE(ExposureCompensation, 0)
FM_STOCK_SETTING_DEFINE(Iso, &general_binding)
FM_STOCK_SETTING_DEFINE(IsoAutoBase, &general_binding)
FM_STOCK_SETTING_DEFINE(IsoAutoMaximum, &general_binding)
FM_STOCK_SETTING_DEFINE(IsoAutoMinimumShutter, &general_binding)
FM_STOCK_SETTING_DEFINE(ImageQuality, &quality_binding)
FM_STOCK_SETTING_DEFINE(ImageSize, &general_binding)
FM_STOCK_SETTING_DEFINE(AspectRatio, &general_binding)
FM_STOCK_SETTING_DEFINE(RawRecording, 0)
FM_STOCK_SETTING_DEFINE(FocusMode, 0)
FM_STOCK_SETTING_DEFINE(Photometry, &general_binding)
FM_STOCK_SETTING_DEFINE(Drive, &drive_binding)
FM_STOCK_SETTING_DEFINE(AdvancedMode, ADVANCED ? &named_binding : 0)
FM_STOCK_SETTING_DEFINE(FilmSimulationBracket, BRACKET ? &named_binding : 0)
FM_STOCK_SETTING_DEFINE(IntervalCount, &general_binding)
FM_STOCK_SETTING_DEFINE(IntervalSeconds, &general_binding)
FM_STOCK_SETTING_DEFINE(ColorChrome, 0)
FM_STOCK_SETTING_DEFINE(GrainEffect, 0)
FM_STOCK_SETTING_DEFINE(StillSdCardSlot, 0)
FM_STOCK_SETTING_DEFINE(MovieSdCardSlot, 0)
FM_STOCK_SETTING_DEFINE(ShutterType, 0)
FM_STOCK_SETTING_DEFINE(FnAssignment, &fn_binding)
FM_STOCK_SETTING_DEFINE(Clarity, 0)
FM_STOCK_SETTING_DEFINE(Heif, 0)
FM_STOCK_SETTING_DEFINE(ColorChromeBlue, 0)
FM_STOCK_SETTING_DEFINE(MfAssist, 0)
FM_STOCK_SETTING_DEFINE(DigitalFocalLength, TELE ? &named_binding : 0)
FM_STOCK_SETTING_DEFINE(ToneCurve, 0)
FM_STOCK_SETTING_DEFINE(FramingGuideline, GUIDE ? &named_binding : 0)
FM_STOCK_SETTING_DEFINE(LcdBrightness, &lcd_binding)
FM_STOCK_SETTING_DEFINE(EvfBrightness, &lcd_binding)
FM_STOCK_SETTING_DEFINE(LcdColor, &lcd_binding)
FM_STOCK_SETTING_DEFINE(AeAfLockMode, &general_binding)
FM_STOCK_SETTING_DEFINE(AeAfLockButton, &general_binding)
FM_STOCK_SETTING_DEFINE(ScenePosition, &general_binding)
FM_STOCK_SETTING_DEFINE(LongExposureNoiseReduction, &general_binding)
FM_STOCK_SETTING_DEFINE(Lmo, &general_binding)
FM_STOCK_SETTING_DEFINE(WithoutLens, &general_binding)
FM_STOCK_SETTING_DEFINE(Aperture, &general_binding)
FM_STOCK_SETTING_DEFINE(AeBracketStep, &general_binding)
FM_STOCK_SETTING_DEFINE(DateFormat, &general_binding)
FM_STOCK_SETTING_DEFINE(ClockSet, &general_binding)
FM_STOCK_SETTING_DEFINE(TimeDifferenceZone, &general_binding)
FM_STOCK_SETTING_DEFINE(TimeDifferenceSign, &general_binding)
FM_STOCK_SETTING_DEFINE(TimeDifferenceHours, &general_binding)
FM_STOCK_SETTING_DEFINE(TimeDifferenceQuarterHours, &general_binding)
FM_STOCK_SETTING_DEFINE(IntervalHours, &general_binding)
FM_STOCK_SETTING_DEFINE(IntervalMinutes, &general_binding)
FM_STOCK_SETTING_DEFINE(IntervalStartHours, &general_binding)
FM_STOCK_SETTING_DEFINE(IntervalStartMinutes, &general_binding)
FM_STOCK_SETTING_DEFINE(IntervalStatus, &general_binding)
FM_STOCK_SETTING_DEFINE(IntervalRunCount, &general_binding)
FM_STOCK_SETTING_DEFINE(FnCrossKey, &general_binding)

/* ---- The provider: each operation goes to the setting's binding. ---- */

static inline struct FM_SettingDescription describe_setting(const struct FM_StockSettings *provider,
    const struct FM_StockSetting *setting)
{
    return setting->binding ? setting->binding->describe(provider, setting->id) : (struct FM_SettingDescription){0};
}

struct FM_SettingDescription FM_StockSettings_providerDescribe(const struct FM_StockSettings *provider,
    const struct FM_StockSetting *setting)
{
    return describe_setting(provider, setting);
}

struct FM_SettingDescription FM_StockSettings_providerDescribeRef(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref)
{
    const struct FM_StockSettingBinding *binding = ref.setting->binding;
    if (binding && binding->describe_ref) return binding->describe_ref(provider, ref);
    if (ref.instance != FM_SETTING_LIVE) return unsupported_description();
    return describe_setting(provider, ref.setting);
}

enum FM_SettingReadResult FM_StockSettings_providerRead(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref, enum FM_SettingReadContext mode, struct FM_SettingRead *out)
{
    const struct FM_StockSettingBinding *binding = ref.setting->binding;
    return binding ? binding->read(provider, ref, mode, out) : FM_SETTING_READ_INVALID;
}

enum FM_SettingReadResult FM_StockSettings_providerChoice(const struct FM_StockSettings *provider,
    struct FM_SettingRef ref, FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out,
    bool with_availability)
{
    const struct FM_StockSettingBinding *binding = ref.setting->binding;
    return binding ? binding->choice(provider, ref, revision, index, out, with_availability) :
        FM_SETTING_READ_INVALID;
}

struct FM_SettingRequest FM_StockSettings_providerApply(struct FM_StockSettings *provider, struct FM_SettingRef ref,
    struct FM_SettingSelection selection)
{
    const struct FM_StockSettingBinding *binding = ref.setting->binding;
    if (!on_ui_task()) return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
    if (provider->preview) return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    return binding && binding->apply ? binding->apply(provider, ref, selection) :
        refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
}

struct FM_SettingRequest FM_StockSettings_providerRestorePreference(struct FM_StockSettings *provider,
    struct FM_SettingRef ref, struct FM_SettingSelection selection)
{
    const struct FM_StockSettingBinding *binding = ref.setting->binding;
    return binding && binding->restore ? binding->restore(provider, ref, selection) :
        refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
}

enum FM_SettingReason FM_StockSettings_providerEnroll(struct FM_StockSettings *provider, struct FM_SettingRef ref,
    FM_SettingOwner owner, const struct FM_SettingChoice *entry)
{
    const struct FM_StockSettingBinding *binding = ref.setting->binding;
    (void)owner;
    return binding && binding->enroll ? binding->enroll(provider, ref, entry) : FM_SETTING_INVALID_REFERENCE;
}

enum FM_SettingReason FM_StockSettings_providerRule(struct FM_StockSettings *provider, struct FM_SettingRef ref,
    const struct FM_SettingRuleRequest *request)
{
    const struct FM_StockSettingBinding *binding = ref.setting->binding;
    return binding && binding->rule ? binding->rule(provider, ref, request) : FM_SETTING_INVALID_REFERENCE;
}

enum FM_SettingReason FM_StockSettings_providerRelabel(struct FM_StockSettings *provider, struct FM_SettingRef ref,
    struct FM_SettingSelection selection, const struct FM_SettingPresentation *presentation)
{
    (void)provider; (void)ref; (void)selection; (void)presentation;
    return FM_SETTING_OPERATION_UNSUPPORTED;
}

struct FM_SettingRequest FM_StockSettings_providerBeginPreview(struct FM_StockSettings *provider,
    struct FM_SettingRef ref, FM_SettingPreview *session)
{
    const struct FM_StockSettingBinding *binding = ref.setting->binding;
    struct FM_SettingRead current;
    if (!session || !binding || !binding->preview || ref.instance != FM_SETTING_LIVE ||
        binding->read(provider, ref, FM_SETTING_UI_READ, &current) != FM_SETTING_READ_OK ||
        !current.has_selected)
        return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
    if (provider->preview) return refused(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    if (current.unresolved) return refused(FM_SETTING_REFUSED, FM_SETTING_GROUP_UNRESOLVED);
    /* A native list can resume the just-canceled preview. Preserve the
     * original opening value when the overlay takes ownership again. */
    if (!binding->resumed || !binding->resumed(ref))
        provider->preview_opening = current.selected;
    provider->preview_setting = ref.setting;
    provider->preview = ++provider->next_preview;
    if (!provider->preview) provider->preview = ++provider->next_preview;
    *session = provider->preview;
    return settled(provider, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
}

struct FM_SettingRequest FM_StockSettings_providerPreview(struct FM_StockSettings *provider,
    FM_SettingPreview session, struct FM_SettingSelection selection, bool commit)
{
    struct FM_SettingChoice selected;
    if (!session || session != provider->preview)
        return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
    const struct FM_StockSetting *setting = provider->preview_setting;
    struct FM_SettingRef ref = {.setting = setting, .instance = FM_SETTING_LIVE};
    enum FM_SettingReason reason = FM_StockSettingsCheckSelection(provider, ref, selection, &selected);
    if (reason != FM_SETTING_REASON_NONE)
        return refused(reason == FM_SETTING_GROUP_UNRESOLVED ? FM_SETTING_REFUSED : FM_SETTING_REJECTED, reason);
    return setting->binding->preview(provider, setting->id, selection, commit);
}

struct FM_SettingRequest FM_StockSettings_providerCancelPreview(struct FM_StockSettings *provider,
    FM_SettingPreview session)
{
    if (!session || session != provider->preview || !on_ui_task())
        return refused(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
    const struct FM_StockSetting *setting = provider->preview_setting;
    return setting->binding->cancel(provider, setting->id);
}

void FM_StockSettings_providerPresenterShows(struct FM_StockSettings *provider, struct FM_SettingRef ref,
    uint32_t key)
{
    const struct FM_StockSettingBinding *binding = ref.setting->binding;
    (void)provider;
    if (binding && binding->shows) binding->shows(ref, key);
}

void FM_StockSettings_providerPresenterList(struct FM_StockSettings *provider, struct FM_SettingRef ref, bool open)
{
    const struct FM_StockSettingBinding *binding = ref.setting->binding;
    (void)provider;
    if (binding && binding->list) binding->list(ref, open);
}

bool FM_StockSettings_providerPresenterResumed(const struct FM_StockSettings *provider, struct FM_SettingRef ref)
{
    const struct FM_StockSettingBinding *binding = ref.setting->binding;
    (void)provider;
    return binding && binding->resumed && binding->resumed(ref);
}

struct FM_StockSettings *FM_StockSettingsBody(void)
{
    static bool ready;
    if (!ready && on_ui_task()) {
        ready = true;
        FM_StockSettingsReady_emit(&(struct FM_StockSettingsReady){&body_settings});
    }
    return &body_settings;
}
