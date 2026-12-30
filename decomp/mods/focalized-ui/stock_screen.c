/* Stock's current screen, as the adapter's one classifier. */
#include "stock_screen.h"
#include "stock_screen_facts.h"
#include "target_facts.generated.h"
#include "native_state_target.h"
#include "api.h"
#include "x70_menu.h"
#include "x70_stock_menu.h"

extern unsigned short overlay_current_event_reset_alias(void);
extern int overlay_current_event_id(void);

static unsigned int cursor_word(unsigned int offset)
{
    return *(const volatile unsigned int *)(FOCALIZED_MENU_CURSOR_ADDRESS + offset);
}

static const struct x70_menu_node *cursor_node(void)
{
    return *(const struct x70_menu_node * const volatile *)
        (FOCALIZED_MENU_CURSOR_ADDRESS + FOCALIZED_MENU_CURSOR_CLASSIFIER_NODE_OFFSET);
}

static unsigned short record_halfword(unsigned int offset)
{
    const volatile unsigned short *state =
        (const volatile unsigned short *)FOCALIZED_RECORD_TRANSITION_STATE_BASE;
    return state[offset / FOCALIZED_RECORD_TRANSITION_STATE_ELEMENT_BYTES];
}

static enum Focalized_StockRoot node_root(const struct x70_menu_node *node)
{
    unsigned int index;

    if (!node) return FOCALIZED_STOCK_ROOT_NONE;
    index = (unsigned int)node->index_0;
    if (index == FOCALIZED_MENU_ROOT_SHOOTING) return FOCALIZED_STOCK_ROOT_SHOOTING;
    if (index == FOCALIZED_MENU_ROOT_SETUP) return FOCALIZED_STOCK_ROOT_SETUP;
    if (index == FOCALIZED_MENU_ROOT_PLAYBACK) return FOCALIZED_STOCK_ROOT_PLAYBACK;
    return FOCALIZED_STOCK_ROOT_NONE;
}

static enum Focalized_StockRoot menu_root(unsigned int mode)
{
    if (mode == FOCALIZED_UI_MODE_SETUP_REC || mode == FOCALIZED_UI_MODE_SETUP_PLAY)
        return FOCALIZED_STOCK_ROOT_SETUP;
    if (mode == FOCALIZED_UI_MODE_PLAY) return FOCALIZED_STOCK_ROOT_PLAYBACK;
    return FOCALIZED_STOCK_ROOT_SHOOTING;
}

static int root_settled(enum Focalized_StockRoot root, unsigned int mode,
                        unsigned short scene, unsigned int depth)
{
    if (depth != 2) return 0;
    if (root == FOCALIZED_STOCK_ROOT_SHOOTING)
        return mode == FOCALIZED_UI_MODE_REC && scene == FOCALIZED_SCENE_RECMENU;
    if (root == FOCALIZED_STOCK_ROOT_SETUP)
        return (mode == FOCALIZED_UI_MODE_SETUP_REC || mode == FOCALIZED_UI_MODE_SETUP_PLAY) &&
            scene == FOCALIZED_SCENE_SETUP;
    if (root == FOCALIZED_STOCK_ROOT_PLAYBACK)
        return mode == FOCALIZED_UI_MODE_PLAY && scene == FOCALIZED_SCENE_PLAYMENU;
    return 0;
}

int Focalized_stockMenuOpen(void)
{
    return cursor_word(FOCALIZED_MENU_CURSOR_CLASSIFIER_ACTIVE_OFFSET) != 0;
}

#ifdef FOCALIZED_CUSTOM_WB_SUBSTATE
void Focalized_stockCustomWbController(int active)
{
    volatile unsigned short *state =
        (volatile unsigned short *)FOCALIZED_RECORD_TRANSITION_STATE_BASE;
    state[FOCALIZED_RECORD_TRANSITION_STATE_RECORD_OFFSET /
          FOCALIZED_RECORD_TRANSITION_STATE_ELEMENT_BYTES] = active ?
        FOCALIZED_RECORD_TRANSITION_STATE_MENU : FOCALIZED_RECORD_TRANSITION_STATE_SHOOTING_DISPLAY;
    state[FOCALIZED_RECORD_TRANSITION_STATE_MENU_OFFSET /
          FOCALIZED_RECORD_TRANSITION_STATE_ELEMENT_BYTES] = active ? FOCALIZED_CUSTOM_WB_SUBSTATE : 0;
}
#endif

