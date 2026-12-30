#ifndef X70_RECIPES_H
#define X70_RECIPES_H
#include <stdint.h>
#include "x70_stock_choices.h"
#include "../include/fm_bits.h"
#include "../lib/custom-settings/include/fm_custom_setting.h"
#include "../lib/recipe-files/include/fm_recipe_names.h"

#define RECIPES_NAME_MAX (FM_RECIPE_NAME - 1)
#define RECIPES_TEXT_SIZE (FM_RECIPE_FILE_BYTES + 1) /* and a terminating NUL */
#define RECIPES_FILES_MAX 255
/* A folder listing also holds SAVING.TMP beside the settings. */
#define RECIPES_LISTING_MAX (RECIPES_FILES_MAX+2)
#define RECIPES_ISSUES_MAX 32

enum recipes_key {
    RECIPE_FILM, RECIPE_DR, RECIPE_WB, RECIPE_KELVIN, RECIPE_RED, RECIPE_BLUE,
    RECIPE_HIGHLIGHT, RECIPE_SHADOW, RECIPE_COLOR, RECIPE_SHARPNESS, RECIPE_NR,
    RECIPE_ISO, RECIPE_AUTO1_BASE, RECIPE_AUTO1_MAX, RECIPE_AUTO1_SHUTTER,
    RECIPE_AUTO2_BASE, RECIPE_AUTO2_MAX, RECIPE_AUTO2_SHUTTER,
    RECIPE_AUTO3_BASE, RECIPE_AUTO3_MAX, RECIPE_AUTO3_SHUTTER, RECIPE_EV,
    RECIPE_KEYS
};
/* A set of recipe keys, and a set of recipe fields: the keys, then one field
 * per enrolled custom setting (lib/custom-settings), a mod-owned setting such
 * as HALATION. Both sets grow with RECIPE_KEYS and FM_CUSTOM_SETTINGS, so new
 * keys and custom settings need no change here. */
FM_BITS_DECLARE(recipe_keys, RECIPE_KEYS);
#define RECIPE_CUSTOM_FIELD(id) (RECIPE_KEYS + (id))
#define RECIPE_FIELDS (RECIPE_KEYS + FM_CUSTOM_SETTINGS)
FM_BITS_DECLARE(recipe_fields, RECIPE_FIELDS);
struct x70_dialog_review_row;
struct FM_RecipeSummary;
struct recipe;
/* Review rows for the custom settings in `fields` whose values differ: at most
 * FM_CUSTOM_VALUES. The row texts stay valid until the next call. */
int recipes_custom_rows(const struct recipe *before, const struct recipe *after, const struct recipe_fields *fields,
                        struct x70_dialog_review_row *rows);
enum recipes_issue_kind { RECIPE_UNKNOWN = 1, RECIPE_BAD_VALUE, RECIPE_DUPLICATE,
    RECIPE_UNAVAILABLE, RECIPE_MISSING_FILM, RECIPE_SYNTAX };
/* SHARPNESS and NOISE REDUCTION have no setting below -2 on this body: a recipe
 * may name -3 or -4 (the file keeps the number) and the camera applies -2. */
static inline int recipes_applied_value(int key, int value)
{ return (key == RECIPE_SHARPNESS || key == RECIPE_NR) && value < -2 ? -2 : value; }
#define RECIPES_ICON_LIBRARY 0xf09d /* book */
/* What marks CURRENT in a menu's title bar: its favorite slot, 1 to 7; or 0
 * with *icon the icon LIBRARY files show, for a file in no slot; or 0 with
 * *icon 0 when nothing is selected. */
unsigned int recipes_current_mark(unsigned int *icon);
/* Custom settings carry this stock setting (a row of EDIT/CHECK). */
int recipes_carries_setting(unsigned int setting);
extern const char *const recipes_keys[RECIPE_KEYS];
extern const unsigned short recipes_kelvins[], recipes_isos[], recipes_shutters[];
struct recipes_issue { int line, kind; char key[32]; };
struct recipes_report {
    int count, total, applied;
    struct recipes_issue issues[RECIPES_ISSUES_MAX];
};
/* Values use readable units: ISO numbers / -1..-3 for Auto, Kelvin,
 * signed tone and tuning, shutter denominator, EV in thirds. */
