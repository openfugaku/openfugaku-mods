#ifndef FOCALIZED_MENU_OBSERVATION_H
#define FOCALIZED_MENU_OBSERVATION_H

/* What the menu shows, published in camera memory for tools and
 * walkthroughs. It names nodes and options by id; a tool reads what they
 * say with FM_Menu_getNode and FM_Action_get.
 *
 * While the menu is closed and kept warm, this is the page MENU will
 * present, laid out ahead of the press. Whether the menu is shown is the
 * session's to say (Focalized_sessionPhase), not this record's. */

#include "fm_action.h"
#include "fm_menu.h"
#include "focal_editor.h"
#include "focal_list_page.h"

#define FOCALIZED_MENU_OBSERVED_DEPTH 8
#define FOCALIZED_MENU_OBSERVED_TABS 16
#define FOCALIZED_MENU_OBSERVED_ROWS 128
#define FOCALIZED_MENU_OBSERVED_HIDDEN 64
#define FOCALIZED_MENU_OBSERVED_OPTIONS 128
#define FOCALIZED_MENU_PLACE_UNKNOWN 0xff

/* A listed row's byte in `row_status`. */
#define FOCALIZED_MENU_ROW_STATUS 0x03u /* its enum FM_MenuStatus */
#define FOCALIZED_MENU_ROW_TOGGLE 0x04u /* its action is a toggle, as `row_value` read it */
#define FOCALIZED_MENU_ROW_RUNS 0x08u   /* OK runs it in place: a command, or a page
                                         * that only asks a question first */
#define FOCALIZED_MENU_ROW_KIND 0x70u   /* its enum FM_MenuKind, from bit 4: a link's
                                         * target's, and a heading's is its group's */
#define FOCALIZED_MENU_ROW_KIND_SHIFT 4
#define FOCALIZED_MENU_ROW_FOCUS 0x80u  /* focus can land on it */

/* A listed row's byte in `row_value`: the key of the option its action
 * holds, as the list read it to show the row, or one of these. */
#define FOCALIZED_MENU_VALUE_UNREAD 0xffu /* the list has not shown the row, or it
                                           * is no value */
#define FOCALIZED_MENU_VALUE_NONE 0xfeu   /* its action holds none of its options */
#define FOCALIZED_MENU_VALUE_WIDE 0xfdu   /* it holds a key a byte does not */

/* A listed option's byte in `option_allowed`. */
#define FOCALIZED_MENU_OPTION_ALLOWED 0x01u /* it can be chosen */
#define FOCALIZED_MENU_OPTION_RUNS 0x02u    /* a page's operation OK runs in place */
#define FOCALIZED_MENU_OPTION_BOX 0x04u     /* a check box, read as its list showed it, */
#define FOCALIZED_MENU_OPTION_CHECKED 0x08u /* and checked */

/* What presents the options the observation lists. */
enum Focalized_MenuOptionsKind {
    FOCALIZED_MENU_OPTIONS_NONE,
    FOCALIZED_MENU_OPTIONS_LIST,       /* a value's options, in a list or a sheet */
    FOCALIZED_MENU_OPTIONS_SLIDER,     /* a range's steps on the live slider; none listed */
    FOCALIZED_MENU_OPTIONS_LIVE,       /* a value's options on the live picker */
    FOCALIZED_MENU_OPTIONS_OPERATIONS, /* a page's operations: its shown children,
                                        * each one's key its node id */
    FOCALIZED_MENU_OPTIONS_CHECKLIST,  /* a page's check boxes, listed the same way */
};

#define FOCALIZED_MENU_RECIPE_ROWS 32u
struct Focalized_MenuRecipeRow {
    FM_ActionId action;
    int16_t custom;
    uint16_t count, current, opened, zero;
    uint8_t scale, continues;
};

