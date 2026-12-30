#ifndef FOCAL_LIST_PAGE_H
#define FOCAL_LIST_PAGE_H

#include "focal_action_kind.h"

struct Focal_Theme;

#define FOCAL_TEXT_UNITS 48
#define FOCAL_TEXT_BYTES (4 * FOCAL_TEXT_UNITS)
#ifdef FM_XPP_NATIVE_FOCAL_MENU
#define FOCAL_TABS 56
#else
#define FOCAL_TABS 16
#endif

/* The screen being presented, shared by focus rendering and observation. */
enum Focal_ScreenKind {
    FOCAL_SCREEN_LIST, FOCAL_SCREEN_POPUP, FOCAL_SCREEN_WINDOW,
    FOCAL_SCREEN_CHECKLIST, FOCAL_SCREEN_FULL_PAGE, FOCAL_SCREEN_EDITOR,
    FOCAL_SCREEN_LIVE_PICKER, FOCAL_SCREEN_GRID, FOCAL_SCREEN_CONFIRMATION, FOCAL_SCREEN_FEATURE,
    FOCAL_SCREEN_FRAMES,
};

enum Focal_FocusScope {
    FOCAL_FOCUS_SCOPE_ROWS,
    FOCAL_FOCUS_SCOPE_TABS,
    FOCAL_FOCUS_SCOPE_POPUP,
};
#define FOCAL_LIST_ROWS 10
/* Most rows the rows layer's window holds: the visible rows, the rows of a
 * motion's margin and a spring's target. Cells are keyed per row. */
#define FOCAL_LIST_WINDOW_ROWS 28
/* Popup option rows take element ids from this base. */
#define FOCAL_LIST_ROW_ID_CAPACITY FOCAL_LIST_WINDOW_ROWS
#define FOCAL_HINTS 4
#define FOCAL_TIME_ZONE_ROWS 2

enum Focal_RowKind {
    FOCAL_ROW_KIND_STANDARD,
    FOCAL_ROW_KIND_CENTERED_CAPTION,
    FOCAL_ROW_KIND_CHECKBOX_OFF,
    FOCAL_ROW_KIND_CHECKBOX_ON,
};

/* Asset roles are the stable vocabulary shared by menu data and renderers.
 * Firmware-specific glyph and vector IDs live in assets_x70_110. */