struct recipe {
    struct recipe_keys present;
    int values[RECIPE_KEYS];
    char name[RECIPES_NAME_MAX + 1];
    char film[RECIPES_NAME_MAX + 1];
    x70_stock_choice_snapshot stock_choices;
    /* Every enrolled custom setting's values. The ones SETTING CONTROL
     * leaves GLOBAL hold what the file says and are never applied. */
    struct FM_CustomValues custom;
    int protected; /* the file's write guard, never a value */
};
/* Storage and places (design.md, "v3 interfaces"). The catalog lists both
 * FUJIMOD\CSETTING and FUJIMOD\RECIPES; new files go to CSETTING. */
enum recipes_place { RECIPES_LIBRARY, RECIPES_FAVORITE, RECIPES_HIDDEN };
struct recipes_file {
    char file[13], name[RECIPES_NAME_MAX + 1];
    short film;
    unsigned char folder;    /* 0 CSETTING, 1 RECIPES */
    unsigned char protected; /* the file's write guard */
    unsigned char author;    /* recipes_author_name id, 0 for none */
    unsigned char original : 1;   /* credited (source_url) and not saved from another (based_on, remixed_by) */
    unsigned char unreadable : 1; /* its last read ended, and it is no recipe: damaged, an unsupported version or gone */
    unsigned char unread : 1;     /* its last read failed for another reason: the file may be good */
};
struct recipes_status {
    volatile int busy, ready, result, generation;
    int active, count, seen, ev_present, ev_thirds;
    int current;             /* catalog index of CURRENT, or -1 */
    struct recipes_report report;
};
extern struct recipes_status recipes_status;
/* Pin map c1..c7 plus CURRENT (a filename, so a library file survives a
 * restart) and AUTO-UPDATE CURRENT. stock_imported: the SD card's first
 * catalog read copied the camera's own C1..C7 (card.c IMPORT_NEXT). */
struct recipes_slots {
    char file[7][13];
    char current[13];
    int active, auto_update, stock_imported;
};
extern struct recipes_slots recipes_slots;
extern int recipes_auto_update;
extern struct x70_settings_file recipes_settings;
extern struct recipes_file recipes_files[RECIPES_FILES_MAX];
int recipes_catalog_count(void);
const struct recipes_file *recipes_catalog_file(int index);
int recipes_place(int index);              /* enum recipes_place */
int recipes_slot(int index);               /* 1..7 when a favorite, else 0 */
int recipes_slot_file(int slot);           /* catalog index in Cn, or -1 */
/* What choosing Cn gives. Only what the SD card answered decides for the
 * camera's own Cn: a read that failed (SD card busy, just inserted, removed
 * meanwhile) says nothing about the file, and never replaces a recipe. */
enum recipes_slot_state {
    RECIPES_SLOT_WAITS,      /* the catalog is loading or other SD card work runs: ask again */
    RECIPES_SLOT_UNREAD,     /* the SD card has not answered for its file yet */
    RECIPES_SLOT_RECIPE,     /* its recipe is resident */
    RECIPES_SLOT_NO_CARD,    /* the camera's own Cn: no SD card */
    RECIPES_SLOT_EMPTY,      /* the camera's own Cn: the SD card assigns no file */
    RECIPES_SLOT_UNREADABLE  /* the camera's own Cn: the file is not on the SD card, or was read and is no recipe */
};
enum recipes_slot_state recipes_slot_state(int slot);
/* Reads Cn's file, listed or not, so a file put back is found: once per choice
 * or preview. 0 also while that read runs already. */
int recipes_request_slot(int slot);
int recipes_reading(void);                 /* one file's read runs: resident recipes stay as they are */
int recipes_slots_retry(void);             /* 1 when the slot map could not be read; reads the catalog again */
/* A selection of the camera's own Cn in place of a catalog index. */
#define RECIPES_STOCK_TARGET(slot) (-1 - (slot))

/* Current (design.md, "v3 interfaces"). CURRENT is the loaded file plus its
 * slot; unsaved changes are the live settings that differ from its file. */
