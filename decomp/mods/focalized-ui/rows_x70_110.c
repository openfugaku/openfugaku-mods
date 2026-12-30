#include "resources.h"
/* Stock setting and row policy: no consumer matches native IDs or row keys. */
#include "rows_x70_110.h"
#include "stock_screen_facts.h"
#include "target_facts.generated.h"
#include "x70_menu_types.h"
#include "x70_stock_menu.h"
#include "x70_menu_rows.h"
#include "direct_actions.h"

extern struct x70_menu_node ui_setup_menu_node;
extern struct x70_menu_node ui_shooting_menu_node;
extern const struct Focal_Editor Focalized_Editor_dateTime_x70_110;
extern const struct Focal_Editor Focalized_timeDifferenceEditor_x70_110;
extern const struct Focal_Editor Focalized_intervalEditor_x70_110;
extern const struct Focal_Editor Focalized_instaxEditor_x70_110;
extern const struct Focalized_MenuLivePickerBody Focalized_filmPicker_x70_110;
extern const struct Focalized_MenuLivePickerBody Focalized_whiteBalancePicker_x70_110;
extern const struct Focalized_Frames Focalized_eraseFrame_x70_110;
extern const struct Focalized_Frames Focalized_eraseSelectedFrames_x70_110;
extern const struct Focalized_Frames Focalized_protectFrame_x70_110;

const unsigned int Focalized_timeDifferenceSettings_x70_110[6] = {
    FOCALIZED_SETP_WORLDSIGN, FOCALIZED_SETP_WORLDHOUR, FOCALIZED_SETP_WORLDMINUTES,
    FOCALIZED_SETP_WORLDSELECT, FOCALIZED_SETP_GPS_TIME_DEAL, FOCALIZED_SETP_DATE_FORMAT,
};
const unsigned int Focalized_dateTimeSettings_x70_110[2] = {
    FOCALIZED_SETP_DATETIME_SET, FOCALIZED_SETP_DATE_FORMAT,
};
const unsigned int Focalized_intervalSettings_x70_110[FOCALIZED_INTERVAL_FIELDS] = {
    FOCALIZED_SETP_INTERVAL_HOUR, FOCALIZED_SETP_INTERVAL_MINUTE,
    FOCALIZED_SETP_INTERVAL_SECOND, FOCALIZED_SETP_INTERVAL_TIMES,
};
const unsigned int Focalized_intervalStartSettings_x70_110[FOCALIZED_INTERVAL_START_FIELDS] = {
    FOCALIZED_SETP_INTERVAL_START_HOUR, FOCALIZED_SETP_INTERVAL_START_MINUTE,
};
const unsigned int Focalized_whiteBalanceSettings_x70_110[3] = {
    FOCALIZED_SETP_WB_TUNING_R, FOCALIZED_SETP_WB_TUNING_B, FOCALIZED_SETP_WB,
};

#ifdef FOCALIZED_LIVE_BEEP_CALL
int Focalized_isWhiteBalanceSetting_x70_110(unsigned int setting)
{
    return setting == FOCALIZED_SETP_WB || setting == FOCALIZED_SETP_WB_KELVIN ||
        setting == FOCALIZED_SETP_WB_TUNING_R || setting == FOCALIZED_SETP_WB_TUNING_B;
}
#endif

const unsigned int Focalized_lcdSettings_x70_110[2] = {FOCALIZED_SETP_LCD_BRIGHTNESS, FOCALIZED_SETP_LCD_CHROMA};
const unsigned int Focalized_qualitySettings_x70_110[1] = {FOCALIZED_SETP_QUALITY};
const unsigned int Focalized_fnSettings_x70_110[2] = {FOCALIZED_SETP_CROSSKEY_SET, FOCALIZED_SETP_FUNC_SET};
const unsigned int Focalized_exposureSettings_x70_110[1] = {FOCALIZED_SETP_EXPOSURE};

/* The stock interval-timer table is reached below the SHOOTING root. Keep
 * this lookup bounded to that native route and cache only the stable table
 * node; interval-timer mutates its option rows in place as the feature
 * appears or disappears. Availability below is always read from that live
 * table, never from a linked-feature flag. */
static const struct x70_menu_node *interval_times_node(
    const struct x70_menu_node *node, unsigned int depth)
{
    unsigned int raw = 0;
    if (!node || !node->children_18) return 0;
    if (node->id_8 == FOCALIZED_SETP_INTERVAL_TIMES) return node;
    if (!depth) return 0;
    for (;;) {
        const struct x70_menu_child *child;
        const struct x70_menu_node *found;
        if (!x70_menu_child_next(node, &raw, &child, 0)) break;
        if (depth == 3u && child->key != 0x8e) continue;
        found = interval_times_node(child->node, depth - 1u);
        if (found) return found;
    }
    return 0;
}