enum Focal_AssetRole {
    FOCAL_ASSET_NONE,
    FOCAL_ASSET_HOME,
    FOCAL_ASSET_DESTINATION,
    FOCAL_ASSET_SCROLL_UP,
    FOCAL_ASSET_SCROLL_DOWN,
    FOCAL_ASSET_CHEVRON,
    FOCAL_ASSET_BACK,
    FOCAL_ASSET_DATE_TIME,
    FOCAL_ASSET_TIME_DIFFERENCE,
    FOCAL_ASSET_LANGUAGE,
    FOCAL_ASSET_RESET,
    FOCAL_ASSET_SOUND_FLASH,
    FOCAL_ASSET_SOUND_SETUP,
    FOCAL_ASSET_SCREEN_SETUP,
    FOCAL_ASSET_SCENE_POSITION,
    FOCAL_ASSET_AUTOFOCUS_SETTING,
    FOCAL_ASSET_ISO,
    FOCAL_ASSET_IMAGE_SIZE,
    FOCAL_ASSET_IMAGE_QUALITY,
    FOCAL_ASSET_DYNAMIC_RANGE,
    FOCAL_ASSET_FILM_SIMULATION,
    FOCAL_ASSET_TAB_CAMERA_1,
    FOCAL_ASSET_TAB_CAMERA_2,
    FOCAL_ASSET_TAB_CAMERA_3,
    FOCAL_ASSET_TAB_CAMERA_4,
    FOCAL_ASSET_TAB_CAMERA_5,
    FOCAL_ASSET_TAB_SETUP_1,
    FOCAL_ASSET_TAB_SETUP_2,
    FOCAL_ASSET_TAB_SETUP_3,
    FOCAL_ASSET_TAB_PLAYBACK_1,
    FOCAL_ASSET_TAB_PLAYBACK_2,
    FOCAL_ASSET_TAB_PLAYBACK_3,
    FOCAL_ASSET_SELF_TIMER,
    FOCAL_ASSET_INTERVAL_TIMER_SHOOTING,
    FOCAL_ASSET_WHITE_BALANCE,
    FOCAL_ASSET_COLOR,
    FOCAL_ASSET_SHARPNESS,
    FOCAL_ASSET_HIGHLIGHT_TONE,
    FOCAL_ASSET_SHADOW_TONE,
    FOCAL_ASSET_FILM_STANDARD,
    FOCAL_ASSET_FILM_VIVID,
    FOCAL_ASSET_FILM_SOFT,
    FOCAL_ASSET_FILM_CLASSIC_CHROME,
    FOCAL_ASSET_FILM_PRO_NEG_HIGH,
    FOCAL_ASSET_FILM_PRO_NEG_STANDARD,
    FOCAL_ASSET_FILM_MONOCHROME,
    FOCAL_ASSET_FILM_MONOCHROME_YELLOW,
    FOCAL_ASSET_FILM_MONOCHROME_RED,
    FOCAL_ASSET_FILM_MONOCHROME_GREEN,
    FOCAL_ASSET_FILM_SEPIA,
    FOCAL_ASSET_FLASH_AUTO,
    FOCAL_ASSET_FLASH_COMMANDER,
    FOCAL_ASSET_FLASH_FORCED,
    FOCAL_ASSET_FOCUS_STANDARD,
    FOCAL_ASSET_FOCUS_SPLIT_IMAGE,
    FOCAL_ASSET_FOCUS_PEAKING_STYLE_1,
    FOCAL_ASSET_FOCUS_PEAKING_STYLE_2,
    FOCAL_ASSET_FOCUS_PEAKING_STYLE_3,
    FOCAL_ASSET_FOCUS_PEAKING_STYLE_4,
    FOCAL_ASSET_FOCUS_PEAKING_STYLE_5,
    FOCAL_ASSET_FOCUS_PEAKING_STYLE_6,
    FOCAL_ASSET_IMAGE_SIZE_LARGE,
    FOCAL_ASSET_IMAGE_SIZE_MEDIUM,
    FOCAL_ASSET_IMAGE_SIZE_SMALL,
    FOCAL_ASSET_FILTER_TOY_CAMERA,
    FOCAL_ASSET_FILTER_MINIATURE,
    FOCAL_ASSET_FILTER_POP_COLOR,
    FOCAL_ASSET_FILTER_HIGH_KEY,
    FOCAL_ASSET_FILTER_LOW_KEY,
    FOCAL_ASSET_FILTER_DYNAMIC_TONE,
    FOCAL_ASSET_FILTER_SOFT_FOCUS,
    FOCAL_ASSET_FILTER_PARTIAL_RED,
    FOCAL_ASSET_FILTER_PARTIAL_ORANGE,
    FOCAL_ASSET_FILTER_PARTIAL_YELLOW,
    FOCAL_ASSET_FILTER_PARTIAL_GREEN,
    FOCAL_ASSET_FILTER_PARTIAL_BLUE,
    FOCAL_ASSET_FILTER_PARTIAL_PURPLE,
    FOCAL_ASSET_WHITE_BALANCE_CUSTOM,
    FOCAL_ASSET_WHITE_BALANCE_COLOR_TEMPERATURE,
    FOCAL_ASSET_WHITE_BALANCE_DAYLIGHT,
    FOCAL_ASSET_WHITE_BALANCE_SHADE,
    FOCAL_ASSET_WHITE_BALANCE_FLUORESCENT_1,
    FOCAL_ASSET_WHITE_BALANCE_FLUORESCENT_2,
    FOCAL_ASSET_WHITE_BALANCE_FLUORESCENT_3,
    FOCAL_ASSET_WHITE_BALANCE_INCANDESCENT,
    FOCAL_ASSET_WHITE_BALANCE_UNDERWATER,
    FOCAL_ASSET_VOLUME_HIGH,
    FOCAL_ASSET_VOLUME_MEDIUM,
    FOCAL_ASSET_VOLUME_LOW,
    FOCAL_ASSET_LANGUAGE_ENGLISH,
    FOCAL_ASSET_LANGUAGE_FRENCH,
    FOCAL_ASSET_LANGUAGE_GERMAN,
    FOCAL_ASSET_LANGUAGE_SPANISH,
    FOCAL_ASSET_LANGUAGE_PORTUGUESE,
    FOCAL_ASSET_LANGUAGE_ITALIAN,
    FOCAL_ASSET_LANGUAGE_DUTCH,
    FOCAL_ASSET_LANGUAGE_RUSSIAN,
    FOCAL_ASSET_LANGUAGE_ARABIC,
    FOCAL_ASSET_LANGUAGE_CHINESE_SIMPLIFIED,
    FOCAL_ASSET_LANGUAGE_CHINESE_TRADITIONAL,
    FOCAL_ASSET_LANGUAGE_KOREAN,
    FOCAL_ASSET_LANGUAGE_JAPANESE,
    FOCAL_ASSET_LANGUAGE_TURKISH,
    FOCAL_ASSET_LANGUAGE_DANISH,
    FOCAL_ASSET_LANGUAGE_NORWEGIAN,
    FOCAL_ASSET_LANGUAGE_SWEDISH,
    FOCAL_ASSET_LANGUAGE_FINNISH,
    FOCAL_ASSET_LANGUAGE_POLISH,
    FOCAL_ASSET_LANGUAGE_HUNGARIAN,
    FOCAL_ASSET_LANGUAGE_CZECH,
    FOCAL_ASSET_LANGUAGE_SLOVAK,
    FOCAL_ASSET_LANGUAGE_UKRAINIAN,
    FOCAL_ASSET_LANGUAGE_LITHUANIAN,
    FOCAL_ASSET_LANGUAGE_GREEK,
    FOCAL_ASSET_LANGUAGE_THAI,
    FOCAL_ASSET_LANGUAGE_PERSIAN,
    FOCAL_ASSET_LANGUAGE_INDONESIAN,
    FOCAL_ASSET_LANGUAGE_ROMANIAN,
    FOCAL_ASSET_LANGUAGE_VIETNAMESE,
    FOCAL_ASSET_LANGUAGE_HEBREW,
    FOCAL_ASSET_LANGUAGE_LATVIAN,
    FOCAL_ASSET_LANGUAGE_BULGARIAN,
    FOCAL_ASSET_LANGUAGE_SERBIAN,
    FOCAL_ASSET_LANGUAGE_KAZAKH,
    FOCAL_ASSET_SCENE_ADVANCED_AUTO,
    FOCAL_ASSET_SCENE_PORTRAIT,
    FOCAL_ASSET_SCENE_PORTRAIT_ENHANCER,
    FOCAL_ASSET_SCENE_LANDSCAPE,
    FOCAL_ASSET_SCENE_SPORT,
    FOCAL_ASSET_SCENE_NIGHT,
    FOCAL_ASSET_SCENE_NIGHT_TRIPOD,
    FOCAL_ASSET_SCENE_FIREWORKS,
    FOCAL_ASSET_SCENE_SUNSET,
    FOCAL_ASSET_SCENE_SNOW,
    FOCAL_ASSET_SCENE_BEACH,
    FOCAL_ASSET_SCENE_UNDERWATER,
    FOCAL_ASSET_SCENE_PARTY,
    FOCAL_ASSET_SCENE_FLOWER,
    FOCAL_ASSET_SCENE_TEXT,
    FOCAL_ASSET_FACE_DETECTION,
    /* A stock menu tab by what it holds (fm_stock_menu_pages.h's enum
     * FM_StockMenuTab), for bodies whose catalog names its tabs:
     * Focal_tabRole maps one to the other. */
    FOCAL_ASSET_TAB_IMAGE_QUALITY,
    FOCAL_ASSET_TAB_AF_MF,
    FOCAL_ASSET_TAB_SHOOTING,
    FOCAL_ASSET_TAB_FLASH,
    FOCAL_ASSET_TAB_MOVIE,
    FOCAL_ASSET_TAB_AUDIO,
    FOCAL_ASSET_TAB_TIME_CODE,
    FOCAL_ASSET_TAB_SETUP,
    FOCAL_ASSET_TAB_NETWORK,
    FOCAL_ASSET_TAB_MY_MENU,
    FOCAL_ASSET_TAB_PLAYBACK,
};