int recipes_current(void);                 /* catalog index, or -1 for NONE */
int recipes_select(int index);             /* SELECT AS CURRENT: apply, become CURRENT */
typedef void (*RecipesSelectionDone)(int result);
/* Reads Cn's file, then applies its recipe or the camera's own Cn. */
int recipes_select_slot(int slot, RecipesSelectionDone done);
int recipes_select_notify(int index, RecipesSelectionDone done);
void recipes_select_poll(void);            /* timer tick: post a loaded SELECT to the UI task */
int recipes_select_pending(void);          /* a SELECT waits for that tick, so the timer must run */
int recipes_select_slot_pending(void);     /* of those, a slot whose file is read first: it shows its own refusal */
int recipes_select_finish(void);           /* the posted apply; tests call it by symbol */
void recipes_unselect(void);               /* NONE; live settings stay */
/* Whether any live value differs from the file; those fields into `fields` (may be NULL). */
int recipes_differences(int index, struct recipe_fields *fields);
int recipes_save_changes(void);            /* CURRENT's live values into its file */
int recipes_reset_changes(void);           /* CURRENT's file values back to the camera */
int recipes_save_from_current(int index, const struct recipe_fields *fields);   /* those live fields into the file */
int recipes_edit_value(int index, int key, int choice);   /* EDIT/CHECK: file only */
/* EDIT/CHECK's keys: the recipe keys, then each custom setting value
 * (enum fm_custom_value_id) as RECIPES_EDIT_CUSTOM(value). */
#define RECIPES_EDIT_CUSTOM(value) (RECIPE_KEYS + (value))
#define RECIPES_EDIT_KEYS RECIPES_EDIT_CUSTOM(FM_CUSTOM_VALUES)
/* Custom value `value`'s caption for its stored form `stored`. */
const char *recipes_custom_text(unsigned int value, int stored, char *number);
int recipes_set_auto_update(int on);       /* persist AUTO-UPDATE CURRENT */

/* Decoded recipes: CURRENT and C1..C7 stay resident; any other file is
 * decoded on request into one working entry. recipes_status.generation
 * advances when a request completes. */
#define RECIPES_CACHE_MAX 9
struct recipes_document { struct recipe recipe; volatile int valid; short index; };
extern struct recipes_document recipes_documents[RECIPES_CACHE_MAX];
extern char recipes_loaded_file[13];
/* Cached boot captions never stand in for verified recipe documents. */
const char *FM_Recipes_favoriteName(int slot);
int FM_Recipes_bootSelection(void);
const struct recipe *recipes_recipe(int index);   /* 0 until resident */
int recipes_request(int index);                   /* 0 resident or started, <0 error */
/* The same for work nobody asked for just now: a file whose last read failed or
 * gave no recipe is left alone (-4), so nothing reads it again and again. */
int recipes_load(int index);
void recipes_cache_current(int index);            /* Current part: pin CURRENT */

/* Library views: 0 BY NAME, 1 ANY COLOR, 2 ANY MONOCHROME, 3 USES CUSTOM FILM,
 * 4 MY RECIPES: every file that is not a credited original (catalog indices
 * sorted by name); BY FILM SIMULATION and BY AUTHOR are groups. */
int recipes_view_count(int view);
int recipes_view_member(int view, int position);
int recipes_film_group_count(void);
int recipes_film_group(int group, int *film, int *first, int *count);
int recipes_film_group_member(int position);
/* BY AUTHOR: groups sorted by author, files without one last (author 0).
 * A file's author is an id into a table of RECIPES_AUTHORS_MAX names; a
 * file whose author does not fit the table has none. */
#define RECIPES_AUTHORS_MAX 32
int recipes_author_id(const char *author);   /* 0 for "" or a full table */
const char *recipes_author_name(int id);     /* "" for 0 */
int recipes_author_group_count(void);
int recipes_author_group(int group, int *author, int *first, int *count);
int recipes_author_group_member(int position);

/* Card operations: 0 started, -1 busy, -3 no card, -4 unavailable,
 * -5 full, -13 protected. Completion: recipes_status.busy clears and
 * recipes_status.result holds the outcome. slot 1..7 or 0 for LIBRARY;
 * an occupied slot's file moves to LIBRARY. */
/* Validate and enqueue an unchanged recipe document in CSETTING.
 * Completion and refusal are reported through recipes_status. */
int FM_Recipes_importDocument(const char *text, int length);
int recipes_create(const char *name, const struct recipe *source, int slot); /* source 0: live settings */
int recipes_write(int index, const struct recipe *values);   /* refuses protected */
int recipes_copy_to(int index, const struct recipe *values, int slot);   /* stock COPY; values 0: the file's */
int recipes_move_to(int index, int place, int slot);
int recipes_rename(int index, const char *name);
int recipes_erase(int index);
int recipes_erase_hidden(void);            /* every hidden unprotected file */
int recipes_set_protected(int index, int on);

/* Compatibility helpers used by the Current and Menu parts and by mods that
 * consume a loaded recipe. */