#ifdef FOCALIZED_SETUP_CONTROLLER_READY
int Focalized_stockInSetupMode(void)
{
    unsigned int mode = *(const volatile unsigned int *)FOCALIZED_UI_MODE_ADDRESS;
    return mode == FOCALIZED_UI_MODE_SETUP_REC || mode == FOCALIZED_UI_MODE_SETUP_PLAY;
}

int Focalized_stockSetupReady(void)
{
    enum { SETUP_CONTROLLER_OFFSET = 0x90 };
    return Focalized_stockInSetupMode() &&
        !*(const volatile unsigned int *)FUJIMOD_NATIVE_PENDING_MODE_ADDRESS &&
        !Focalized_stockMenuOpen() &&
        record_halfword(SETUP_CONTROLLER_OFFSET) == FOCALIZED_SETUP_CONTROLLER_READY;
}
#endif

unsigned int Focalized_stockMenuDepth(void)
{
    return cursor_word(FOCALIZED_MENU_CURSOR_CLASSIFIER_DEPTH_OFFSET);
}

const struct x70_menu_node *Focalized_stockMenuNode(void)
{
    return cursor_node();
}

unsigned int Focalized_stockMenuRow(void)
{
    return cursor_word(FOCALIZED_MENU_CURSOR_CLASSIFIER_START_OFFSET);
}

unsigned int Focalized_stockMenuSavedRow(unsigned int root_index)
{
    return cursor_word(FOCALIZED_MENU_CURSOR_CLASSIFIER_SAVED_OFFSET +
        root_index * FOCALIZED_MENU_CURSOR_CLASSIFIER_SAVED_STRIDE);
}

unsigned int Focalized_stockMenuSavedRows(void)
{
    return FOCALIZED_MENU_CURSOR_CLASSIFIER_SAVED_COUNT;
}

void Focalized_stockMenuSaveRow(unsigned int root_index, unsigned int key)
{
    if (root_index >= Focalized_stockMenuSavedRows()) return;
    *(volatile unsigned int *)(FOCALIZED_MENU_CURSOR_ADDRESS +
        FOCALIZED_MENU_CURSOR_CLASSIFIER_SAVED_OFFSET +
        root_index * FOCALIZED_MENU_CURSOR_CLASSIFIER_SAVED_STRIDE) = key;
}