int Focalized_intervalTimesInfinityShown_x70_110(void)
{
    static const struct x70_menu_node *table_node;
    if (!table_node)
        table_node = interval_times_node(&ui_shooting_menu_node, 3u);
    return table_node && x70_menu_node_option_shown(table_node, 0xffffu) >= 0;
}

int Focalized_intervalTimesMaximum_x70_110(void)
{
    return Focalized_intervalTimesInfinityShown_x70_110() ? 1000 : 999;
}

int Focalized_intervalTimesRead_x70_110(unsigned int value)
{
    if ((value & 0xffffu) == 0xffffu)
        return Focalized_intervalTimesInfinityShown_x70_110() ? 1000 : 999;
    return (int)(value & 0xffffu);
}

unsigned int Focalized_intervalTimesApply_x70_110(int value)
{
    if (value == 1000 && Focalized_intervalTimesInfinityShown_x70_110())
        return 0xffffu;
    return value < 1 ? 1u : value > 999 ? 999u : (unsigned int)value;
}
const unsigned int Focalized_intervalStatusSettings_x70_110[1] = {FOCALIZED_SETP_INTERVAL_STATUS};

int Focalized_stockChildIsEnd_x70_110(const struct x70_menu_child *child)
{
    return child->key == (int)X70_MENU_CHILD_END_KEY;
}

static int red_eye_undetectable(void)
{
    return !Focalized_directRedEyeDetectable();
}

/* Child-key entries precede node declarations. `of_node` entries match the
 * reached node and key; ordinary keyed entries match a parent's child. */