int recipes_find_file(const char *file);
const struct recipe *recipes_catalog_recipe(int index);
const struct recipe *recipes_pinned_recipe(int slot);
const struct recipe *recipes_loaded_recipe(void);
int recipes_is_loaded(int index);
int recipes_first_pin(int index);
const char *recipes_active_name(void);
void recipes_qfn_preview(int value);
void recipes_qfn_cancel(void);
void recipes_qfn_accept(void);
/* A Q/Fn preview whose slot's recipe was not cached at its step: the timer
 * tick requests it and posts the preview to the UI task once it is cached. */
int recipes_preview_waiting(void);
void recipes_preview_poll(void);
int recipes_recall_commit(unsigned int value); /* 0..6 = C1..C7; 7 = BASE */
/* A nonnegative return accepts the request. On the UI task, done receives 0
 * after the selection takes effect, or a negative result on cancel/failure. */
int recipes_recall_commit_notify(unsigned int value, RecipesSelectionDone done);
void recipes_recall_publish(unsigned int value);
int recipes_apply_preview(const struct recipe *);
void recipes_accept_file(int index, int slot);
void recipes_accept_stock(int slot, int result); /* the camera's own Cn is in use; no file is CURRENT */
int recipes_recall_stock(int slot);              /* apply the camera's own Cn and accept it */
void recipes_notice(int result);                 /* a refusal's text over REC for a moment */
void recipes_select_base(void);
void recipes_select_stock_number(int number);

#define RECIPES_VALUE_ROWS 20
struct recipes_field { int key, setting; unsigned int caption, icon; const char *label; };
extern const struct recipes_field recipes_fields[RECIPES_VALUE_ROWS];
void recipes_field_keys(struct recipe_keys *out);   /* the keys the value rows show */
/* The fields value row `row` shows and saves: its key, and the one stored
 * with it (KELVIN with WB, BLUE with RED). FILM for an out-of-range row. */
void recipes_row_fields(int row, struct recipe_fields *out);
const struct recipe *recipes_preview_recipe(void);
/* The ordinary settings at entry to the active Q/Fn preview transaction. */
const struct recipe *recipes_preview_entry(void);
int recipes_preview_changes(struct recipe_fields *fields);
int recipes_preview_selection(void);
int recipes_preview_restoring(void); /* the entry settings are being put back */
int recipes_preview_stock(void);     /* the preview shows the camera's own Cn, not a recipe */
int recipes_applying(void);                 /* a recipe's values are being applied */
int recipes_live_is_current(void);          /* live settings are CURRENT's, with the user's edits */
void recipes_preview_card_updated(void);
struct recipes_page_row {
    const char *label;
    unsigned int label_resource, icon_glyph, value_resource;
    int action, stock_setting;
    char value[64];
};
int recipes_recipe_rows(const struct recipe *, struct recipes_page_row *, int capacity);
void recipes_recipe_row(const struct recipe *, int row, struct recipes_page_row *);
void recipes_signed_text(char *out, int value);

/* Rows another mod adds above a custom setting's own actions (menu.c). They
 * are registered once at boot and asked for availability at each draw: 0
 * hides the row, 1 shows it enabled, 2 shows it disabled and draws
 * value_resource. `icon` is a FONT_ICON glyph or a stock resource. */
#define RECIPES_PAGE_ACTIONS 4
struct recipes_page_action {
    const char *label;
    unsigned int icon;
    unsigned int (*value_resource)(void);
    int (*available)(void);
    void (*activate)(void);
    /* 0, or the declared action (FM_ACTION_<name>) whose value row this is
     * on the menu tree: a row that offers options, which `activate` cannot.
     * Stock's menu style shows no row for it; the mod parents its own record
     * on recipes_setting_page. The action's functions are given the row,
     * and Recipes_rowSetting says which setting it is for. */
    unsigned int tree_action;
    /* A Focal-only page whose view draws the row's selected recipe. */
    unsigned int tree_view;
};
int recipes_page_action_register(const struct recipes_page_action *);
int recipes_page_action_count(void);

/* A chooser session (menu.c): the caller opens the custom setting tree and
 * every setting page grows one top row. `select` receives the catalog index
 * of the setting on screen; `removing` turns that row into `remove`. After
 * the action the tree ascends to its root and runs `return_to`, where the
 * caller puts its own list back. */
struct recipes_chooser {
    const char *select_label;
    const char *remove_label;
    int removing;
    unsigned int icon;
    void (*select)(int index);
    void (*remove)(void);
    void (*return_to)(void);
};
int recipes_chooser_open(const struct recipes_chooser *);
void recipes_chooser_close(void);
const struct recipes_chooser *recipes_chooser(void);
/* The setting a following descent into recipes_setting_page shows. */
void recipes_menu_setting(int index);
int recipes_menu_setting_index(void);
/* A mod whose own row opens recipes_root lists its rows there in place of
 * the tree's, from this key up to ROOT_LIBRARY_HEADING; the page opens on
 * the row with this key. */