enum Focalized_StockPage Focalized_StockPage_ofScene(unsigned int scene)
{
    switch (scene) {
    case FOCALIZED_SCENE_RECMENU: return FOCALIZED_STOCK_PAGE_REC_MENU;
    case FOCALIZED_SCENE_SETUP: return FOCALIZED_STOCK_PAGE_SETUP_MENU;
    case FOCALIZED_SCENE_PLAYMENU: return FOCALIZED_STOCK_PAGE_PLAY_MENU;
    case FOCALIZED_SCENE_RECQMENU: return FOCALIZED_STOCK_PAGE_REC_Q_MENU;
#ifdef FOCALIZED_SCENE_CWB
    case FOCALIZED_SCENE_CWB: return FOCALIZED_STOCK_PAGE_CUSTOM_WB;
    case FOCALIZED_SCENE_CWB_GOOD: return FOCALIZED_STOCK_PAGE_CUSTOM_WB_RESULT;
#endif
#ifdef FOCALIZED_SCENE_AFAREA
    case FOCALIZED_SCENE_AFAREASTART:
    case FOCALIZED_SCENE_AFAREASTART_EVF_H:
    case FOCALIZED_SCENE_AFAREA:
    case FOCALIZED_SCENE_AFAREA_EVF_H: return FOCALIZED_STOCK_PAGE_FOCUS_AREA;
    case FOCALIZED_SCENE_AFAREA_ZONETRACKSTART:
    case FOCALIZED_SCENE_AFAREA_ZONETRACKSTART_EVF_H:
    case FOCALIZED_SCENE_AFAREA_ZONETRACK:
    case FOCALIZED_SCENE_AFAREA_ZONETRACK_EVF_H: return FOCALIZED_STOCK_PAGE_FOCUS_AREA_ZONE_TRACK;
#endif
#ifdef FOCALIZED_SCENE_WLANSEARCHING
    case FOCALIZED_SCENE_WLANSEARCHING:
    case FOCALIZED_SCENE_WLANSEARCHING_EXWIFI: return FOCALIZED_STOCK_PAGE_WIRELESS_CONNECT;
    case FOCALIZED_SCENE_WLANSEARCHTIMEOUT: return FOCALIZED_STOCK_PAGE_WIRELESS_TIMEOUT;
    case FOCALIZED_SCENE_WLANSEARCHHELP:
    case FOCALIZED_SCENE_WLANSEARCHHELP_EXWIFI: return FOCALIZED_STOCK_PAGE_WIRELESS_HELP;
    case FOCALIZED_SCENE_WLANSEARCHOK: return FOCALIZED_STOCK_PAGE_WIRELESS_CONFIRM;
    case FOCALIZED_SCENE_WLANSEARCHSTOP:
    case FOCALIZED_SCENE_WLANSEARCHSTOP_EXWIFI: return FOCALIZED_STOCK_PAGE_WIRELESS_LOST;
    case FOCALIZED_SCENE_WLANSENDCONFIRM: return FOCALIZED_STOCK_PAGE_WIRELESS_TRANSFER_CONFIRM;
    case FOCALIZED_SCENE_WLANSEND: return FOCALIZED_STOCK_PAGE_WIRELESS_TRANSFER_PHOTO;
    case FOCALIZED_SCENE_WLANSENDING: return FOCALIZED_STOCK_PAGE_WIRELESS_TRANSFER_RUNNING;
    case FOCALIZED_SCENE_WLANSENDOK: return FOCALIZED_STOCK_PAGE_WIRELESS_TRANSFER_FINISHED;
    case FOCALIZED_SCENE_WLANERROR:
    case FOCALIZED_SCENE_WLANERROR_EXWIFI: return FOCALIZED_STOCK_PAGE_WIRELESS_TRANSFER_ERROR;
    case FOCALIZED_SCENE_WLANSENDSTOP:
    case FOCALIZED_SCENE_WLANSENDSTOP_EXWIFI: return FOCALIZED_STOCK_PAGE_WIRELESS_DISCONNECTED;
    case FOCALIZED_SCENE_WLAN_EASY_SET: return FOCALIZED_STOCK_PAGE_WPS;
    case FOCALIZED_SCENE_WLAN_EASY_SET_ERROR: return FOCALIZED_STOCK_PAGE_WPS_ERROR;
    case FOCALIZED_SCENE_WLAN_EASY_SET_CONNECT: return FOCALIZED_STOCK_PAGE_WPS_CONNECT;
    case FOCALIZED_SCENE_WLAN_EASY_SET_CONNECT_OK: return FOCALIZED_STOCK_PAGE_WPS_CONFIRM;
    case FOCALIZED_SCENE_WLAN_EASY_SET_SEND: return FOCALIZED_STOCK_PAGE_WPS_REGISTERING;
    case FOCALIZED_SCENE_WLAN_EASY_SET_SEND_OK: return FOCALIZED_STOCK_PAGE_WPS_REGISTERED;
    case FOCALIZED_SCENE_WLAN_ROUTER_CHOICE: return FOCALIZED_STOCK_PAGE_NETWORK_ROUTER;
    case FOCALIZED_SCENE_WLANSSIDSET: return FOCALIZED_STOCK_PAGE_NETWORK_SSID;
    case FOCALIZED_SCENE_WLAN_SECURITY_MENU: return FOCALIZED_STOCK_PAGE_NETWORK_SECURITY;
    case FOCALIZED_SCENE_WLANPASSSET: return FOCALIZED_STOCK_PAGE_NETWORK_PASSWORD;
    case FOCALIZED_SCENE_WLAN_SELECTSTART:
    case FOCALIZED_SCENE_WLAN_SELECT:
    case FOCALIZED_SCENE_WLAN_SELECTOK: return FOCALIZED_STOCK_PAGE_NETWORK_SCAN;
    case FOCALIZED_SCENE_PC_SAVE_TARGET_SELECT_VIEW: return FOCALIZED_STOCK_PAGE_PC_SAVE_DESTINATIONS;
    case FOCALIZED_SCENE_PC_SAVE_ERR: return FOCALIZED_STOCK_PAGE_PC_SAVE_ERROR;
    case FOCALIZED_SCENE_PC_SAVE_CONNECT: return FOCALIZED_STOCK_PAGE_PC_SAVE_CONNECT;
    case FOCALIZED_SCENE_PC_SAVE_SEARCH: return FOCALIZED_STOCK_PAGE_PC_SAVE_SEARCH;
    case FOCALIZED_SCENE_PC_SAVE_CONNECT_OK: return FOCALIZED_STOCK_PAGE_PC_SAVE_CONFIRM;
    case FOCALIZED_SCENE_PC_SAVE_CONFIRMING: return FOCALIZED_STOCK_PAGE_PC_SAVE_CHECKING;
    case FOCALIZED_SCENE_PC_SAVE_SAVING: return FOCALIZED_STOCK_PAGE_PC_SAVE_SAVING;
    case FOCALIZED_SCENE_PC_SAVE_END: return FOCALIZED_STOCK_PAGE_PC_SAVE_COMPLETE;
    case FOCALIZED_SCENE_INSTAX_CONNECT: return FOCALIZED_STOCK_PAGE_INSTAX_CONNECT;
    case FOCALIZED_SCENE_INSTAX_IMAGE_SELECT: return FOCALIZED_STOCK_PAGE_INSTAX_SELECT;
    case FOCALIZED_SCENE_INSTAX_SEND: return FOCALIZED_STOCK_PAGE_INSTAX_SEND;
    case FOCALIZED_SCENE_INSTAX_END: return FOCALIZED_STOCK_PAGE_INSTAX_END;
    case FOCALIZED_SCENE_INSTAX_CANCEL: return FOCALIZED_STOCK_PAGE_INSTAX_CANCEL;
    case FOCALIZED_SCENE_INSTAX_ERROR: return FOCALIZED_STOCK_PAGE_INSTAX_ERROR;
#endif
    default:
        break;
    }
#ifdef FOCALIZED_SCENE_WLANSEARCHING
    /* Both catalogs place the wireless application scenes in this span. */
    if (scene >= FOCALIZED_SCENE_WLANSEARCHING && scene <= FOCALIZED_SCENE_PC_SAVE_END)
        return FOCALIZED_STOCK_PAGE_NETWORK_FOLLOWUP;
#endif
    return FOCALIZED_STOCK_PAGE_OTHER;
}