struct Focalized_MenuObservation {
    unsigned int sequence;    /* odd while a part of it is being written */
    unsigned char depth;      /* nodes on the navigation stack; 0: no menu shown */
    unsigned char rail;       /* focus is on the tab rail */
    unsigned char picker;     /* the node on top shows options over the page: a value's
                               * action's, or a page's operations */
    unsigned char truncated;  /* the page lists more rows than `rows` holds */
    unsigned char tab;        /* the chosen tab */
    unsigned char tab_count;  /* tabs shown; 0 when the page on top has none */
    unsigned char leaving;    /* the options or sheet on top is moving out: the
                               * page beneath it already takes the keys */
    FM_MenuId stack[FOCALIZED_MENU_OBSERVED_DEPTH];  /* the open nodes, the root first */
    FM_MenuId tabs[FOCALIZED_MENU_OBSERVED_TABS];    /* each tab's page */
    /* What each tab lists of its page, as places in the page's listed rows,
     * and the artwork the rail draws for it. */
    unsigned short tab_first[FOCALIZED_MENU_OBSERVED_TABS];
    unsigned short tab_rows[FOCALIZED_MENU_OBSERVED_TABS]; /* 0: the rest of the page */
    unsigned int tab_vector[FOCALIZED_MENU_OBSERVED_TABS]; /* its rail icon */
    unsigned int tab_badge[FOCALIZED_MENU_OBSERVED_TABS];  /* its mode box; 0: the theme's */
    /* The page whose rows are listed. */
    FM_MenuId page;
    FM_MenuId focused;        /* the focused row's node, or FM_MENU_NONE */
    int row_count;            /* the rows it lists: shown children and group headings */
    int focused_index;        /* the focused one among them, or -1 */
    int first_visible;        /* the first row on screen once scrolling rests, */
    int visible_count;        /* and how many are */
    /* The options presented over it, while `picker`. */
    FM_MenuId picker_node;    /* the value */
    FM_ActionId picker_action; /* composite action ID, including its row handle */
    uint32_t picker_key;      /* the focused option's key (a page's operation: its
                               * node id), or FM_ACTION_NONE */
    int option_count;
    int option_index;         /* the focused option's place */
    unsigned char question;   /* a question is presented */
    int question_index;       /* the focused answer: 0 accept, 1 cancel */
    /* The toolkit's elements, for a tool that reads motion and laid-out
     * geometry by element id; 0 for none. */
    uint32_t navigation;      /* the stack's navigation */
    uint32_t scroll, list;    /* the listed rows' scroll view and list */
    /* The frame screen, while it is presented. */
    unsigned char frames;     /* a frame screen is shown */
    int frame_index;          /* the frame it shows, from 0 */
    int frame_count;          /* the frames playback has */
    /* The value editor, while it is presented. */
    unsigned char editor;       /* a value editor is shown */
    uint32_t editor_definition; /* its definition, as an identity */
    int editor_field;           /* the focused field, from 0 */
    int editor_field_count;     /* fields on its page */
    int editor_values[FOCAL_EDITOR_FIELDS];
    uint32_t picker_list;     /* the options' list element, while `picker`; 0 for a
                               * slider and when none is presented */
    /* The last thing the menu applied through a row's action, and a count
     * that changes with every apply: the row's node and the option's key,
     * or FM_ACTION_NONE for a command. */
    unsigned int applied_count;
    FM_MenuId applied_node;
    FM_ActionId applied_action;
    uint32_t applied_key;
    /* The listed rows in order: each child as its page lists it, and a
     * group's heading as the group. */
    FM_MenuId rows[FOCALIZED_MENU_OBSERVED_ROWS];
    /* The live picker, while one is shown: a value's options on the wheel
     * over the live image, or the shift grid its focused option opens. */
    unsigned char live_picker;  /* the wheel or the grid is shown */
    unsigned char live_shift;   /* the grid is shown instead of the wheel */
    FM_MenuId live_row;         /* the row whose value it picks */
    int live_count;             /* the action's options */
    int live_index;             /* the focused option's place */
    uint32_t live_key;          /* its key */
    int live_current;           /* the place of the option the action holds, or -1 */
    int live_first;             /* the wheel's window once it rests: the first */
    int live_visible;           /* row, and how many; 0 for the grid */
    int live_values[2];         /* the grid's axes, low first */
    struct Focal_Text live_title;   /* the wheel's or the grid's title */
    struct Focal_Text live_name;    /* the focused option's name */
    struct Focal_Text live_axis[2]; /* the grid's axis labels */
    /* Where the wheel is: its viewport, and how far its rows are scrolled. */
    float live_left, live_width, live_top, live_scroll;
    /* What the libraries of the page on top have open over it, as the menu
     * presents it (menu_modal.h). */
    unsigned char modal_dialog;    /* enum Focalized_PageDialog, or 0 */
    unsigned char modal_focus;     /* the dialog's focused action */
    unsigned char modal_keyboard;  /* a text keyboard is shown */
    unsigned char modal_key;       /* its focused key */
    struct Focal_Text modal_title; /* the dialog's or the keyboard's title */
    struct Focal_Text modal_text;  /* the dialog's lines, one per line; the keyboard's text */
    /* Each listed row's status beside its id, as the page's list read its
     * node: the FOCALIZED_MENU_ROW_ bits. */
    unsigned char row_status[FOCALIZED_MENU_OBSERVED_ROWS];
    /* The children the list passed over as hidden (a hidden child, a link
     * to a hidden node), in the page's order, each with its place: the
     * listed row it sits before, `row_count` after the last. More than
     * `hidden` holds sets `truncated`. */
    unsigned char hidden_count;
    unsigned char hidden_before[FOCALIZED_MENU_OBSERVED_HIDDEN];
    FM_MenuId hidden[FOCALIZED_MENU_OBSERVED_HIDDEN];
    /* The options presented, while `picker` or `live_picker`: what presents
     * them, the key of the option the action holds (FM_ACTION_NONE: none),
     * and each option's key and whether it can be chosen, in order.
     * `options_listed` is how many of `option_count` the two arrays hold. */
    unsigned char options_kind; /* enum Focalized_MenuOptionsKind */
    unsigned char options_listed;
    unsigned char option_allowed[FOCALIZED_MENU_OBSERVED_OPTIONS]; /* FOCALIZED_MENU_OPTION_ */
    uint32_t picker_current;
    uint32_t option_keys[FOCALIZED_MENU_OBSERVED_OPTIONS];
    /* For each open node above the root, its place among the rows of the
     * page beneath as that page listed them when the node opened, or
     * FOCALIZED_MENU_PLACE_UNKNOWN for one that did not open from a listed
     * row (a path the menu was opened on). */
    unsigned char stack_place[FOCALIZED_MENU_OBSERVED_DEPTH];
    /* The slots a row of the page's own view holds (FM_Menu_columns): the
     * page is a grid of tiles, all of them laid out, and a move past its
     * edge does not wrap. 0 for a list. */
    unsigned char columns;
    /* What each listed row's action holds, beside its id: a
     * FOCALIZED_MENU_VALUE_ byte, written when the list reads the action to
     * show the row. */
    unsigned char row_value[FOCALIZED_MENU_OBSERVED_ROWS];
    /* The texts the screen shows, as the menu holds them when it fills the
     * title, the focused row and the focused option: written when focus or
     * the page changes. A live picker's are `live_title` and `live_name`. */
    struct Focal_Text title;         /* the page's own label; a page of tiles
                                      * shows the focused tile's instead */
    struct Focal_Text focused_label; /* the focused row's label, */
    struct Focal_Text focused_value; /* and the value it shows */
    struct Focal_Text option_label;  /* the focused option's label */
    /* For each open node above the root, the row of the page beneath it was
     * opened from, as the stack remembers it, or FM_MENU_NONE. */
    FM_MenuId stack_row[FOCALIZED_MENU_OBSERVED_DEPTH];
    uint8_t recipe_count, recipe_focused, recipe_options;
    struct Focalized_MenuRecipeRow recipe_rows[FOCALIZED_MENU_RECIPE_ROWS];
    /* `sequence` as the last frame step left it. The parts of one screen are
     * written one after another through a frame; they describe one screen
     * while this equals `sequence`. */
    uint32_t complete;
};
void Focalized_MenuObservation_recipe(unsigned int focused, unsigned int options,
                                      const struct Focalized_MenuRecipeRow *rows,
                                      unsigned int count);