#define RECIPES_ROOT_CONSUMER_KEY 13
/* A setting's own rows on the menu tree, for another mod's page that shows
 * a setting: what the page of catalog file `index` lists, without the
 * chooser's row and other mods' rows, which the mod listing them adds for
 * itself. The mod's ROWS functions answer with these for a parent or item
 * of 0x100 and above (handles below are the mod's own), giving
 * Recipes_settingPage(index) for its page of the setting, and Recipes_rowNode
 * describes each row. */
struct FM_MenuNode;
uint32_t Recipes_settingPage(int index);
int Recipes_settingRowCount(uint32_t parent);
uint32_t Recipes_settingRowItem(uint32_t parent, int index);
uint32_t Recipes_settingRowParent(uint32_t item);
void Recipes_rowNode(uint32_t item, struct FM_MenuNode *out);
/* The catalog file a row of a setting's page is for. */
int Recipes_rowSetting(uint32_t item);

/* In-place editing (edit.c): choice popups over the saved file. Each choice
 * writes the file; the live settings are never touched. */
#define RECIPES_EDIT_CHOICES 64
/* The most choices each value row offers, in recipes_fields order (page.c):
 * raw_candidate's ranges (edit.c). A tone row adds tone-steps' extension
 * choices (eight half steps; four for COLOR). Each row's popup reserves this
 * many entries in lib/menu, so a row reserves only what it can list. */
#define RECIPES_ISO_CHOICES (3+24)          /* AUTO 1-3, then recipes_isos */
#define RECIPES_DR_CHOICES 4
#define RECIPES_FILM_CHOICES RECIPES_EDIT_CHOICES
#define RECIPES_WB_CHOICES (9+31)           /* presets, then recipes_kelvins */
#define RECIPES_SHIFT_CHOICES 19            /* -9..9 */
#define RECIPES_TONE_CHOICES 5              /* -2..2 */
#define RECIPES_COLOR_CHOICES (RECIPES_TONE_CHOICES+4)
#define RECIPES_TONE_STEP_CHOICES (RECIPES_TONE_CHOICES+8)
#define RECIPES_AUTO_BASE_CHOICES 24        /* recipes_isos */
#define RECIPES_AUTO_MAX_CHOICES 5
#define RECIPES_AUTO_SHUTTER_CHOICES 15     /* recipes_shutters */
const struct recipe *recipes_edit_open(int index); /* file whose choice popup is open */
int recipes_edit_count(int key);
const struct recipe *recipes_edit_candidate(int key, int choice);
int recipes_edit_current(int key);
int recipes_value_valid(int key,int value);
struct FM_RecipeEditorStore;
int recipes_edit_store_open(int index, struct FM_RecipeEditorStore *out);
int recipes_edit_store_pending(void);
int recipes_edit_store_flush(void);
int recipes_edit_store_custom(struct recipe *, unsigned int value, unsigned int position);
unsigned int recipes_edit_key(const struct recipe *, int key);
int recipes_edit_choose_key(struct recipe *, int key, unsigned int choice);
int recipes_scope_update(const struct recipe *);
int recipes_value_stock_key(const struct recipe *, int key);

int recipes_parse(struct recipe *, const char *, int length, struct recipes_report *);
int recipes_summary(const char *, int length, struct FM_RecipeSummary *);
/* A file's text with r's values, preserving authored fields in `source`. */
int recipes_format_file(const struct recipe *, const char *source, char *out, int capacity);
/* A new file from `source`: its credits and other authored fields stay, a
 * credited original is named in based_on by its filename `original`, and the
 * owner's name and URL (fm_owner.h) are its remixed_by and remixed_by_url. A
 * file with no source has them as its author and author_url. */
int recipes_format_copy(const struct recipe *, const char *source, const char *original, char *out, int capacity);
/* The default name of a recipe saved from `name`: "<name> REMIX", shortened to
 * fit; a name that already ends so is kept. out holds RECIPES_NAME_MAX + 1. */
void recipes_remix_name(char *out, const char *name);
int recipes_format(const struct recipe *, char *out, int capacity);
int recipes_rename_file(const char *source, const char *name, char *out, int capacity);

/* Favorites and hidden places (marks.c): the pin map lives in the "recipes"
 * section, the hidden set in "recipe_marks". */
