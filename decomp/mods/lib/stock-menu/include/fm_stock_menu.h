#ifndef FM_STOCK_MENU_H
#define FM_STOCK_MENU_H

/* The camera's menus as a catalog, read in place: its shooting, set-up and
 * playback pages, their rows and named places, and the owner's Q and
 * function-button layouts. Nothing here is a copy of stock's tables; every
 * read walks the live catalog.
 *
 * A page id names one of stock's tables for this boot; a row id names one
 * row of one page for this boot. Zero is none. A setting that stock lists in
 * more than one place has a distinct row id at each occurrence.
 *
 * Reads answer 1 on success, 0 for absent or unsupported, and -1 when the
 * live catalog cannot be read. They run on the UI task; callers keep ids, not
 * native pointers.
 *
 * Setting values, choices and availability are stock-settings' business;
 * this service only says which setting a row edits. Showing a screen stock
 * draws itself is stock-screens' business. The menu tree Focal UI presents is
 * menu-tree's, fed by a body adapter that reads the same tables (see
 * fm_stock_menu_native.h). */

typedef unsigned int FM_StockMenuPage;    /* 0 means none */
typedef unsigned int FM_StockMenuRow;     /* 0 means none */
typedef unsigned int FM_StockMenuPlace;   /* named place, 0 means none */
typedef unsigned int FM_StockSetting;     /* stock-settings identity */
#ifndef FM_STOCK_RESOURCE_DEFINED
#define FM_STOCK_RESOURCE_DEFINED
typedef unsigned int FM_StockResource;    /* stock-resources handle */
#endif

enum FM_StockMenuRoot {
    FM_STOCK_MENU_SHOOTING, FM_STOCK_MENU_SETUP, FM_STOCK_MENU_PLAYBACK,
    FM_STOCK_MENU_MOVIE,                /* where a body keeps a movie menu of its own */
    FM_STOCK_MENU_ROOTS
};

enum FM_StockMenuKind {
    FM_STOCK_MENU_PAGE, FM_STOCK_MENU_SETTING, FM_STOCK_MENU_COMMAND,
    FM_STOCK_MENU_INFO
};

/* A named place in stock's menus, the same occurrence on every body. Zero is
 * none. A place a body does not have reads as absent. The numbering is the
 * menu-tree id space's: place N names the same menu id on every body. */
enum FM_StockMenuPlace {
    FM_STOCK_MENU_PLACE_NONE = 0,
    FM_STOCK_MENU_PLACE_SHOOTING,       /* the shooting menu */
    FM_STOCK_MENU_PLACE_SETUP,          /* the set-up menu */
    FM_STOCK_MENU_PLACE_PLAYBACK,       /* the playback menu */
    FM_STOCK_MENU_PLACE_SCREEN_SETUP,   /* SCREEN SET-UP, in the set-up menu */
    FM_STOCK_MENU_PLACE_SAVE_DATA,      /* SAVE DATA SET-UP, in the set-up menu */
    FM_STOCK_MENU_PLACE_POWER_MANAGEMENT,
    FM_STOCK_MENU_PLACE_AF_MF,          /* AF/MF SETTING, in the shooting menu */
    FM_STOCK_MENU_PLACE_MOVIE,          /* MOVIE SET-UP, in the shooting menu */
    FM_STOCK_MENU_PLACE_RAW_CONVERSION, /* RAW CONVERSION, in the playback menu */
    FM_STOCK_MENU_PLACE_BUTTON_DIAL,    /* BUTTON/DIAL SETTING, in the set-up menu */
    FM_STOCK_MENU_PLACE_EDIT_CUSTOM_SETTING,
    FM_STOCK_MENU_PLACE_SELECT_CUSTOM_SETTING,
    FM_STOCK_MENU_PLACE_SHOOTING_FILM_SIMULATION,
    FM_STOCK_MENU_PLACE_RAW_FILM_SIMULATION,
    FM_STOCK_MENU_PLACE_HIGHLIGHT_TONE,
    FM_STOCK_MENU_PLACE_SHADOW_TONE,
    FM_STOCK_MENU_PLACE_NOISE_REDUCTION,
    FM_STOCK_MENU_PLACE_RAW_SHARPNESS,
    FM_STOCK_MENU_PLACE_DYNAMIC_RANGE,
    FM_STOCK_MENU_PLACE_FILM_SIMULATION_BKT,
    FM_STOCK_MENU_PLACE_WIDE_CONVERSION_LENS,
    FM_STOCK_MENU_PLACE_IMAGE_SIZE,
    FM_STOCK_MENU_PLACE_AE_AF_LOCK_MODE,
    FM_STOCK_MENU_PLACE_IMAGE_QUALITY,
    FM_STOCK_MENU_PLACE_LONG_EXPOSURE_NR,
    FM_STOCK_MENU_PLACE_SCENE_POSITION,
    FM_STOCK_MENU_PLACE_ISO,
    FM_STOCK_MENU_PLACE_PHOTOMETRY,
    FM_STOCK_MENU_PLACE_WHITE_BALANCE,
    FM_STOCK_MENU_PLACE_COLOR,
    FM_STOCK_MENU_PLACE_SHARPNESS,
    FM_STOCK_MENU_PLACE_MF_ASSIST,
    FM_STOCK_MENU_PLACE_INTERLOCK_SPOT_AE_FOCUS_AREA,
    FM_STOCK_MENU_PLACE_TOUCH_SCREEN_MODE,
    FM_STOCK_MENU_PLACE_DIGITAL_FOCAL_LENGTH,
    FM_STOCK_MENU_PLACE_SELF_TIMER,
    FM_STOCK_MENU_PLACE_SHUTTER_TYPE,
    FM_STOCK_MENU_PLACE_INTERVAL_TIMER_SHOOTING,
    FM_STOCK_MENU_PLACE_WIRELESS_COMMUNICATION,
    FM_STOCK_MENU_PLACE_FLASH_SETUP,
    FM_STOCK_MENU_PLACE_AE_AF_LOCK_BUTTON,
    FM_STOCK_MENU_PLACE_CONTROL_RING_SETTING,
    FM_STOCK_MENU_PLACE_AE_BKT_DRIVE,    /* AE BKT row in DRIVE */
    FM_STOCK_MENU_PLACE_MY_MENU,         /* MY MENU tab, where a body maps one */
    FM_STOCK_MENU_PLACE_MOUNT_ADAPTOR_SETTING,
    FM_STOCK_MENU_PLACE_LENS_MODULATION_OPTIMIZER,
    FM_STOCK_MENU_PLACE_IS_MODE,
    FM_STOCK_MENU_PLACE_SHOOT_WITHOUT_LENS,
    FM_STOCK_MENU_PLACE_APERTURE_SETTING,
    FM_STOCK_MENU_PLACE_MOVIE_MODE,     /* MOVIE MODE, in the movie menu */
    FM_STOCK_MENU_PLACE_COUNT
};