static const struct Focalized_RowDeclaration rows[] = {
#ifndef FOCALIZED_RAW_SETTINGS_SCENE
    {.setting = FOCALIZED_SETP_PLAY_RAWDEVELOP, .key = -1, .behavior = FOCALIZED_ROW_STOCK_FLOW},
#endif
    {.setting = FOCALIZED_SETP_MENUCOM_ITEM, .key = 0x55, .behavior = FOCALIZED_ROW_STOCK_FLOW,
#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
     .direct_opening = FOCALIZED_DIRECT_OPENING_WIRELESS,
#endif
    },
    {.setting = FOCALIZED_SETP_MENUCOM_ITEM, .key = 0xaa, .behavior = FOCALIZED_ROW_STOCK_FLOW,
#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
     .direct_opening = FOCALIZED_DIRECT_OPENING_WIRELESS,
#endif
    },
#ifdef FOCALIZED_PC_SAVE_ORIGIN_OFFSET
    {.setting = FOCALIZED_SETP_MENUCOM_ITEM, .key = 0xab, .behavior = FOCALIZED_ROW_STOCK_FLOW,
     .direct_opening = FOCALIZED_DIRECT_OPENING_PC_SAVE_PLAYBACK},
    {.setting = FOCALIZED_SETP_MENUCOM_ITEM, .key = 0xc2, .behavior = FOCALIZED_ROW_STOCK_FLOW,
     .direct_opening = FOCALIZED_DIRECT_OPENING_INSTAX},
#endif
    {.setting = FOCALIZED_SETP_WILESS_PCSAVE_SET, .key = 1,
#ifdef FOCALIZED_NETWORK_PARAMETERS_POINTER
     .flags = FOCALIZED_ROW_NETWORK_DETAILS,
#else
     .behavior = FOCALIZED_ROW_STOCK_FLOW,
#endif
    },
    {.setting = FOCALIZED_SETP_PC_SAVE, .key = 0, .behavior = FOCALIZED_ROW_STOCK_FLOW,
#ifdef FOCALIZED_PC_SAVE_ORIGIN_OFFSET
     .direct_opening = FOCALIZED_DIRECT_OPENING_PC_SAVE_SETUP,
#endif
    },
#ifdef FOCALIZED_PC_SAVE_ORIGIN_OFFSET
    {.setting = FOCALIZED_SETP_PC_SAVE_MANUAL, .key = 0, .behavior = FOCALIZED_ROW_STOCK_FLOW,
     .direct_opening = FOCALIZED_DIRECT_OPENING_PC_SAVE_MANUAL_ROUTER},
    {.setting = FOCALIZED_SETP_PC_SAVE_MANUAL, .key = 1, .behavior = FOCALIZED_ROW_STOCK_FLOW,
     .direct_opening = FOCALIZED_DIRECT_OPENING_PC_SAVE_MANUAL_SSID},
#endif
    /* RESET's options ask stock's RESET … OK? and reset on its own screen. */
    {.setting = FOCALIZED_SETP_RESET_CATEGORY, .key = -1, .behavior = FOCALIZED_ROW_STOCK_FLOW},
    /* MOUNT ADAPTOR SETTING's LENS rows share one editor node, and its BACK
     * sets the lens under stock's cursor: only stock's screen shows both. */
    {.setting = FOCALIZED_SETP_MNT_ADPT, .key = -1, .behavior = FOCALIZED_ROW_STOCK_FLOW},
    {.setting = FOCALIZED_SETP_REC_AUTO_FOCUS, .key = 0, .direct_opening = FOCALIZED_DIRECT_OPENING_FOCUS_AREA},
#ifdef FOCALIZED_DIRECT_EVF_BRIGHTNESS
    /* The EVF_CONTROL row opens a single EVF level slider.
     * LCD BRIGHTNESS already has a range action on the row itself. */
    {.setting = FOCALIZED_SETP_EVF_CONTROL, .key = -1, .behavior = FOCALIZED_ROW_RANGE},
#else
    /* EVF BRIGHTNESS (EVF_CONTROL) adjusts on stock's screen in the
     * viewfinder; its table's AUTO and MANUAL rows are never shown. */
    {.setting = FOCALIZED_SETP_EVF_CONTROL, .key = -1, .behavior = FOCALIZED_ROW_STOCK_FLOW},
#endif
#ifndef FOCALIZED_DIRECT_LCD_BRIGHTNESS
    /* SET-UP stops live view; stock's LCD adjustment runs it again behind
     * the slider. */
    {.setting = FOCALIZED_SETP_LCD_BRIGHTNESS, .key = -1, .behavior = FOCALIZED_ROW_STOCK_FLOW},
#endif
    /* Use the FocalUI shutter prompt when the REC controller supports direct measurement. */
    {.setting = FOCALIZED_SETP_WB, .key = 1, .behavior = FOCALIZED_ROW_STOCK_FLOW,
#ifdef FOCALIZED_CUSTOM_WB_SUBSTATE
     .flags = FOCALIZED_ROW_CUSTOM_WB,
#endif
    },
    {.setting = FOCALIZED_SETP_LCD_CHROMA, .key = -1, .behavior = FOCALIZED_ROW_STOCK_FLOW},
    {.setting = FOCALIZED_SETP_MF_ASSIST, .key = 0},
    {.setting = FOCALIZED_SETP_MF_ASSIST, .key = 1},
    {.setting = FOCALIZED_SETP_WORLDSELECT, .key = 0},
    {.setting = FOCALIZED_SETP_PLAY_ERASE, .key = 1, .frames = &Focalized_eraseFrame_x70_110},
    {.setting = FOCALIZED_SETP_PLAY_ERASE, .key = 2, .frames = &Focalized_eraseSelectedFrames_x70_110},
    /* ERASE ALL FRAMES runs on stock's own dialog: its OK handler checks the
     * playback state before UI_EXE_PLAY_DELETE_ALL and shows stock's progress
     * screen with BACK CANCEL. The X-E2S refused the bare request. */
    {.setting = FOCALIZED_SETP_PLAY_ERASE, .key = 3, .behavior = FOCALIZED_ROW_STOCK_FLOW},
    {.setting = FOCALIZED_SETP_PLAY_PROTECT, .key = 0, .frames = &Focalized_protectFrame_x70_110},
    {.setting = FOCALIZED_SETP_PLAY_PROTECT, .key = 1,
     .direct_confirmation = FOCALIZED_DIRECT_PROTECT_ALL + 1},
    {.setting = FOCALIZED_SETP_PLAY_PROTECT, .key = 2,
     .direct_confirmation = FOCALIZED_DIRECT_UNPROTECT_ALL + 1},
    {.setting = FOCALIZED_SETP_PLAY_REDEYE, .key = -1,
     .direct_confirmation = FOCALIZED_DIRECT_RED_EYE + 1},
    {.setting = FOCALIZED_SETP_FORMAT, .key = -1,
     .direct_confirmation = FOCALIZED_DIRECT_FORMAT + 1},
    {.setting = FOCALIZED_SETP_WILESS_COM_INIT, .key = -1,
     .direct_confirmation = FOCALIZED_DIRECT_RESET_WIRELESS + 1},
    {.setting = FOCALIZED_SETP_QUALITY, .key = -1},
    {.setting = FOCALIZED_SETP_REC_VIEW, .key = -1},
    {.setting = FOCALIZED_SETP_FILM_SIM, .key = -1, .picker = &Focalized_filmPicker_x70_110},
    {.setting = FOCALIZED_SETP_WB, .key = -1, .picker = &Focalized_whiteBalancePicker_x70_110,
     .settings = Focalized_whiteBalanceSettings_x70_110},
    {.setting = FOCALIZED_SETP_DATETIME, .key = -1, .editor = &Focalized_Editor_dateTime_x70_110,
     .settings = Focalized_dateTimeSettings_x70_110},
    {.setting = FOCALIZED_SETP_WORLDTIME, .key = -1, .editor = &Focalized_timeDifferenceEditor_x70_110,
     .settings = Focalized_timeDifferenceSettings_x70_110},
    {.setting = FOCALIZED_SETP_INTERVAL, .key = -1, .editor = &Focalized_intervalEditor_x70_110,
     .settings = Focalized_intervalSettings_x70_110},
    /* Stock lists the SSID's digits as rows of PRINTER CONNECTION SETTING. */
    {.setting = FOCALIZED_SETP_INSTAX_SSID, .key = -1, .editor = &Focalized_instaxEditor_x70_110},
    {.setting = FOCALIZED_SETP_CUSTOM_SET_SAVE, .key = -1},
#define FN_SLOT(slot) {.setting = FOCALIZED_SETP_FUNC_SET, .key = slot, .flags = FOCALIZED_ROW_FN_ASSIGNMENT}
    FN_SLOT(0), FN_SLOT(1), FN_SLOT(2), FN_SLOT(3),
    FN_SLOT(4), FN_SLOT(5), FN_SLOT(6), FN_SLOT(7),
#undef FN_SLOT
};

