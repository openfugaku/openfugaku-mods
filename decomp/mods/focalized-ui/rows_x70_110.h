#ifndef FOCALIZED_ROWS_X70_110_H
#define FOCALIZED_ROWS_X70_110_H

/* The stock row declarations: one table, keyed by stock setting name, gives each row's
 * behavior. It is the only code that compares a node's setting (`id_8`) or a
 * row's key; the row adapter attaches the matching declaration to each menu
 * item, and everything else reads the declaration's fields. */

#include "direct_actions.h"

struct x70_menu_node;
struct x70_menu_child;
struct Focalized_MenuLivePickerBody;
struct Focalized_LiveSlider;
struct Focal_Editor;
struct Focalized_Frames;

/* What a row does beyond showing its value. */
enum Focalized_RowBehavior {
    FOCALIZED_ROW_PLAIN,
    /* Stock runs this flow on its own screens; the owner chose not to draw it in GL. */
    FOCALIZED_ROW_STOCK_FLOW,
    /* A stock page whose opening row exposes a single range action. */
    FOCALIZED_ROW_RANGE,
};

/* Flags of a row declaration. */
enum {
    /* The row is a Fn button's assignment. */
    FOCALIZED_ROW_FN_ASSIGNMENT = 1u << 0,
    FOCALIZED_ROW_CUSTOM_WB = 1u << 1,
    FOCALIZED_ROW_NETWORK_DETAILS = 1u << 2,
};

/* GL's confirmation before a direct operation, with the resources stock's
 * own dialog for it draws. */
struct Focalized_RowDialog {
    enum Focalized_DirectConfirmation operation;
    unsigned short title, first, second; /* text resources; second 0 when absent */
    unsigned short alternate_first;      /* RED EYE: the frame is undetectable */
    unsigned short accept, cancel;
    int (*alternate)(void);              /* nonzero selects alternate_first */
};

struct Focalized_RowDeclaration {
    unsigned int setting;     /* stock setting matched in the parent or node */
    int key;                  /* parent child key, node key when of_node, or -1 for node */
    unsigned char of_node;    /* key names the node reached, rather than its parent's child */
    enum Focalized_RowBehavior behavior;
    unsigned int flags;
    const struct Focalized_MenuLivePickerBody *picker;
    const struct Focalized_LiveSlider *slider;
    const struct Focal_Editor *editor;
    const struct Focalized_Frames *frames; /* a GL frame screen over stock's playback display */
    const unsigned int *settings; /* behavior-owned stock settings */
    unsigned char page_index;     /* index of a titled full page */
    unsigned char direct_confirmation; /* enum Focalized_DirectConfirmation + 1, asked first */
    enum Focalized_DirectOpening direct_opening; /* opened by request after GL closes */
};

/* The declaration of row `key` of `parent` (whose child node is `node`, or
 * 0), or 0 when the row has no declared behavior. */
const struct Focalized_RowDeclaration *Focalized_RowDeclaration_x70_110(
    const struct x70_menu_node *parent, const struct x70_menu_node *node, int key);

/* Whether `child` is the sentinel that ends a stock children table. */
int Focalized_stockChildIsEnd_x70_110(const struct x70_menu_child *child);

/* The confirmation GL asks before `operation`. */
const struct Focalized_RowDialog *Focalized_RowDialog_x70_110(enum Focalized_DirectConfirmation operation);

/* The WB picker previews its mode, color temperature and both shift axes. */
int Focalized_isWhiteBalanceSetting_x70_110(unsigned int setting);

/* Indexed by each editor's field order; auxiliary selectors follow its fields. */
enum { FOCALIZED_TIME_ZONE_SELECT = 3, FOCALIZED_TIME_GPS_DEAL, FOCALIZED_TIME_DATE_FORMAT };
enum { FOCALIZED_DATE_CLOCK_SET, FOCALIZED_DATE_ORDER };
enum { FOCALIZED_INTERVAL_HOURS, FOCALIZED_INTERVAL_MINUTES, FOCALIZED_INTERVAL_SECONDS,
       FOCALIZED_INTERVAL_TIMES, FOCALIZED_INTERVAL_FIELDS };
enum { FOCALIZED_INTERVAL_START_HOURS, FOCALIZED_INTERVAL_START_MINUTES, FOCALIZED_INTERVAL_START_FIELDS };
enum { FOCALIZED_WB_RED, FOCALIZED_WB_BLUE, FOCALIZED_WB_SETTING };
enum { FOCALIZED_LCD_BRIGHTNESS, FOCALIZED_LCD_COLOR };
enum { FOCALIZED_FN_CROSSKEY, FOCALIZED_FN_ASSIGNMENT };
extern const unsigned int Focalized_timeDifferenceSettings_x70_110[6];
extern const unsigned int Focalized_dateTimeSettings_x70_110[2];
extern const unsigned int Focalized_intervalSettings_x70_110[FOCALIZED_INTERVAL_FIELDS];
extern const unsigned int Focalized_intervalStartSettings_x70_110[FOCALIZED_INTERVAL_START_FIELDS];
extern const unsigned int Focalized_whiteBalanceSettings_x70_110[3];
extern const unsigned int Focalized_lcdSettings_x70_110[2];
/* 1 while an interval timer shooting runs (stock's own writes). */
extern const unsigned int Focalized_intervalStatusSettings_x70_110[1];
extern const unsigned int Focalized_qualitySettings_x70_110[1];
extern const unsigned int Focalized_fnSettings_x70_110[2];
/* FUNCTION (Fn) SETTING's page: stock's diagram beside the buttons' rows. */
int Focalized_fnButtonsPage_x70_110(const struct x70_menu_node *node);
extern const unsigned int Focalized_exposureSettings_x70_110[1];
/* Logical interval-count infinity exists only while the current native count
 * table offers its 0xffff value. Stock's setting word represents that value
 * as 0xffff; the editor uses 1000 so it can wrap after 999. */
int Focalized_intervalTimesInfinityShown_x70_110(void);
int Focalized_intervalTimesMaximum_x70_110(void);
int Focalized_intervalTimesRead_x70_110(unsigned int value);
unsigned int Focalized_intervalTimesApply_x70_110(int value);

#endif
