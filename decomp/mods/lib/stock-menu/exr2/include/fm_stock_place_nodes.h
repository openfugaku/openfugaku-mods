#ifndef FM_STOCK_PLACE_NODES_H
#define FM_STOCK_PLACE_NODES_H

#include "../../include/fm_stock_menu.h"

struct FM_StockMenuExr2Node;

/* What this body's place names: the place's own node, or the page a row
 * place lives in and the row's key. A row place's node is the one its row
 * opened when it was last read, at row `raw`. Tools read the table to turn a place back into a stock
 * node, so it is one copy of the body's mapping rather than a description
 * of it. */
struct FM_StockAnchorTarget {
    const struct FM_StockMenuExr2Node *node;
    const struct FM_StockMenuExr2Node *page;
    unsigned short key;
    unsigned short raw;
};
extern struct FM_StockAnchorTarget FM_StockMenu_anchorTargets[FM_STOCK_MENU_PLACE_COUNT - 1];

/* The stock menu node each place names on the X70, X-E2, X-E2S, X-T10, X30
 * and X100T, for the places whose node has a link-time address.
 * `X(place, node)` is expanded once per place: the stock-menu provider maps
 * places with it, and a table built for stock's menus names a node by its
 * place with it.
 *
 * The playback menu is not here: stock keeps it in its table of menu roots
 * (anchors.c). */
#define FM_STOCK_PLACE_NODES(X) \
    X(FM_STOCK_MENU_PLACE_SHOOTING, ui_shooting_menu_node) \
    X(FM_STOCK_MENU_PLACE_SETUP, ui_setup_menu_node) \
    X(FM_STOCK_MENU_PLACE_SCREEN_SETUP, ui_screen_setup_node) \
    X(FM_STOCK_MENU_PLACE_SAVE_DATA, ui_save_data_menu_node) \
    X(FM_STOCK_MENU_PLACE_POWER_MANAGEMENT, ui_power_management_node) \
    X(FM_STOCK_MENU_PLACE_AF_MF, ui_af_mf_setting_node) \
    X(FM_STOCK_MENU_PLACE_MOVIE, ui_movie_menu_node) \
    X(FM_STOCK_MENU_PLACE_RAW_CONVERSION, ui_raw_conversion_node) \
    X(FM_STOCK_MENU_PLACE_BUTTON_DIAL, ui_button_dial_menu_node) \
    X(FM_STOCK_MENU_PLACE_EDIT_CUSTOM_SETTING, ui_edit_custom_setting_node) \
    X(FM_STOCK_MENU_PLACE_SELECT_CUSTOM_SETTING, ui_select_custom_setting_node)

/* Value-row places, by the row's stock key. The X-E2 and X-E2S have no WIDE
 * CONVERSION LENS row at key 0x6e, and the fixed-lens X70 has no MOUNT
 * ADAPTOR SETTING, LENS MODULATION OPTIMIZER, IS MODE, SHOOT WITHOUT LENS or
 * APERTURE SETTING row, so those places resolve to no node there. */
#define FM_STOCK_PLACE_ROWS(X) \
    X(FM_STOCK_MENU_PLACE_SHOOTING_FILM_SIMULATION, ui_shooting_menu_node, 0x16) \
    X(FM_STOCK_MENU_PLACE_RAW_FILM_SIMULATION, ui_raw_conversion_node, 2) \
    X(FM_STOCK_MENU_PLACE_HIGHLIGHT_TONE, ui_shooting_menu_node, 0x1d) \
    X(FM_STOCK_MENU_PLACE_SHADOW_TONE, ui_shooting_menu_node, 0x1e) \
    X(FM_STOCK_MENU_PLACE_NOISE_REDUCTION, ui_shooting_menu_node, 0x20) \
    X(FM_STOCK_MENU_PLACE_RAW_SHARPNESS, ui_raw_conversion_node, 6) \
    X(FM_STOCK_MENU_PLACE_DYNAMIC_RANGE, ui_shooting_menu_node, 0x18) \
    X(FM_STOCK_MENU_PLACE_FILM_SIMULATION_BKT, ui_shooting_menu_node, 0x1a) \
    X(FM_STOCK_MENU_PLACE_WIDE_CONVERSION_LENS, ui_shooting_menu_node, 0x6e) \
    X(FM_STOCK_MENU_PLACE_IMAGE_SIZE, ui_shooting_menu_node, 0x3b) \
    X(FM_STOCK_MENU_PLACE_AE_AF_LOCK_MODE, ui_shooting_menu_node, 0x57) \
    X(FM_STOCK_MENU_PLACE_IMAGE_QUALITY, ui_shooting_menu_node, 0x3d) \
    X(FM_STOCK_MENU_PLACE_LONG_EXPOSURE_NR, ui_shooting_menu_node, 0x66) \
    X(FM_STOCK_MENU_PLACE_SCENE_POSITION, ui_shooting_menu_node, 0x34) \
    X(FM_STOCK_MENU_PLACE_ISO, ui_shooting_menu_node, 0x00) \
    X(FM_STOCK_MENU_PLACE_PHOTOMETRY, ui_shooting_menu_node, 0x14) \
    X(FM_STOCK_MENU_PLACE_WHITE_BALANCE, ui_shooting_menu_node, 0x1f) \
    X(FM_STOCK_MENU_PLACE_COLOR, ui_shooting_menu_node, 0x03) \
    X(FM_STOCK_MENU_PLACE_SHARPNESS, ui_shooting_menu_node, 0x1c) \
    X(FM_STOCK_MENU_PLACE_MF_ASSIST, ui_shooting_menu_node, 0x82) \
    X(FM_STOCK_MENU_PLACE_INTERLOCK_SPOT_AE_FOCUS_AREA, ui_shooting_menu_node, 0x15) \
    X(FM_STOCK_MENU_PLACE_TOUCH_SCREEN_MODE, ui_shooting_menu_node, 0xc7) \
    X(FM_STOCK_MENU_PLACE_DIGITAL_FOCAL_LENGTH, ui_shooting_menu_node, 0x6b) \
    X(FM_STOCK_MENU_PLACE_SELF_TIMER, ui_shooting_menu_node, 0x2b) \
    X(FM_STOCK_MENU_PLACE_SHUTTER_TYPE, ui_shooting_menu_node, 0x94) \
    X(FM_STOCK_MENU_PLACE_INTERVAL_TIMER_SHOOTING, ui_shooting_menu_node, 0x8e) \
    X(FM_STOCK_MENU_PLACE_WIRELESS_COMMUNICATION, ui_shooting_menu_node, 0x55) \
    X(FM_STOCK_MENU_PLACE_FLASH_SETUP, ui_shooting_menu_node, 0x64) \
    X(FM_STOCK_MENU_PLACE_AE_AF_LOCK_BUTTON, ui_shooting_menu_node, 0x54) \
    X(FM_STOCK_MENU_PLACE_CONTROL_RING_SETTING, ui_shooting_menu_node, 0x5f) \
    X(FM_STOCK_MENU_PLACE_MOUNT_ADAPTOR_SETTING, ui_shooting_menu_node, 0x09) \
    X(FM_STOCK_MENU_PLACE_LENS_MODULATION_OPTIMIZER, ui_shooting_menu_node, 0x67) \
    X(FM_STOCK_MENU_PLACE_IS_MODE, ui_shooting_menu_node, 0x3a) \
    X(FM_STOCK_MENU_PLACE_SHOOT_WITHOUT_LENS, ui_shooting_menu_node, 0x0a) \
    X(FM_STOCK_MENU_PLACE_APERTURE_SETTING, ui_shooting_menu_node, 0x6f)

#endif