/* The role of a stock menu tab by its number in fm_stock_menu_pages.h (enum
 * FM_StockMenuTab): the roles above in that enum's order; NONE for none. */
static inline enum Focal_AssetRole Focal_tabRole(unsigned int identity)
{
    return identity >= 1u && identity <= 11u ? (enum Focal_AssetRole)(FOCAL_ASSET_TAB_IMAGE_QUALITY + identity - 1u)
                                             : FOCAL_ASSET_NONE;
}

enum Focal_AccentKind {
    FOCAL_ACCENT_BLUE,
    FOCAL_ACCENT_RED,
    FOCAL_ACCENT_GREEN,
    FOCAL_ACCENT_PURPLE,
    FOCAL_ACCENT_MY_MENU,
};

struct Focal_Text {
    char utf8[FOCAL_TEXT_BYTES];
};

/* Truncate text to the cell; null text clears it. */
void Focal_textSet(struct Focal_Text *out, const char *text);

struct Focal_Row {
    union {
        enum Focal_AssetRole icon_role;  /* leading list-row icon */
        enum Focal_AssetRole label_role; /* semantic label icon on editor rows */
    };
    unsigned int icon_vector;         /* unmapped stock artwork id (0xff...) */
    unsigned int icon_glyph;          /* unmapped leading stock glyph */
    struct Focal_Text label, value;    /* label without that glyph */
    enum Focal_AssetRole value_vector_role; /* value image role */
    enum Focal_AssetRole value_icon_role;   /* value glyph role */
    unsigned int value_vector;        /* unmapped value artwork id (0xff...) */
    unsigned int value_glyph;         /* unmapped leading glyph of the value text */
    unsigned char disabled, opens, kind;
    unsigned char action_kind; /* enum Focal_ItemKind */
    unsigned char label_width; /* stock's label scale, percent; 0 is 100 */
    /* A smaller, muted caption in the theme's description/detail face. */
    unsigned char label_secondary;
    /* Custom settings carry this row's setting: its value draws in the
     * custom-setting color, or its chevron when it shows no value. */
    unsigned char custom;
    unsigned char value_differs;
    /* Widest a text value draws, in pixels, clipped beyond; 0 is unlimited. */
    unsigned short value_max_width;
    /* value_vector sits at the left of a wider canvas (the X-T20's WHITE
     * BALANCE icons): the value column takes only its painted width, so the
     * icon lines up with the other rows' values. */
    unsigned char value_vector_trim;
    /* Pixels icon_vector draws tall, centered in the icon's cell; 0 is the
     * theme's height. */
    unsigned char icon_vector_height;
};