int Focalized_StockScreen_isMenu(enum Focalized_StockScreen screen)
{
    switch (screen) {
    case FOCALIZED_STOCK_MENU_OPENING: case FOCALIZED_STOCK_MENU: case FOCALIZED_STOCK_MENU_PAGE:
    case FOCALIZED_STOCK_Q_OPENING: case FOCALIZED_STOCK_Q:
        return 1;
    default:
        return 0;
    }
}

int Focalized_stockQEditorLocked(void)
{
    return ui_compute_function_lock_override(FOCALIZED_SCENE_DPOFALLCANCEL) != 0;
}

/* Stock's name for its USB mode, the same number on every body. */
enum { UI_MODE_DPS = 8 };

static enum Focalized_StockMode stock_mode(unsigned int mode)
{
    if (mode == FOCALIZED_UI_MODE_REC) return FOCALIZED_STOCK_MODE_RECORD;
    if (mode == FOCALIZED_UI_MODE_PLAY) return FOCALIZED_STOCK_MODE_PLAYBACK;
    if (mode == FOCALIZED_UI_MODE_SETUP_REC) return FOCALIZED_STOCK_MODE_SETUP_RECORD;
    if (mode == FOCALIZED_UI_MODE_SETUP_PLAY) return FOCALIZED_STOCK_MODE_SETUP_PLAYBACK;
    return FOCALIZED_STOCK_MODE_OTHER;
}

unsigned int Focalized_stockQMismatch(void)
{
    const struct x70_menu_node *node = cursor_node();
    struct Focalized_StockState state;
    if (!cursor_word(FOCALIZED_MENU_CURSOR_CLASSIFIER_ACTIVE_OFFSET) || !node ||
        (unsigned int)node->index_0 != FOCALIZED_MENU_ROOT_QUICK_MENU) return 0;
    Focalized_stockClassify(&state);
    if (state.screen == FOCALIZED_STOCK_Q || state.screen == FOCALIZED_STOCK_Q_OPENING) return 0;
    return overlay_current_event_reset_alias() |
        (unsigned int)record_halfword(FOCALIZED_RECORD_TRANSITION_STATE_RECORD_OFFSET) << 16 |
        (unsigned int)record_halfword(FOCALIZED_RECORD_TRANSITION_STATE_MENU_OFFSET) << 24;
}

int Focalized_stockAdjustingLcd(const struct Focalized_StockState *state)
{
    unsigned short scene = (unsigned short)state->identity;
    return state->screen == FOCALIZED_STOCK_OTHER &&
        (scene == FOCALIZED_SCENE_LCDOFF || scene == FOCALIZED_SCENE_LCDSET);
}