#define RECIPES_MARKS_MAX RECIPES_FILES_MAX
#define RECIPES_REFUSED_LIST 1u
#define RECIPES_REFUSED_FULL 2u
struct x70_settings_file;
struct recipes_mark_set { char file[RECIPES_MARKS_MAX][13]; int count; };
extern struct recipes_mark_set recipes_hidden_files;
extern unsigned int recipes_marks_refusals;
extern struct x70_settings_file recipes_marks_settings;
int recipes_is_hidden(int index);
int recipes_marks_named(const char *file);
int recipes_hidden_set(int index, int hidden);
int recipes_marks_decode(const char *, int);
void recipes_marks_save(void);
int recipes_marks_save_pending(void);
int recipes_marks_forget(const char *file);
void recipes_marks_clear(void);
void recipes_marks_prune(void);
void recipes_marks_poll(void);
void recipes_marks_refresh(int layout);

/* Legacy card helpers. */
int recipes_create_from(const char *name, const struct recipe *source);
int recipes_update_file(int index);
int recipes_update_snapshot(int index, const struct recipe *snapshot);
int recipes_delete(int index);
int recipes_pin(int index,int slot);
int recipes_unpin(int index);
int recipes_list_files(void);
int recipes_leave_file(int index, RecipesSelectionDone done);
void recipes_leave_poll(void);
void recipes_tick(void);
/* Schedule recipes_tick now (card.c), after anything that gives it work
 * outside its own runs; a run keeps it scheduled while work is pending. */
void recipes_wake(void);
/* Work recipes_tick still has to do for marks.c and the menu (menu.c, edit.c, leaving.c). */
int recipes_marks_pending(void);
int recipes_menu_pending(void);
int recipes_leave_pending(void);
/* The unsaved-changes review of a CURRENT switch is open. */
int recipes_leave_reviewing(void);
void recipes_boot(void);
int recipes_filename(const char *name, int serial, char out[13]);
int recipes_film_code(const struct recipe *);
/* The canonical name of a film id, or an SD card film's file name; 0 for none. Valid until the next call. */
const char *recipes_film_name(int film);
int recipes_apply(const struct recipe *, struct recipes_report *);
/* One consumer's use of a custom setting without menus or files: apply it to
 * the engine, then put the live settings back. Not nested, and refused while
 * a Q/Fn preview owns the live settings. */
int recipes_scope_begin(const struct recipe *);
int recipes_scope_end(void);
int recipes_scope_active(void);
/* One development's mod-owned settings only: the recipe's named extension
 * choices and the effect owners' values. Stock fields stay as the capture
 * has them. Not nested; restore with recipes_development_end(). */
int recipes_development_begin(const struct recipe *);
int recipes_development_end(void);
int recipes_development_active(void);
int recipes_edited(const struct recipe *);
/* Whether the camera differs from the recipe; the differing fields into `changed` (may be NULL). */
int recipes_edited_fields(const struct recipe *, struct recipe_fields *changed);
int recipes_write_stock(const struct recipe *,int slot);
/* The camera's own Cn into the live settings. `persist` keeps the named choices
 * and custom settings it sets; a preview does not. */
int recipes_apply_stock(int slot,int persist);
unsigned int recipes_white_balance(void); /* the profile's white balance, for: */
void recipes_commit_white_balance(unsigned int key);
void recipes_persist_live_choices(void);  /* a stock preview is accepted: keep those it shows */
void recipes_repair_preview_effect(void);
int recipes_stock_edited(int slot);
int recipes_capture(struct recipe *, const char *name, struct recipes_report *);
int recipes_capture_stock(struct recipe *, const char *name, int slot);
/* 1 when every field stock C slot `slot` (1..7) holds still reads as the
 * firmware's own default for that slot (ui_profile_setting_read's
 * use_default), as on a new camera. */
int recipes_stock_default(int slot);

/* Optional numeric tone extensions, with portable stock fallbacks. */
int tone_steps_recipe_choice(unsigned int,int,x70_stock_choice_snapshot *,int *) __attribute__((weak));
/* Record `units` (half units for HIGHLIGHT and SHADOW, whole units for COLOR) as
 * a named extension of the stock setting; false when it is a stock value. */
int tone_steps_recipe_set(unsigned int,int,x70_stock_choice_snapshot *,int *) __attribute__((weak));
int tone_steps_recipe_value(unsigned int,const x70_stock_choice_snapshot *,int *) __attribute__((weak));

#endif