/* What a body's layouts can answer before enumeration: a layout the body
 * lacks is distinguishable from an empty one. */
struct FM_StockMenuCapabilities { unsigned int q_layout, fn_layout; };

/* One row as stock lists it now. `caption` and `artwork` are stock-resources
 * handles; a caption carries the row's leading icon glyph. `child` is the
 * page the row opens, `setting` the setting it edits (one of them is zero
 * for a command or info row). `listed` is stock's live decision, not a
 * setting's availability. `key` is the row's key in its page's table and
 * `status` stock's row status: 0 or 1 shown, 2 disabled, 3 hidden. */
struct FM_StockMenuItem {
    FM_StockMenuRow id;
    enum FM_StockMenuKind kind;
    FM_StockResource caption, artwork;
    FM_StockMenuPage child;                  /* 0 if not a page */
    FM_StockSetting setting;                 /* 0 if not a setting */
    unsigned int listed;                     /* stock lists it now */
    unsigned int key;
    unsigned int status;
};

int FM_StockMenu_capabilities(struct FM_StockMenuCapabilities *out);
int FM_StockMenu_root(enum FM_StockMenuRoot root, FM_StockMenuPage *page);
int FM_StockMenu_place(FM_StockMenuPlace place, FM_StockMenuRow *row);
int FM_StockMenu_rowCount(FM_StockMenuPage page, unsigned int *count);
int FM_StockMenu_row(FM_StockMenuPage page, unsigned int index,
                     struct FM_StockMenuItem *item);
int FM_StockMenu_find(FM_StockMenuRow row, struct FM_StockMenuItem *item);
/* The page and row index a row id names, for callers that walk the page. */
int FM_StockMenu_rowPage(FM_StockMenuRow row, FM_StockMenuPage *page, unsigned int *index);
/* The row that opens `page` in its parent page, or 0 for a top-level page. */
int FM_StockMenu_parent(FM_StockMenuPage page, FM_StockMenuPage *parent, unsigned int *index);
/* The row whose key in `page`'s table is `key`. */
int FM_StockMenu_rowByKey(FM_StockMenuPage page, unsigned int key, FM_StockMenuRow *row);
/* The stock setting a page addresses, or 0 when it has none. */
int FM_StockMenu_pageSetting(FM_StockMenuPage page, FM_StockSetting *setting);

/* What stock's menu shows for a setting whose row opens a page of choices,
 * where a body's tables hold it (0 where they do not). The rows of that
 * page are the choices: a choice's caption is its name in the list, and a
 * choice without caption or artwork that opens a page stands for that page's
 * choices.
 *
 * rowChoice: the key of the choice in use, one row of the page `row` opens.
 * rowValue: what stock writes beside the setting's row while choice `row` is
 * in use, a text or an artwork (either may be zero).
 * rowHelp: stock's description of `row`. */
int FM_StockMenu_rowChoice(FM_StockMenuRow row, unsigned int *key);
int FM_StockMenu_rowValue(FM_StockMenuRow row, FM_StockResource *text, FM_StockResource *artwork);
int FM_StockMenu_rowHelp(FM_StockMenuRow row, FM_StockResource *text);

unsigned int FM_StockMenu_qCount(void);
int FM_StockMenu_qSetting(unsigned int slot, FM_StockSetting *setting);
/* A Q tile's current option key, and its option table. */
int FM_StockMenu_qKey(unsigned int slot, unsigned int *key);
/* Visit listed options in order with their live availability. Return zero
 * from the visitor to stop. No option data is retained across calls. */
typedef int (*FM_StockMenuQVisitor)(void *context, unsigned int key, unsigned int allowed);
int FM_StockMenu_qVisitChoices(unsigned int slot, FM_StockMenuQVisitor visit, void *context);
int FM_StockMenu_qChoiceCount(unsigned int slot, unsigned int *count);
int FM_StockMenu_qChoiceKey(unsigned int slot, unsigned int index, unsigned int *key);
int FM_StockMenu_qChoiceAllowed(unsigned int slot, unsigned int key, unsigned int *allowed);
/* A record word of the Q tile's own row. */
int FM_StockMenu_qTileRecord(unsigned int slot, unsigned int word, FM_StockResource *resource);
/* A record word of option `key` in the Q tile holding `setting`. */
int FM_StockMenu_qRecord(FM_StockSetting setting, unsigned int key, unsigned int word,
                         FM_StockResource *resource);

unsigned int FM_StockMenu_fnCount(void);
int FM_StockMenu_fnSetting(unsigned int button, FM_StockSetting *setting);

#endif
