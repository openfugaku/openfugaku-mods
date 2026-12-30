#ifndef FOCALIZED_STOCK_SCREEN_H
#define FOCALIZED_STOCK_SCREEN_H

/* The stock adapter's classifier: stock's state as one value. It is the only code that reads
 * stock's scene, mode and menu cursor; everything else asks it.
 *
 * Its numbers come from the selected target's facts, through the generated
 * table stock_screen_facts.h: scenes by stock name (ui_scene_names), the
 * menu context word and its modes (ui_mode, ui_modes), the menu cursor
 * (menu_cursor), the record controller's state, the Q menu root and the
 * pending-change gates. */

/* What stock shows. */
enum Focalized_StockScreen {
    FOCALIZED_STOCK_OTHER,         /* a stock screen Focalized UI neither draws nor enters from */
    FOCALIZED_STOCK_MODE_CHANGING, /* a mode change is pending: nothing may act */
    FOCALIZED_STOCK_SHOOTING,      /* the shooting display, menu closed */
    FOCALIZED_STOCK_PLAYBACK,      /* the playback display */
    FOCALIZED_STOCK_CANVAS,        /* a mod canvas over live view owns MENU and OK */
    FOCALIZED_STOCK_MENU_OPENING,  /* a root menu whose controller has not settled */
    FOCALIZED_STOCK_MENU,          /* a root menu, settled */
    FOCALIZED_STOCK_MENU_PAGE,     /* a stock page below a root: a submenu or picker */
    FOCALIZED_STOCK_Q_OPENING,     /* Q, before stock takes input */
    FOCALIZED_STOCK_Q,             /* Q, taking input */
};

/* A menu root: the one open, or the one MENU would open. */
enum Focalized_StockRoot {
    FOCALIZED_STOCK_ROOT_NONE,
    FOCALIZED_STOCK_ROOT_SHOOTING,
    FOCALIZED_STOCK_ROOT_SETUP,
    FOCALIZED_STOCK_ROOT_PLAYBACK,
};

/* The stock pages Focalized UI names, by stock's scene names. A page the
 * classifier does not name is OTHER; compare `identity` to tell whether
 * stock is still on the same unnamed page. */
enum Focalized_StockPage {
    FOCALIZED_STOCK_PAGE_OTHER,
    FOCALIZED_STOCK_PAGE_REC_MENU,             /* RECMENU */
    FOCALIZED_STOCK_PAGE_SETUP_MENU,           /* SETUP */
    FOCALIZED_STOCK_PAGE_PLAY_MENU,            /* PLAYMENU */
    FOCALIZED_STOCK_PAGE_REC_Q_MENU,           /* RECQMENU */
    FOCALIZED_STOCK_PAGE_CUSTOM_WB,
    FOCALIZED_STOCK_PAGE_CUSTOM_WB_RESULT,
    FOCALIZED_STOCK_PAGE_FOCUS_AREA,
    FOCALIZED_STOCK_PAGE_FOCUS_AREA_ZONE_TRACK,
    FOCALIZED_STOCK_PAGE_WIRELESS_CONNECT,
    FOCALIZED_STOCK_PAGE_WIRELESS_TIMEOUT,
    FOCALIZED_STOCK_PAGE_WIRELESS_HELP,
    FOCALIZED_STOCK_PAGE_WIRELESS_CONFIRM,
    FOCALIZED_STOCK_PAGE_WIRELESS_LOST,
    FOCALIZED_STOCK_PAGE_WIRELESS_DISCONNECTED,
    FOCALIZED_STOCK_PAGE_WIRELESS_TRANSFER_CONFIRM,
    FOCALIZED_STOCK_PAGE_WIRELESS_TRANSFER_PHOTO,
    FOCALIZED_STOCK_PAGE_WIRELESS_TRANSFER_RUNNING,
    FOCALIZED_STOCK_PAGE_WIRELESS_TRANSFER_FINISHED,
    FOCALIZED_STOCK_PAGE_WIRELESS_TRANSFER_ERROR,
    FOCALIZED_STOCK_PAGE_WPS,
    FOCALIZED_STOCK_PAGE_WPS_ERROR,
    FOCALIZED_STOCK_PAGE_WPS_CONNECT,
    FOCALIZED_STOCK_PAGE_WPS_CONFIRM,
    FOCALIZED_STOCK_PAGE_WPS_REGISTERING,
    FOCALIZED_STOCK_PAGE_WPS_REGISTERED,
    FOCALIZED_STOCK_PAGE_PC_SAVE_DESTINATIONS,
    FOCALIZED_STOCK_PAGE_PC_SAVE_ERROR,
    FOCALIZED_STOCK_PAGE_PC_SAVE_CONNECT,
    FOCALIZED_STOCK_PAGE_PC_SAVE_SEARCH,
    FOCALIZED_STOCK_PAGE_PC_SAVE_CONFIRM,
    FOCALIZED_STOCK_PAGE_PC_SAVE_CHECKING,
    FOCALIZED_STOCK_PAGE_PC_SAVE_SAVING,
    FOCALIZED_STOCK_PAGE_PC_SAVE_COMPLETE,
    FOCALIZED_STOCK_PAGE_NETWORK_ROUTER,
    FOCALIZED_STOCK_PAGE_NETWORK_SSID,
    FOCALIZED_STOCK_PAGE_NETWORK_SECURITY,
    FOCALIZED_STOCK_PAGE_NETWORK_PASSWORD,
    FOCALIZED_STOCK_PAGE_NETWORK_SCAN,
    FOCALIZED_STOCK_PAGE_INSTAX_CONNECT,
    FOCALIZED_STOCK_PAGE_INSTAX_SELECT,
    FOCALIZED_STOCK_PAGE_INSTAX_SEND,
    FOCALIZED_STOCK_PAGE_INSTAX_END,
    FOCALIZED_STOCK_PAGE_INSTAX_CANCEL,
    FOCALIZED_STOCK_PAGE_INSTAX_ERROR,
    FOCALIZED_STOCK_PAGE_NETWORK_FOLLOWUP,
    FOCALIZED_STOCK_PAGE_COUNT,
};