struct Focal_Hint {
    enum Focal_AssetRole icon_role;
    struct Focal_Text text;
};

struct Focal_ListScrollbar {
    unsigned short length;
    unsigned short width_16ths; /* camera pixels in 1/16 increments */
    unsigned char visible;
    unsigned short offset; /* handle start in pixels from the viewport top */
};

#define FOCAL_POPUP_ROWS 8

/* An option popup open over the page: the
 * page behind is drawn dimmed; rows are the leaf node's record word 1. */
struct Focal_Popup {
    unsigned char open;                /* 0 = no popup */
    unsigned char row_count, cursor;   /* visible rows; cursor row in the window */
    unsigned char current;             /* saved-value row, or 0xff outside window */
    unsigned char scrollable;
    struct Focal_ListScrollbar scrollbar;
    enum Focal_AssetRole back_role;
    struct Focal_Row rows[FOCAL_POPUP_ROWS];
    unsigned char accent_kind;
};

enum Focal_PageKind {
    FOCAL_PAGE_KIND_LIST,
    FOCAL_PAGE_KIND_VALUE_LIST,
};

enum Focal_ControlKind {
    FOCAL_CONTROL_KIND_NONE,
    FOCAL_CONTROL_KIND_TIME_DIFFERENCE,
    FOCAL_CONTROL_KIND_DATE_TIME,
};