void Focalized_stockClassify(struct Focalized_StockState *out)
{
    unsigned int pending = *(const volatile unsigned int *)FUJIMOD_NATIVE_PENDING_MODE_ADDRESS;
    unsigned int mode = *(const volatile unsigned int *)FOCALIZED_UI_MODE_ADDRESS;
    unsigned short scene = overlay_current_event_reset_alias();
    unsigned int active = cursor_word(FOCALIZED_MENU_CURSOR_CLASSIFIER_ACTIVE_OFFSET);
    unsigned int depth = cursor_word(FOCALIZED_MENU_CURSOR_CLASSIFIER_DEPTH_OFFSET);
    unsigned short record_state = record_halfword(FOCALIZED_RECORD_TRANSITION_STATE_RECORD_OFFSET);
    unsigned short menu_state = record_halfword(FOCALIZED_RECORD_TRANSITION_STATE_MENU_OFFSET);
    const struct x70_menu_node *node = cursor_node();
    enum Focalized_StockRoot open = active ? node_root(node) : FOCALIZED_STOCK_ROOT_NONE;
    int q = active && node &&
        (unsigned int)node->index_0 == FOCALIZED_MENU_ROOT_QUICK_MENU &&
        record_state == FOCALIZED_RECORD_TRANSITION_STATE_MENU &&
        menu_state == FOCALIZED_RECORD_TRANSITION_STATE_QUICK_MENU &&
        scene == FOCALIZED_SCENE_RECQMENU;
    /* Stock moves its cursor to Q's root before it leaves the shooting
     * display's record state: that Q is still opening, not a menu page. */
    int q_entering = active && node &&
        (unsigned int)node->index_0 == FOCALIZED_MENU_ROOT_QUICK_MENU &&
        record_state == FOCALIZED_RECORD_TRANSITION_STATE_SHOOTING_DISPLAY;

    out->root = open != FOCALIZED_STOCK_ROOT_NONE ? open : menu_root(mode);
    out->depth = (unsigned char)depth;
    out->page = Focalized_StockPage_ofScene(scene);
    out->mode = stock_mode(mode);
    out->identity = (unsigned int)overlay_current_event_id() << 16 | scene;
    out->usb = (pending ? pending : mode) == UI_MODE_DPS;

    if (pending) {
        out->screen = FOCALIZED_STOCK_MODE_CHANGING;
    } else if (q) {
        int opening = ui_category_code_bit_is_set(FOCALIZED_UI_EVTID_REC_SETPARAM) ||
            ui_category_code_bit_is_set(FOCALIZED_UI_EVTID_SYS_SETPARAM);
        out->screen = opening ? FOCALIZED_STOCK_Q_OPENING : FOCALIZED_STOCK_Q;
    } else if (q_entering) {
        out->screen = FOCALIZED_STOCK_Q_OPENING;
    } else if (open != FOCALIZED_STOCK_ROOT_NONE) {
        out->screen = root_settled(open, mode, scene, depth) ?
            FOCALIZED_STOCK_MENU : FOCALIZED_STOCK_MENU_OPENING;
    } else if (active && node) {
        out->screen = FOCALIZED_STOCK_MENU_PAGE;
    } else if (x70_menu_overlay_active()) {
        out->screen = FOCALIZED_STOCK_CANVAS;
    } else if (mode == FOCALIZED_UI_MODE_REC &&
               record_state == FOCALIZED_RECORD_TRANSITION_STATE_SHOOTING_DISPLAY) {
        out->screen = FOCALIZED_STOCK_SHOOTING;
    } else if (mode == FOCALIZED_UI_MODE_PLAY &&
               scene >= FOCALIZED_SCENE_PLAYSTART && scene <= FOCALIZED_SCENE_PLAYINFO2_EVF_H) {
        /* Playback's own screens (RESIZE, SLIDE SHOW, PRINT ORDER) take OK
         * themselves: only the display's scenes open the menu on MENU/OK. */
        out->screen = FOCALIZED_STOCK_PLAYBACK;
    } else {
        out->screen = FOCALIZED_STOCK_OTHER;
    }
}

int Focalized_stockShootingDisplay(const struct Focalized_StockState *state)
{
    static const struct { unsigned short first, last; } scenes[] = {FOCALIZED_SHOT_SCENES};
    const unsigned short scene = (unsigned short)state->identity;
    unsigned int i;

    if (state->screen == FOCALIZED_STOCK_SHOOTING) return 1;
    /* A menu that is opening or closing keeps its record state over live
     * view's scene. */
    if (state->mode != FOCALIZED_STOCK_MODE_RECORD || state->screen != FOCALIZED_STOCK_OTHER ||
        record_halfword(FOCALIZED_RECORD_TRANSITION_STATE_RECORD_OFFSET) ==
            FOCALIZED_RECORD_TRANSITION_STATE_MENU) return 0;
    for (i = 0; i < sizeof scenes / sizeof scenes[0]; ++i)
        if (scene >= scenes[i].first && scene <= scenes[i].last) return 1;
    return 0;
}