/* Stock's UI mode: the context MENU opens a root in. */
enum Focalized_StockMode {
    FOCALIZED_STOCK_MODE_OTHER,
    FOCALIZED_STOCK_MODE_RECORD,
    FOCALIZED_STOCK_MODE_PLAYBACK,
    FOCALIZED_STOCK_MODE_SETUP_RECORD,   /* SET-UP, entered from REC */
    FOCALIZED_STOCK_MODE_SETUP_PLAYBACK, /* SET-UP, entered from playback */
};

struct Focalized_StockState {
    enum Focalized_StockScreen screen;
    enum Focalized_StockRoot root;
    enum Focalized_StockPage page;
    enum Focalized_StockMode mode;
    unsigned char depth;    /* the open menu's depth: 1 the tab rail, 2 content */
    unsigned int identity;  /* stock's scene and page, compared only for equality */
    /* Stock is in USB mode or changing to it. A recording-parameter request
     * now gets no answer: the USB controller never starts, or the request
     * stays pending. */
    unsigned char usb;
};

/* Task context; reads stock's words once each and asks stock's scene and
 * category routines. */
void Focalized_stockClassify(struct Focalized_StockState *out);
/* Whether stock shows its shooting display: live view, or any screen of a
 * shot, from the half-press through the capture's blackout, countdowns,
 * STORING and the image review until live view returns. Movie recording,
 * panorama and menus are not it. FOCALIZED_STOCK_SHOOTING is live view alone,
 * where a menu can open. */
int Focalized_stockShootingDisplay(const struct Focalized_StockState *state);
/* SCREEN SET-UP's LCD adjustment: stock blanks the LCD, then shows its
 * slider in REC with the menu cursor inactive. */
int Focalized_stockAdjustingLcd(const struct Focalized_StockState *state);
/* The SET-UP controller is ready with its mode committed and no cursor open. */
int Focalized_stockSetupReady(void);
int Focalized_stockInSetupMode(void);
void Focalized_stockCustomWbController(int active);
/* Debug trace: while stock's cursor is on Q's root but the classifier does
 * not call it Q, its scene | record state << 16 | menu state << 24; else 0. */
unsigned int Focalized_stockQMismatch(void);
int Focalized_StockScreen_isMenu(enum Focalized_StockScreen screen);
/* The page of a scene stock passes to a draw hook (lib/menu's takeover). */
enum Focalized_StockPage Focalized_StockPage_ofScene(unsigned int scene);
/* Stock's function lock refuses Q's slot assignment (stock's own check
 * before it opens QMENU_CUSTOM_MAIN). */
int Focalized_stockQEditorLocked(void);
struct x70_menu_node;

/* The menu cursor's own fields, read in any context, including display
 * commit callbacks. The cursor keeps its node, depth and rows while stock's
 * menu is closed; Focalized_stockMenuOpen says whether it is open. */
int Focalized_stockMenuOpen(void);
const struct x70_menu_node *Focalized_stockMenuNode(void);
unsigned int Focalized_stockMenuDepth(void);  /* 1 the tab rail, 2 content */
unsigned int Focalized_stockMenuRow(void);    /* the first row shown */
unsigned int Focalized_stockMenuSavedRow(unsigned int root_index); /* root's saved row */
unsigned int Focalized_stockMenuSavedRows(void); /* roots with a saved row */
/* Stock saves a root's row when its cursor leaves the root. The app can be
 * on another root than stock's menu, so its close saves the row it shows. */
void Focalized_stockMenuSaveRow(unsigned int root_index, unsigned int key);

#endif