const struct Focalized_RowDeclaration *Focalized_RowDeclaration_x70_110(
    const struct x70_menu_node *parent, const struct x70_menu_node *node, int key)
{
    unsigned int parent_setting = x70_menu_node_setting(parent);
    unsigned int setting = x70_menu_node_setting(node);
    unsigned int count = sizeof rows / sizeof rows[0];
    if (parent == (const struct x70_menu_node *)ui_qfn_fn_buttons_node)
        parent_setting = FOCALIZED_SETP_FUNC_SET;
    for (unsigned int i = 0; i < count; ++i) {
        const struct Focalized_RowDeclaration *row = &rows[i];
        if (row->key < 0) {
            if (row->setting == setting) return row;
        } else if (row->of_node) {
            if (row->setting == setting && row->key == key) return row;
        } else if (row->setting == parent_setting && row->key == key) {
            return row;
        }
    }
    return 0;
}

#define DIALOG(operation_, title_, first_, second_) \
    {.operation = FOCALIZED_DIRECT_##operation_, .title = title_, .first = first_, .second = second_, \
     .accept = FOCALIZED_RESOURCE_CONFIRM_ACCEPT, .cancel = FOCALIZED_RESOURCE_CONFIRM_CANCEL}
static const struct Focalized_RowDialog dialogs[] = {
    DIALOG(ERASE_ALL, FOCALIZED_RESOURCE_ERASE_TITLE, FOCALIZED_RESOURCE_ERASE_ALL_QUESTION,
           FOCALIZED_RESOURCE_ERASE_ALL_WARNING),
    DIALOG(PROTECT_ALL, FOCALIZED_RESOURCE_PROTECT_TITLE, FOCALIZED_RESOURCE_PROTECT_ALL_QUESTION,
           FOCALIZED_RESOURCE_PROTECT_ALL_DETAIL),
    DIALOG(UNPROTECT_ALL, FOCALIZED_RESOURCE_PROTECT_TITLE, FOCALIZED_RESOURCE_UNPROTECT_ALL_QUESTION,
           FOCALIZED_RESOURCE_PROTECT_ALL_DETAIL),
    {.operation = FOCALIZED_DIRECT_RED_EYE, .title = FOCALIZED_RESOURCE_RED_EYE_TITLE,
     .first = FOCALIZED_RESOURCE_RED_EYE_QUESTION, .alternate_first = FOCALIZED_RESOURCE_RED_EYE_UNDETECTABLE,
     .alternate = red_eye_undetectable,
     .accept = FOCALIZED_RESOURCE_CONFIRM_ACCEPT, .cancel = FOCALIZED_RESOURCE_CONFIRM_CANCEL},
    DIALOG(FORMAT, FOCALIZED_RESOURCE_FORMAT_TITLE, FOCALIZED_RESOURCE_FORMAT_QUESTION,
           FOCALIZED_RESOURCE_FORMAT_WARNING),
    DIALOG(RESET_WIRELESS, FOCALIZED_RESOURCE_WIRELESS_RESET_TITLE, FOCALIZED_RESOURCE_WIRELESS_RESET_QUESTION, 0),
};
#undef DIALOG

const struct Focalized_RowDialog *Focalized_RowDialog_x70_110(enum Focalized_DirectConfirmation operation)
{
    for (unsigned int i = 0; i < sizeof dialogs / sizeof dialogs[0]; ++i)
        if (dialogs[i].operation == operation) return &dialogs[i];
    return 0;
}