/* Numeric control attached to a value-list page. Values and bounds are in
 * minutes; sign, hours, and minutes preserve the camera's source fields. */
struct Focal_Control {
    int kind, value, minimum, maximum, step, field_cursor;
    int sign, hours, minutes;
    int year, month, day, hour, minute, am_pm;
};

/* Value-list pages and popups are mutually exclusive. Keep their data in the
 * same ABI space; value-list rows use the page's ordinary row array. */
struct Focal_ValueList {
    unsigned char open;                 /* zero: this is not an option popup */
    unsigned char reserved[3];
    int option_keys[FOCAL_LIST_ROWS];
    unsigned char current;             /* saved/current value row, or 0xff off-page */
    struct Focal_Control control;
};

/* One row of a list's layout window: the model item it shows and, when the
 * list has prepared it, the prepared row. */
struct Focal_LayoutRow {
    const struct Focal_Row *row;
    unsigned int item;
};

/* The window's rows and where they sit. The rows stack's top is at (x, y)
 * in layout coordinates; window row first + i is `width` wide and occupies
 * [y + (first + i) * height, y + (first + i + 1) * height). The visible rows
 * are the window rows [visible_first, visible_first + visible_count), the rows
 * the scroll position shows; the rest of the window is margin. */
struct Focal_LayoutRows {
    struct Focal_LayoutRow rows[FOCAL_LIST_WINDOW_ROWS];
    unsigned int count;
    /* Index of the first row in the list's window. */
    unsigned int first;
    unsigned int visible_first, visible_count;
    float x, y, width, height;
    /* The values revision the rows were read at: a cell laid out at it stays
     * valid without preparing its row again. */
    unsigned int values;
    /* A row with no `row` is prepared through `prepare` from model item
     * `item`; the pointer stays valid while the window's rows are resolved. */
    void *view;
    const struct Focal_Row *(*prepare)(void *view, unsigned int item);
};

struct Focal_ListPage {
    unsigned int node;
    struct Focal_Text title;
    /* The mode badge's stock icon glyph (U+F02D to U+F030); 0 when the page has none. */
    unsigned int badge_glyph;
    unsigned int badge_color; /* RGBA mode box, including a box without a glyph */
    enum Focal_AssetRole tabs[FOCAL_TABS];
    unsigned char tab_count, tab;
    unsigned char row_count, cursor;
    unsigned char page, pages;
    struct Focal_Row rows[FOCAL_LIST_ROWS];
    unsigned char footer_count;
    struct Focal_Hint footer[FOCAL_HINTS];
    unsigned char page_rows;
    union {
        struct Focal_Popup popup;
        struct Focal_ValueList value_list;
    };
    unsigned char accent_kind;
    enum Focal_FocusScope focus_scope;
    unsigned char page_kind;
    unsigned char more_above, more_below;
    struct Focal_ListScrollbar rows_scrollbar;
    unsigned short visible_scroll;
};

/* Resident artwork in the title bar's trailing value slot. Dimensions are
 * the source bounds; the shared title component preserves their aspect ratio. */
struct Focal_TitleArtwork {
    unsigned int id;
    unsigned short width, height;
};

struct Focal_Theme;
/* The app's full-page frame (title band and back marker for a stock title
 * resource) around a page body. */
typedef void (*Focal_PageFrameFn)(unsigned int title_resource,
                                  void (*body)(const void *), const void *props);

#endif