extern struct Focalized_MenuObservation Focalized_observedMenuTree;

/* The open nodes, the root first, and for each the row of the page beneath
 * that it was opened from (FM_MENU_NONE for the root and when unknown). */
void Focalized_MenuObservation_stack(const FM_MenuId *nodes, const FM_MenuId *rows, int depth,
                                     int picker, int leaving, uint32_t navigation);
/* The texts shown: the page's title, the focused row's label and value (a
 * null value keeps the one published), and the focused option's label. Each
 * is written only when it differs. */
void Focalized_MenuObservation_title(const char *title);
void Focalized_MenuObservation_focusedText(const char *label, const char *value);
void Focalized_MenuObservation_optionText(const char *label);
/* One tab's part of its page, and the rail artwork stock draws for it. */
struct Focalized_MenuTabShape {
    unsigned short first_row, row_count; /* 0 rows: the rest of the page */
    unsigned int vector;                 /* its rail icon */
    unsigned int badge;                  /* its mode box color; 0: the theme's */
};
void Focalized_MenuObservation_tabs(const FM_MenuId *pages, int count, int tab, int rail);
/* The same, with each tab's part and artwork; a null `shapes` leaves them
 * empty. */
void Focalized_MenuObservation_tabsShaped(const FM_MenuId *pages,
                                          const struct Focalized_MenuTabShape *shapes,
                                          int count, int tab, int rail);
/* A page's rows: begin (with the elements that hold them, or 0), each row
 * in order with its FOCALIZED_MENU_ROW_ bits, and each child passed over as
 * hidden where the list passed it, end with where focus is. */
int Focalized_MenuObservation_hasRows(FM_MenuId page, uint32_t list);
void Focalized_MenuObservation_beginRows(FM_MenuId page, uint32_t scroll, uint32_t list);
void Focalized_MenuObservation_row(FM_MenuId row, unsigned int status);
/* The values read for the rows are no longer what their actions hold: the
 * rows listed until endRows start unread. Called after beginRows. */
void Focalized_MenuObservation_forgetValues(void);
/* The list read row `row` at place `index` to show it: its action holds
 * option `key`, and is a toggle or not. */
void Focalized_MenuObservation_rowValue(int index, FM_MenuId row, uint32_t key, int toggle);
/* The slots a row of the page's own view holds, or 0 for a list. */
void Focalized_MenuObservation_columns(unsigned int columns);
void Focalized_MenuObservation_hiddenRow(FM_MenuId row);
void Focalized_MenuObservation_endRows(FM_MenuId focused, int index);
void Focalized_MenuObservation_focus(FM_MenuId focused, int index);
void Focalized_MenuObservation_window(int first, int count);
/* The options presented over the page: begin with what presents them, the
 * node whose options they are and the key its action holds, each option in
 * order, end with the focused option's key, how many there are and the
 * focused one's place. */
void Focalized_MenuObservation_beginOptions(enum Focalized_MenuOptionsKind kind,
                                            FM_MenuId node, FM_ActionId action, uint32_t current);
void Focalized_MenuObservation_pickerAction(FM_ActionId action);
void Focalized_MenuObservation_option(uint32_t key, int allowed);
/* One of a page's operations or check boxes, in a value's option's place:
 * its node, whether it can be chosen and whether OK runs it in place. A box
 * listed again in the same place keeps what optionBox read. */
void Focalized_MenuObservation_operation(FM_MenuId node, int allowed, int runs);
/* The list read the check box at place `index` to show it. */
void Focalized_MenuObservation_optionBox(int index, FM_MenuId node, int checked);
void Focalized_MenuObservation_endOptions(uint32_t key, int count, int index);
/* Listing a long list's options reads every one of them, which a move of
 * the focus cannot pay for. Whoever listed them keeps them under the
 * revision they were read at (the tree's change count), asks before listing
 * again whether they are still kept, and then moves only the focus. A change
 * of what is open drops them. */
void Focalized_MenuObservation_keepOptions(uint32_t revision);
int Focalized_MenuObservation_optionsKept(enum Focalized_MenuOptionsKind kind, FM_MenuId node,
                                          uint32_t revision);
void Focalized_MenuObservation_optionFocus(uint32_t key, int index);
/* The element that holds the options presented over the page, or 0. A value
 * with options and a page's operations each name their own list. */
void Focalized_MenuObservation_pickerList(uint32_t list);
/* A live picker's wheel: the row it picks, the action's options and the
 * focused one, the window it rests on and where it is laid out. */
void Focalized_MenuObservation_liveWheel(FM_MenuId row, int count, int index,
    uint32_t key, int current, int first, int visible,
    float left, float width, float top, float scroll,
    const struct Focal_Text *title, const struct Focal_Text *name);
/* The shift grid that picker shows instead: the options' action, the two
 * axes' values and labels, under the grid's title. */
void Focalized_MenuObservation_liveGrid(FM_MenuId row, int count, int index,
    uint32_t key, int current, const int values[2],
    const struct Focal_Text *title, const char *const axis_labels[2]);
/* The menu applied option `key` to `action` on `node`, or ran it with
 * FM_ACTION_NONE. Tools stop on this call, after the action accepts it,
 * because an apply can happen as the menu closes, with no frame after it. */
void Focalized_MenuObservation_applied(FM_MenuId node, FM_ActionId action, uint32_t key);
void Focalized_MenuObservation_question(int presented, int index);
/* The dialog (enum Focalized_PageDialog, its focused action) and keyboard
 * (its focused key) presented over the page, with the title and text shown;
 * all zero while neither is. */
void Focalized_MenuObservation_modal(int dialog, int focus, int keyboard, int key,
                                     const struct Focal_Text *title,
                                     const struct Focal_Text *text);
void Focalized_MenuObservation_frames(int presented, int index, int count);
void Focalized_MenuObservation_editor(uint32_t definition, int field, int count,
                                      const int *values);
void Focalized_MenuObservation_clear(void);

/* Runs after each frame step that showed the menu: answers the row a tool
 * asked about, and marks every part of the frame as written. */
void Focalized_MenuObservation_publish(void);

#endif
