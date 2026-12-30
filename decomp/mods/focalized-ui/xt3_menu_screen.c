/* The X-T3 REC menu in MENU STYLE STOCK: the stock X-T3 menu's measured layout, drawn by FocalUI.
 * A tab rail on the left, a title bar with the page counter and rows with their current values
 * under a full-width focus bar. A row that opens a group of rows (the SET UP sections) drills into
 * a list of its own under the group's title. MENU STYLE X100VI draws the menu with the shared menu
 * stack instead (xt3_menu_tree.c).
 *
 * The X-T3 keeps its own menu organization (the stock tabs, their rows and order, read by
 * focal/xpp-menu-model).
 *
 * Stock readers run on the stock UI task, never during layout: every state change refreshes the
 * rows of the window it shows (`refresh`), and the layout draws from that copy. */
#include "focal_components.h"
#include "focal_gesture.h"
#include "focal_layout_text.h"
#include "focal_xpp_menu_model.h"
#include "focal_xt3_menu_model.h"
#include "ListItem.h"
#include "ListScreen.h"
#include "TitleBar.h"
#include "fm_features.h"
#include "fm_focal_host.h"
#include "fm_focal_host_frame.h"
#include "focal_ui.h"
#include "x70_glyphs.h"
#include "xt3_film_icons.h"
#include "xt3_menu_style.h"
#include "xt3_fujimod_rows.h"
#include "xt3_look.h"
#include "focal_xt3_stock_ids.h"
#include "date_time_editor.h"
#include "xt3_tone_curve.h"
#include "ListEditor.h"
#include "xt3_text_editor.h"
#include "fm_graphics_pool.h"
#include <string.h>
#include "x70mod.h"

/* The X-T3 5.11's numbers; a target whose settings or record modes are numbered differently names its own
 * as target defines (the X-T4: decomp/mods/targets/xt4-212.json). */
#ifndef FOCAL_XT3_PROPERTY_FLOG_PICKER
#define FOCAL_XT3_PROPERTY_FLOG_PICKER 0x7d
#endif

/* xt3_root.c: closes the page and opens stock's menu on a tab, its cursor on the row. */
extern void Focalized_xt3StockHandoff(const struct Focalized_Xt3StockRoute *route);
/* xt3_select_slot.c: what follows a setting the menu has just stored. */
extern void Focalized_xt3SettingApplied(unsigned int property);

enum {
    XT3_STOCK_ROWS_PER_PAGE = 8, /* the stock menu's page */
    XT3_MENU_WINDOW = XT3_STOCK_ROWS_PER_PAGE + 1,
    XT3_MENU_LABEL = 48,
    /* The published state's tab-title slots: the size the published ABI has, not the number of
     * tabs the body shows. The guides and tests that read struct Focalized_Xt3MenuState mirror it
     * once for every body that compiles this screen, so the fields after the tab titles keep their
     * offsets whatever a body lists. The X-E4 shows seven tabs, and sizing the array from that
     * count moved every field after it one label early: a reader then took each row's caption for
     * the next row's, which is a caption one row late in every guide on that body. */
    XT3_MENU_STATE_TABS = 8,
};

static void follow(void);

/* lib/features: this renderer lists HIDE FEATURES (XT3_VIRTUAL_FEATURES, or the X100VI look's FUJIMOD SET-UP),
 * so the stock SET-UP row stays out. */
const unsigned char fm_features_listed_by_renderer = 1;

/* The list FocalUI adds to the SET UP tab, below the stock rows (as the X70's SET-UP has
 * FUJIMOD SET-UP): FUJIMOD SET-UP holds MENU STYLE, which leads to the X100VI look, where FUJIMOD
 * SET-UP holds the mods' own settings (xt3_fujimod_setup.c). A body without that look lists the
 * rows after MENU STYLE here (xt3_fujimod_rows.c). The stock tables have no row for it. */
enum {
    XT3_VIRTUAL_NONE,
    XT3_VIRTUAL_FUJIMOD,
    XT3_VIRTUAL_FEATURES,
};

#define XT3_DISABLED_WORDS ((FOCALIZED_XPP_MAX_CHOICES + 31u) / 32u)
_Static_assert(XT3_DISABLED_WORDS * 32u >= FOCALIZED_XPP_MAX_CHOICES, "disabled mask covers every choice");

/* Where the menu is, and the text of what it shows. Tests read it. */
struct Focalized_Xt3MenuState {
    unsigned int tab, row, top, rail, depth, rows, page, pages, tabs, window_count;
    /* The value picker: open, its choices, the focused one, the setting and the focused choice's
     * stock key, and what applying did. */
    unsigned int picker, choices, choice, picker_top, property, choice_key, value, apply_count, apply_refused;
    /* The FocalUI list the page is in (XT3_VIRTUAL_*), 0 in the stock rows. */
    unsigned int virt;
    char title[XT3_MENU_LABEL];
    char tab_titles[XT3_MENU_STATE_TABS][XT3_MENU_LABEL];
    char labels[XT3_MENU_WINDOW][XT3_MENU_LABEL];
    char values[XT3_MENU_WINDOW][XT3_MENU_LABEL];
    unsigned char opens[XT3_MENU_WINDOW];
    char picker_labels[XT3_MENU_WINDOW][XT3_MENU_LABEL];
    /* The do-not-turn-off message while a change of FUJIMOD SET-UP runs (xt3_fujimod_rows.c): 0
     * none, else 1 + the requested value; the frames that drew it, and its two lines. */
    unsigned int busy, busy_frames;
    char busy_text[2][XT3_MENU_LABEL];
    /* The value editor open (DATE/TIME) and its focused field. */
    unsigned int editor, editor_field;
    /* Which page is open (XT3_PAGE_*: 0 none, 1 menu, 2 Q) and the open picker's current choice
     * index (what the stock setting holds, or what a live picker applied last); both written only
     * when they change. */
    unsigned int open_page, picker_current;
    /* The open picker's choices that are not allowed, one bit each (choice i is bit i % 32 of word
     * i / 32); set when the picker opens or lists its choices again, clear while it is closed. */
    unsigned int disabled[XT3_DISABLED_WORDS];
};
volatile struct Focalized_Xt3MenuState Focalized_xt3MenuState X70_DATA_REGION_LATE(xt3_menu_state);

/* A body lists no more tabs than the published state holds titles for. */
_Static_assert((int)FOCALIZED_XT3_TABS <= (int)XT3_MENU_STATE_TABS,
               "Focalized_Xt3MenuState.tab_titles holds every tab a body shows");

struct xt3_tab {
    char glyph[4];           /* the stock tab icon: the private-use glyph (U+F2xx) */
    struct Focal_Text title; /* the title after it */
};
/* Which rows of the window open a group or a setting: the page draws no chevron (the vector
 * icon the chevron needs does not render on this body yet), so the rows' own flag stays clear. */
static unsigned char xt3_row_opens[XT3_MENU_WINDOW];
/* The window's rows stock's availability answer dims (menucom_request 2). */
static unsigned char xt3_row_dimmed[XT3_MENU_WINDOW];
/* The row a list whose cursor row is the setting holds (Focalized_xt3MenuRowChoice): stock marks it. */
static unsigned char xt3_row_held[XT3_MENU_WINDOW];
static unsigned char xt3_path[FOCALIZED_XPP_MENU_DEPTH];
/* The focused row, first row shown, and virtual page left by each drill-down. */
static unsigned int xt3_saved_row[FOCALIZED_XPP_MENU_DEPTH], xt3_saved_top[FOCALIZED_XPP_MENU_DEPTH];
static unsigned int xt3_saved_virt[FOCALIZED_XPP_MENU_DEPTH];
/* The picker open now lists values that each lead to a page (ISO AUTO SETTING); and the depth of
 * the page its choice opened, whose BACK returns to the rows the picker opened from (0 for none). */
static unsigned char xt3_page_picker, xt3_page_picker_depth;

/* MOUNT ADAPTOR > FOCAL LENGTH SETTING's hundreds digit (UI_SETP_FOCAL_LENGTH_100_PLACE), the X-T3 5.11 id; a target
 * whose setting enum differs names its own as a target define. */
#ifndef FOCAL_XT3_FOCAL_LENGTH_PROPERTY
#define FOCAL_XT3_FOCAL_LENGTH_PROPERTY 0x90
#endif

/* The value editor (DATE/TIME): the model, and the text of its fields, formatted on the UI task
 * (the stock readers behind them never run during layout). */
enum { XT3_EDITOR_TEXT = 20, XT3_EDITOR_FIELD_PADDING = 12,
       XT3_INTERVAL_PROPERTY = FOCALIZED_XT3_PROPERTY_INTERVAL, /* INTERVAL TIMER SHOOTING's hours; minutes, seconds and the digits of the number of times follow */
       XT3_FOCAL_LENGTH_PROPERTY = FOCAL_XT3_FOCAL_LENGTH_PROPERTY /* MOUNT ADAPTOR's hundreds digit; the tens and units follow */ };
static struct Focal_ListEditor xt3_editor;
static char xt3_editor_text[FOCAL_EDITOR_FIELDS][XT3_EDITOR_TEXT];
static char xt3_editor_gap[FOCAL_EDITOR_FIELDS][4];
/* A group of fields' heading line above the fields and the unit written after each line's last
 * field (MOUNT ADAPTOR's INPUT FOCAL LENGTH, mm); empty for none. */
static char xt3_editor_heading[XT3_EDITOR_TEXT + 12];
static unsigned char xt3_editor_unit_gaps;
static unsigned int xt3_tab_count;
/* The feature whose SHOW/HIDE picker is open (XT3_VIRTUAL_FEATURES rows), else a stock row's. */

/* The value picker's choices and the page that lists them (the focused choice first). */

/* The FILM SIMULATION picker is not a list: the stock menu hides the page and shows a strip of the
 * films' icons with the focused film's name and description in a caption beside it. What it draws
 * is read when the focus moves, never during layout: the strip's cells (the focused film and up
 * to XT3_FILM_STRIP_REACH on each side, in order), the focused name, its description, and the
 * title (the row's caption). */
enum { XT3_FILM_PROPERTY = FOCALIZED_XT3_PROPERTY_FILM, XT3_FILM_STRIP_REACH = 5, XT3_FILM_STRIP_CELLS = 2 * XT3_FILM_STRIP_REACH + 1,
       XT3_FILM_DESCRIPTION_BYTES = 256, XT3_FILM_DESCRIPTION_LINES = 3 };
static unsigned int xt3_film;
static unsigned int xt3_film_first, xt3_film_cells;
/* 1 for a cell that holds a film's icon glyph, 0 for its caption. */
static unsigned char xt3_film_cell_icon[XT3_FILM_STRIP_CELLS];

/* The menu's large tables (the window's rows, the tab titles, the value picker's page and choices,
 * the film strip's text) live in the graphics-pool reservation (lib/memory/xp4/graphics), taken on first
 * use. Focalized_xt3MenuPrepare takes them before a page opens and refuses the page without them, so
 * everything else that reaches them, by their old names, finds them. */
struct xt3_tables {
    struct xt3_tab tabs[FOCALIZED_XT3_TABS];
    /* The rows of the window being shown; the list item copies their text. */
    struct Focal_Row rows[XT3_MENU_WINDOW];
    struct Focal_Text group_titles[FOCALIZED_XPP_MENU_DEPTH];
    struct Focalized_XppChoices choices;
    struct Focalized_XppChoice choice_rows[FOCALIZED_XPP_MAX_CHOICES];
    struct Focal_ListPage picker_page;
    struct Focal_Text film_cell[XT3_FILM_STRIP_CELLS];
    struct Focal_Text film_name;
    struct Focal_Text film_title;
    char film_description[XT3_FILM_DESCRIPTION_BYTES];
};
static struct xt3_tables *xt3_tables_block;

static struct xt3_tables *xt3_tables_take(void)
{
    if (!xt3_tables_block) xt3_tables_block = FM_graphics_pool_data(sizeof *xt3_tables_block);
    return xt3_tables_block;
}
static inline struct xt3_tables *xt3_tables_get(void)
{
    return xt3_tables_block ? xt3_tables_block : xt3_tables_take();
}
#define xt3_tabs (xt3_tables_get()->tabs)
#define xt3_rows (xt3_tables_get()->rows)
#define xt3_group_titles (xt3_tables_get()->group_titles)
#define xt3_choices (xt3_tables_get()->choices)
#define xt3_choice_rows (xt3_tables_get()->choice_rows)
#define xt3_picker_page (xt3_tables_get()->picker_page)
#define xt3_film_cell (xt3_tables_get()->film_cell)
#define xt3_film_name (xt3_tables_get()->film_name)
#define xt3_film_title (xt3_tables_get()->film_title)
#define xt3_film_description (xt3_tables_get()->film_description)

/* H.265(HEVC)/H.264's picker is not a popup either: stock lists the choices full width under the
 * setting's title and shows the focused choice's description in a panel below (its record's
 * word 3, which the film strip shares the buffer of). */
enum { XT3_INFO_PICKER_PROPERTY = FOCALIZED_XT3_PROPERTY_INFO_PICKER,
       XT3_FLOG_PICKER_PROPERTY = FOCAL_XT3_PROPERTY_FLOG_PICKER };
static unsigned int xt3_info;

/* IMAGE SIZE's picker shows the focused size's pixels in a band below the choices ("6240X4160
 * (26M)"): stock's pixel table (key, size and aspect, width, height, selectable) holds them. */
enum { XT3_SIZE_PROPERTY = FOCALIZED_XT3_PROPERTY_IMAGE_SIZE, XT3_SIZE_ROWS = 16, XT3_SIZE_ROW_WORDS = 5, XT3_SIZE_INFO_BYTES = 24 };
extern const unsigned int pixel_size_rows[];
static unsigned int xt3_size;
static char xt3_size_info[XT3_SIZE_INFO_BYTES];

static char *put_number(char *at, unsigned int value)
{
    char digits[10];
    unsigned int count = 0;
    do digits[count++] = (char)('0' + value % 10u); while ((value /= 10u) != 0);
    while (count) *at++ = digits[--count];
    return at;
}

/* "<width>X<height> (<megapixels>M)" of the pixel table's row for `key`, empty when it has none. */
static void size_info(unsigned int key)
{
    unsigned int row;
    char *at = xt3_size_info;
    xt3_size_info[0] = 0;
    for (row = 0; row < XT3_SIZE_ROWS; ++row) {
        const unsigned int *record = pixel_size_rows + row * XT3_SIZE_ROW_WORDS;
        unsigned int width, height, tenths;
        if (record[0] != key) continue;
        width = record[2];
        height = record[3];
        tenths = (width * height + 50000u) / 100000u;
        at = put_number(at, width);
        *at++ = 'X';
        at = put_number(at, height);
        *at++ = ' ';
        *at++ = '(';
        if (tenths >= 100u) {
            at = put_number(at, (tenths + 5u) / 10u);
        } else {
            at = put_number(at, tenths / 10u);
            *at++ = '.';
            at = put_number(at, tenths % 10u);
        }
        *at++ = 'M';
        *at++ = ')';
        *at = 0;
        return;
    }
}

static int is_setup_tab(unsigned int tab)
{
    return Focalized_xt3MenuTabKey(tab) == FOCALIZED_XT3_KEY_SET_UP;
}

/* A stock tab title starts with its tab's icon glyph (U+F2xx), which the rail shows; the title
 * bar shows the rest. */
static void split_title(const char *text, struct xt3_tab *out)
{
    const unsigned char *bytes = (const unsigned char *)text;
    memset(out, 0, sizeof *out);
    if (bytes[0] == 0xef && bytes[1] && bytes[2]) { /* U+F000..U+FFFF */
        memcpy(out->glyph, text, 3);
        text += 3;
    }
    while (*text == ' ') ++text;
    Focal_textSet(&out->title, text);
}

static void copy_text(char *to, const char *from)
{
    unsigned int i;
    for (i = 0; i + 1 < XT3_MENU_LABEL && from[i]; ++i) to[i] = from[i];
    to[i] = 0;
}

/* The stock rows of the list the page is in. */
static unsigned int stock_row_count(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    return Focalized_xt3MenuListCount(state->tab, xt3_path, state->depth);
}

/* The SET UP tab's own list ends with the FUJIMOD SET-UP row. */
static int fujimod_row_here(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    return !state->virt && !state->depth && is_setup_tab(state->tab);
}

/* A CUSTOM n page ends with Focal's GET CURRENT I.Q. SETTINGS row after stock's rows. */
static unsigned char xt3_custom_depth;
static int custom_load_row_here(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    return !state->virt && xt3_custom_depth && state->depth == xt3_custom_depth;
}

static unsigned int row_count(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    if (state->virt == XT3_VIRTUAL_FUJIMOD) return 1u + Focalized_xt3SetupCount(FOCALIZED_XT3_SETUP_ROWS);
    if (state->virt == XT3_VIRTUAL_FEATURES) return Focalized_xt3SetupCount(FOCALIZED_XT3_SETUP_FEATURES);
    return stock_row_count() + fujimod_row_here() + custom_load_row_here();
}

/* MENU STYLE in FUJIMOD SET-UP, or the FUJIMOD SET-UP row after the stock rows; 0 for a stock row. */
static int virtual_row(unsigned int index, struct Focal_Row *row)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int feature;
    if (state->virt == XT3_VIRTUAL_FUJIMOD) {
        if (!index) {
            Focal_textSet(&row->label, "MENU STYLE");
            Focal_textSet(&row->value, Focalized_xt3StyleLabel(Focalized_xt3StyleGet()));
        } else {
            Focal_textSet(&row->label, Focalized_xt3SetupLabel(FOCALIZED_XT3_SETUP_ROWS, index - 1u));
            Focal_textSet(&row->value, Focalized_xt3SetupValue(FOCALIZED_XT3_SETUP_ROWS, index - 1u));
        }
        row->opens = 1;
        return 1;
    }
    if (state->virt == XT3_VIRTUAL_FEATURES) {
        Focal_textSet(&row->label, Focalized_xt3SetupLabel(FOCALIZED_XT3_SETUP_FEATURES, index));
        Focal_textSet(&row->value, Focalized_xt3SetupValue(FOCALIZED_XT3_SETUP_FEATURES, index));
        row->opens = 1;
        return 1;
    }
    if (custom_load_row_here() && index == stock_row_count()) {
        Focal_textSet(&row->label, "GET CURRENT I.Q. SETTINGS");
        return 1;
    }
    feature = fujimod_row_here() && index == stock_row_count();
    if (feature) {
        Focal_textSet(&row->label, "FUJIMOD SET-UP");
        row->opens = 1;
    }
    return feature;
}

/* Stock's check box artwork (ICO_MENU_CHECKBOX_ON and ICO_MENU_CHECKBOX_OFF) of DISP. CUSTOM SETTING
 * and the other check lists. */
enum { XT3_CHECK_BOX_ON = FOCALIZED_XT3_ICON_CHECK_BOX_ON,
       XT3_CHECK_BOX_OFF = FOCALIZED_XT3_ICON_CHECK_BOX_OFF };

/* A row that opens two settings as one group. 0 when they are the target's HIGHLIGHT and SHADOW (the X-S10's
 * combined TONE CURVE row), 1 when they are the movie menu's own pair, 2 when the first is one the target
 * names as a warm/cool setting (XPP_SETP_MONO_WC, XPP_SETP_MONO_WC_MOVIE: MONOCHROMATIC COLOR), -1 for any
 * other row. The still and the movie row carry the same caption, the movie menu's behind its movie icon, so
 * the settings tell them apart; a row captioned TONE CURVE and nothing else is the still one whatever it
 * opens. `fields` receives the group. */
static int pair_row(unsigned int row, const char *label, struct Focalized_XppFields *fields)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int first;
    if (strcmp(label, "TONE CURVE") == 0) return 0;
    if (!Focalized_xt3MenuRowFields(state->tab, xt3_path, state->depth, row, fields) || fields->count != 2)
        return -1;
    first = fields->field[0].property;
    if (first == FOCALIZED_XT3_TONE_HIGHLIGHT) return 0;
    if (first == FOCALIZED_XT3_TONE_HIGHLIGHT_MOVIE) return 1;
#ifdef XPP_SETP_MONO_WC
    if (first == XPP_SETP_MONO_WC) return 2;
#ifdef XPP_SETP_MONO_WC_MOVIE
    if (first == XPP_SETP_MONO_WC_MOVIE) return 2;
#endif
#endif
    return -1;
}

/* MONOCHROMATIC COLOR's value as stock's own row writes it (X-S10 3.11, read on a stock boot): "WC  0 MG  0",
 * "WC +1 MG +1", "WC+12 MG-10": each caption, then the value's own text set right in three places. */
static void warm_cool_summary(const struct Focalized_XppFields *fields, char *out)
{
    unsigned int field, length;
    for (field = 0; field < 2u; ++field) {
        char text[12];
        int rank = Focalized_xppFieldRank(&fields->field[field],
                                          Focalized_xppShownKey(fields->field[field].property));
        if (rank < 0 || !Focalized_xt3FieldText(&fields->field[field], (unsigned int)rank, text, sizeof text))
            text[0] = 0;
        memcpy(out, field ? " MG" : "WC", field ? 3u : 2u);
        out += field ? 3u : 2u;
        for (length = (unsigned int)strlen(text); length < 3u; ++length) *out++ = ' ';
        memcpy(out, text, strlen(text) + 1u);
        out += strlen(text);
    }
}

/* Read the rows of the window and publish where the menu is. */
static unsigned int xt3_row_cache_valid;
static unsigned int xt3_row_cache_tab, xt3_row_cache_depth, xt3_row_cache_virt, xt3_row_cache_top;

static void refresh_slot(unsigned int i)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    struct Focal_Row *row = &xt3_rows[i];
    /* A stock slot with no caption (an empty MY MENU slot) draws as an empty row. */
    memset(row, 0, sizeof *row);
    if (!virtual_row(state->top + i, row) &&
        !Focalized_xt3MenuListRow(state->tab, xt3_path, state->depth, state->top + i, row))
        memset(row, 0, sizeof *row);
    if (state->depth && !state->virt) { /* a named custom setting shows its name, as stock's list */
        int slot = Focalized_xt3MenuCustomEditSlot(state->tab, xt3_path, state->depth, state->top + i);
        char name[FOCAL_TEXT_BYTES];
        if (slot >= 0 && Focalized_xt3MenuCustomName((unsigned int)slot, name + 3, sizeof name - 3u)) {
            name[0] = 'C';
            name[1] = (char)('1' + slot);
            name[2] = ' ';
            Focal_textSet(&row->label, name);
        }
    }
    copy_text((char *)state->labels[i], row->label.utf8);
    copy_text((char *)state->values[i], row->value.utf8);
    /* A value draws as stock's row draws it: the record's row word, a badge icon or text. */
    if (!state->virt) {
        /* A setting that opens a page of settings (MOVIE MODE, MF ASSIST) still shows its value. */
        unsigned int property = Focalized_xt3MenuListValueProperty(state->tab, xt3_path,
                                                                   state->depth, state->top + i);
        unsigned int resource = property ? Focalized_xt3MenuValueRowResource(state->tab,
                                                                             property) : 0;
        if (!resource && property && state->depth)
            resource = Focalized_xt3MenuListValueRowResource(state->tab, xt3_path, state->depth,
                                                             state->top + i);
        if (!resource && state->depth)
            resource = Focalized_xt3MenuCustomRowResource(state->tab, xt3_path, state->depth,
                                                          state->top + i);
        /* The row word of a held row that opens a table of its own is no value (FOCUS LEVER SETTING's PUSH). */
        if (resource && Focalized_xt3MenuHeldRowPage(state->tab, xt3_path, state->depth, state->top + i))
            resource = 0;
        /* A list whose cursor row is the setting: the value of the held row's second list, as stock's row. */
        unsigned int second_list = !resource && property ?
            Focalized_xt3MenuRowChoiceResource(state->tab, xt3_path, state->depth, state->top + i) : 0;
        if (second_list) resource = second_list;
        char text[FOCAL_TEXT_BYTES], second[5];
        unsigned int movie[2];
        if (property && (Focalized_xt3MenuValueHidden(state->tab, property) ||
                         (!resource && Focalized_xt3MenuStockRuns(property)))) {
            row->value.utf8[0] = 0;
            state->values[i][0] = 0;
        } else if (property && Focalized_xt3MenuMovieModeIcons(property, movie)) {
            if (Focalized_xt3IconGlyph(movie[0], FOCALIZED_XT3_ICON_BADGE, text) &&
                Focalized_xt3IconGlyph(movie[1], FOCALIZED_XT3_ICON_BADGE, second)) {
                strcat(text, second);
                Focal_textSet(&row->value, text);
            }
        } else if (Focalized_xt3IconGlyph(resource, FOCALIZED_XT3_ICON_BADGE, text)) {
            Focal_textSet(&row->value, text);
        } else if (resource && Focalized_xt3ResourceText(resource, text, sizeof text)) {
            Focal_textSet(&row->value, text);
            /* Another setting's word, not a shorter form of the row's own caption. */
            if (second_list) copy_text((char *)state->values[i], row->value.utf8);
        } else if (property == XT3_FILM_PROPERTY && (unsigned char)row->value.utf8[0] >= 0xee &&
                 row->value.utf8[3] == '/')
            row->value.utf8[3] = 0;
    }
    /* The row that opens the TONE CURVE editor shows the two values it edits, as stock's row does. */
    if (FOCALIZED_XT3_TONE_EDITOR && !state->virt && !row->value.utf8[0]) {
        struct Focalized_XppFields fields;
        int pair = pair_row(state->top + i, row->label.utf8, &fields);
        if (pair >= 0) {
            if (pair > 1) warm_cool_summary(&fields, row->value.utf8);
            else Focalized_xt3ToneCurveSummary((unsigned int)pair, row->value.utf8);
            copy_text((char *)state->values[i], row->value.utf8);
        }
    }
    /* GRAIN EFFECT shows its ROUGHNESS and SIZE as the badge stock's row has, or OFF. */
    if (!state->virt && !row->value.utf8[0]) {
        struct Focalized_XppFields fields;
        char text[FOCAL_TEXT_BYTES];
        unsigned int resource = Focalized_xt3MenuRowFields(state->tab, xt3_path, state->depth, state->top + i,
                                                           &fields) ? Focalized_xt3MenuGrainResource(&fields) : 0;
        if (resource && (Focalized_xt3IconGlyph(resource, FOCALIZED_XT3_ICON_BADGE, text) ||
                         Focalized_xt3ResourceText(resource, text, sizeof text))) {
            Focal_textSet(&row->value, text);
            copy_text((char *)state->values[i], text);
        }
    }
    /* MOUNT ADAPTOR SETTING shows the focal length of the lens in use, as stock's row does. */
    if (!state->virt && !row->value.utf8[0]) {
        unsigned int mm = Focalized_xt3MenuMountFocalLength(
            Focalized_xt3MenuListValueProperty(state->tab, xt3_path, state->depth, state->top + i));
        if (mm) {
            char digits[8];
            unsigned int length = sizeof digits;
            digits[--length] = 0;
            for (; mm && length; mm /= 10u) digits[--length] = (char)('0' + mm % 10u);
            copy_text(row->value.utf8, digits + length);
            strcat(row->value.utf8, "mm");
            copy_text((char *)state->values[i], row->value.utf8);
        }
    }
    /* A check box row shows its box: stock's artwork at the value column, else Focal's own. */
    if (!state->virt && state->depth) {
        unsigned int toggle_property, checked;
        if (Focalized_xt3MenuToggle(state->tab, xt3_path, state->depth, state->top + i,
                                    &toggle_property, &checked)) {
            char box[5];
            row->value.utf8[0] = 0;
            if (Focalized_xt3IconGlyph(checked ? XT3_CHECK_BOX_ON : XT3_CHECK_BOX_OFF,
                                       FOCALIZED_XT3_ICON_BADGE, box))
                Focal_textSet(&row->value, box);
            else
                row->kind = checked ? FOCAL_ROW_KIND_CHECKBOX_ON : FOCAL_ROW_KIND_CHECKBOX_OFF;
            copy_text((char *)state->values[i], row->value.utf8);
        }
    }
    {   /* An action stock runs itself shows no chevron, as stock's row */
        int action = !state->virt && Focalized_xt3MenuStockAction(state->tab, xt3_path, state->depth,
                                                                  state->top + i, 0);
        state->opens[i] = row->opens != 0 && !action;
        xt3_row_opens[i] = row->opens != 0 && !action;
        xt3_row_dimmed[i] = row->disabled != 0;
    }
    {
        struct Focalized_Xt3RowChoice choice;
        xt3_row_held[i] = !state->virt && Focalized_xt3MenuRowChoice(state->tab, xt3_path, state->depth,
                                                                      state->top + i, &choice) && choice.held;
    }
    row->opens = 0;
}

static void refresh_slot_copy(unsigned int dst, unsigned int src)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    xt3_rows[dst] = xt3_rows[src];
    copy_text((char *)state->labels[dst], (const char *)state->labels[src]);
    copy_text((char *)state->values[dst], (const char *)state->values[src]);
    state->opens[dst] = state->opens[src];
    xt3_row_opens[dst] = xt3_row_opens[src];
    xt3_row_dimmed[dst] = xt3_row_dimmed[src];
    xt3_row_held[dst] = xt3_row_held[src];
}

/* A CUSTOM n page of EDIT/SAVE CUSTOM SETTING holds its slot in the current settings, as stock's
 * page does: its depth while open (0 none), the slot, and the SET OK? question BACK asks. */
static unsigned char xt3_custom_slot, xt3_custom_prompt;
enum { XT3_PROMPT_SET = 1, XT3_PROMPT_RESET = 2 }; /* xt3_custom_prompt: SET OK? or RESET? */
void Focalized_xt3MenuCustomAbandon(void);
int Focalized_xt3MenuBack(void);

/* The check boxes MENU/OK has changed since their list opened, a bit a row. On a list the body names
 * (Focalized_xt3MenuBoxesUndo) stock's DISP/BACK puts them back and LEFT leaves with them kept. */
static unsigned int xt3_boxes_changed;

static void custom_close(int save)
{
    if (!xt3_custom_depth) return;
    xt3_custom_depth = 0;
    xt3_custom_prompt = 0;
    Focalized_xt3MenuCustomEditClose(save);
}

static void refresh(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    /* Any way out of the page but SET OK? (a tab change) leaves it as CANCEL does. */
    if (xt3_custom_depth && state->depth < xt3_custom_depth) custom_close(0);
    unsigned int per_page = XT3_STOCK_ROWS_PER_PAGE, i, listed = 0;
    Focalized_xppRowMasksBegin();
    state->rows = row_count();
    state->pages = (state->rows + per_page - 1u) / per_page;
    state->page = state->row / per_page;
    /* The count is published once the window is read: a long refresh must not show an empty window. */
    for (i = 0; i < per_page && state->top + i < state->rows; ++i) {
        refresh_slot(i);
        ++listed;
    }
    Focalized_xppRowMasksEnd();
    state->window_count = listed;
    xt3_row_cache_valid = 1;
    xt3_row_cache_tab = state->tab;
    xt3_row_cache_depth = state->depth;
    xt3_row_cache_virt = state->virt;
    xt3_row_cache_top = state->top;
    copy_text((char *)state->title, state->depth ? xt3_group_titles[state->depth - 1].utf8 :
                                                   xt3_tabs[state->tab].title.utf8);
}

static void refresh_scroll(unsigned int old_top)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int per_page = XT3_STOCK_ROWS_PER_PAGE;
    unsigned int cap = per_page;
    if (!xt3_row_cache_valid || xt3_row_cache_tab != state->tab ||
        xt3_row_cache_depth != state->depth || xt3_row_cache_virt != state->virt ||
        xt3_row_cache_top != old_top) {
        refresh();
        return;
    }
    state->page = state->row / per_page;
    if (state->top == old_top) return;
    if (state->top == old_top + 1u && state->window_count == cap && state->top + cap <= state->rows) {
        for (unsigned int i = 0; i + 1u < cap; ++i) refresh_slot_copy(i, i + 1u);
        Focalized_xppRowMasksBegin();
        refresh_slot(cap - 1u);
        Focalized_xppRowMasksEnd();
        xt3_row_cache_top = state->top;
        return;
    }
    if (old_top == state->top + 1u && state->window_count == cap) {
        for (unsigned int i = cap - 1u; i > 0; --i) refresh_slot_copy(i, i - 1u);
        Focalized_xppRowMasksBegin();
        refresh_slot(0);
        Focalized_xppRowMasksEnd();
        xt3_row_cache_top = state->top;
        return;
    }
    refresh();
}

/* ---- The value picker ---------------------------------------------------- */

/* A stock picker shows a page of slots, whatever its choices; the picker that describes its choices
 * (stock_info_picker) shows its five slots above the description panel. A window of a page there
 * left the choice a longer list holds below the slots: AF SPEED, 11 positions, opened on its sixth
 * with none of its five rows focused. */
enum { XT3_INFO_SLOTS = 5 };

/* The picker applies each focused choice as the focus moves (stock's film picker): the choice
 * applied last, which BACK keeps, and what a group of choices the focus passes takes back. Else
 * the choice stock holds. */
static unsigned int xt3_live;
static struct Focalized_XppLivePicker xt3_applied;
/* Stock is not of one mind about BACK in such a list. On the X-S10 its FILM SIMULATION and WHITE
 * BALANCE lists (the still and the movie menu's) keep the row under the cursor, and its COLOR
 * CHROME EFFECT, COLOR CHROME FX BLUE, FILTER SETTING and movie ZEBRA SETTING lists put back the
 * row they opened on (the settings bank before and after each key, stock boot, emulator,
 * 2026-12-22). A target names the settings of the second sort
 * (FOCAL_XT3_MENU_LIVE_BACK_RESTORES, a list); with none named BACK keeps every live choice. */
static int live_back_restores(unsigned int property)
{
#ifdef FOCAL_XT3_MENU_LIVE_BACK_RESTORES
    static const unsigned short restored[] = {FOCAL_XT3_MENU_LIVE_BACK_RESTORES};
    unsigned int index;
    for (index = 0; index < sizeof restored / sizeof restored[0]; ++index)
        if (restored[index] == property) return 1;
#else
    (void)property;
#endif
    return 0;
}

/* The picker's window of choices: the 8 slots of the popup, never more than the choices,
 * scrolled only as far as keeps the focused choice inside it. */
static unsigned int picker_rows(void)
{
    unsigned int w = xt3_info ? XT3_INFO_SLOTS : XT3_STOCK_ROWS_PER_PAGE;
    if (w > FOCAL_LIST_ROWS) w = FOCAL_LIST_ROWS;
    if (w > xt3_choices.count) w = xt3_choices.count;
    return w;
}

/* A strip cell shows the film's logo glyph when its caption starts with one ("<logo>/STANDARD"),
 * else the caption (the strip clips it to the cell). */
static void film_cell_text(const char *name, struct Focal_Text *out)
{
    unsigned int length = (unsigned char)name[0] >= 0xee ? 3u : 0;
    char text[FOCAL_TEXT_BYTES];
    if (!length || name[3] != '/') length = (unsigned int)strlen(name);
    if (length >= sizeof text) length = sizeof text - 1u;
    memcpy(text, name, length);
    text[length] = 0;
    Focal_textSet(out, text);
}

static void show_film(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int first = state->choice > XT3_FILM_STRIP_REACH ? state->choice - XT3_FILM_STRIP_REACH : 0;
    unsigned int last = state->choice + XT3_FILM_STRIP_REACH, index;
    char text[FOCAL_TEXT_BYTES];
    if (last >= xt3_choices.count) last = xt3_choices.count - 1u;
    xt3_film_first = first;
    xt3_film_cells = last + 1u - first;
    for (index = first; index <= last; ++index) {
        struct Focal_Text *cell = &xt3_film_cell[index - first];
        xt3_film_cell_icon[index - first] =
            Focalized_xt3IconGlyph(xt3_choices.choice[index].icon, FOCALIZED_XT3_ICON_PICKER, text);
        if (xt3_film_cell_icon[index - first])
            Focal_textSet(cell, text);
        else if (Focalized_xt3MenuChoiceText(&xt3_choices.choice[index], text, sizeof text))
            film_cell_text(text, cell);
        else
            Focal_textSet(cell, "");
    }
    if (Focalized_xt3MenuChoiceText(&xt3_choices.choice[state->choice], text, sizeof text))
        Focal_textSet(&xt3_film_name, text);
    else
        Focal_textSet(&xt3_film_name, "");
    /* A film with no description of its own (stock gives every stock film one) shows none. */
    if (!Focalized_xt3MenuChoiceDescription(&xt3_choices.choice[state->choice], xt3_film_description,
                                            sizeof xt3_film_description))
        xt3_film_description[0] = 0;
}

/* A choice whose record holds only an icon: its badge, else its number. */
static void icon_choice_label(const struct Focalized_XppChoice *choice, unsigned int index,
                              struct Focal_Row *row)
{
    char text[FOCAL_TEXT_BYTES];
    if (Focalized_xt3IconGlyph(choice->resource, FOCALIZED_XT3_ICON_BADGE, text) ||
        Focalized_xt3IconGlyph(choice->icon, FOCALIZED_XT3_ICON_BADGE, text)) {
        Focal_textSet(&row->label, text);
        return;
    }
    text[0] = (char)('0' + (index + 1u) / 10u % 10u);
    text[1] = (char)('0' + (index + 1u) % 10u);
    text[2] = 0;
    Focal_textSet(&row->label, index + 1u < 10u ? text + 1 : text);
}

static void show_choice(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    struct Focal_ListPage *page = &xt3_picker_page;
    unsigned int visible = picker_rows(), top = state->picker_top, index;
    if (state->choice < top) top = state->choice;
    if (state->choice >= top + visible) top = state->choice + 1u - visible;
    if (top + visible > xt3_choices.count) top = xt3_choices.count - visible;
    state->picker_top = top;
    page->row_count = (unsigned char)visible;
    page->more_above = top != 0;
    page->more_below = top + visible < xt3_choices.count;
    for (index = 0; index < visible; ++index) {
        const struct Focalized_XppChoice *choice = &xt3_choices.choice[top + index];
        struct Focal_Row *row = &page->rows[index];
        char text[FOCAL_TEXT_BYTES];
        memset(row, 0, sizeof *row);
        if (xt3_custom_prompt)
            Focal_textSet(&row->label, choice->key ? "OK" : "CANCEL");
        else if (state->virt == XT3_VIRTUAL_FUJIMOD)
            Focal_textSet(&row->label, state->row ?
                          Focalized_xt3SetupChoice(FOCALIZED_XT3_SETUP_ROWS, state->row - 1u, choice->key) :
                          Focalized_xt3StyleLabel((int)choice->key));
        else if (state->virt == XT3_VIRTUAL_FEATURES)
            Focal_textSet(&row->label, Focalized_xt3SetupChoice(FOCALIZED_XT3_SETUP_FEATURES, state->row, choice->key));
        else if (Focalized_xt3MenuChoiceText(choice, text, sizeof text))
            Focal_textSet(&row->label, text);
        else
            icon_choice_label(choice, top + index, row);
        row->disabled = !choice->allowed;
        /* The badge stock draws at the right of a choice whose record holds an icon. */
        if (!state->virt) {
            char badge[FOCAL_TEXT_BYTES];
            if (Focalized_xt3IconGlyph(Focalized_xt3MenuChoiceRowResource(state->tab, choice),
                                       FOCALIZED_XT3_ICON_BADGE, badge))
                Focal_textSet(&row->value, badge);
        }
        if (index < XT3_MENU_WINDOW) copy_text((char *)state->picker_labels[index], row->label.utf8);
    }
    for (index = visible; index < XT3_MENU_WINDOW; ++index)
        ((char *)state->picker_labels[index])[0] = 0;
    state->choice_key = xt3_choices.choice[state->choice].key;
    if (xt3_size) size_info(state->choice_key);
    if (xt3_film) show_film();
    else if (xt3_info && !Focalized_xt3MenuChoiceDescription(&xt3_choices.choice[state->choice],
                                                             xt3_film_description,
                                                             sizeof xt3_film_description))
        xt3_film_description[0] = 0;
}

/* Publishes which of the listed choices are not allowed. */
static void publish_disabled(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int index;
    for (index = 0; index < XT3_DISABLED_WORDS; ++index) state->disabled[index] = 0;
    for (index = 0; index < xt3_choices.count && index < FOCALIZED_XPP_MAX_CHOICES; ++index)
        if (!xt3_choices.choice[index].allowed) state->disabled[index / 32u] |= 1u << (index % 32u);
}

/* OK on a row with an enumerated setting opens the picker on the choice stock holds; on MENU STYLE,
 * the looks. 1 when it opened. */
static int open_picker(unsigned int index)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    if (xt3_custom_prompt) { /* CUSTOM n SET OK?: OK, CANCEL */
        Focalized_xppChoicesBind(&xt3_choices, xt3_choice_rows, FOCALIZED_XPP_MAX_CHOICES);
        xt3_choices.count = xt3_choices.allowed_count = 2;
        xt3_choices.choice[0].allowed = xt3_choices.choice[1].allowed = 1;
        xt3_choices.choice[0].key = 1;
        xt3_choices.choice[1].key = 0;
        xt3_choices.current = 0;
    } else if (state->virt == XT3_VIRTUAL_FUJIMOD && !state->row) {
        unsigned int i;
        Focalized_xppChoicesBind(&xt3_choices, xt3_choice_rows, FOCALIZED_XPP_MAX_CHOICES);
        xt3_choices.count = xt3_choices.allowed_count = (unsigned int)Focalized_xt3StyleCount();
        for (i = 0; i < xt3_choices.count; ++i) {
            xt3_choices.choice[i].allowed = 1;
            xt3_choices.choice[i].key = i;
        }
        xt3_choices.current = (unsigned int)Focalized_xt3StyleGet();
    } else if (state->virt == XT3_VIRTUAL_FUJIMOD || state->virt == XT3_VIRTUAL_FEATURES) {
        /* A row of the mods' settings: two choices, keyed 0 and 1. */
        const unsigned int list = state->virt == XT3_VIRTUAL_FUJIMOD ? FOCALIZED_XT3_SETUP_ROWS :
                                                                       FOCALIZED_XT3_SETUP_FEATURES;
        const unsigned int setup_row = state->virt == XT3_VIRTUAL_FUJIMOD ? state->row - 1u : state->row;
        Focalized_xppChoicesBind(&xt3_choices, xt3_choice_rows, FOCALIZED_XPP_MAX_CHOICES);
        xt3_choices.count = xt3_choices.allowed_count = 2;
        xt3_choices.choice[0].allowed = xt3_choices.choice[1].allowed = 1;
        xt3_choices.choice[1].key = 1;
        xt3_choices.current = Focalized_xt3SetupCurrent(list, setup_row);
    } else if (Focalized_xppChoicesBind(&xt3_choices, xt3_choice_rows, FOCALIZED_XPP_MAX_CHOICES),
               !Focalized_xt3MenuChoices(state->tab, xt3_path, state->depth, state->row,
                                         &xt3_choices)) {
        return 0;
    }
    xt3_page_picker = !state->virt && !xt3_custom_prompt && Focalized_xt3MenuPagePicker(state->tab, xt3_path, state->depth,
                                                                   state->row);
    memset(&xt3_picker_page, 0, sizeof xt3_picker_page);
    xt3_picker_page.focus_scope = FOCAL_FOCUS_SCOPE_ROWS;
    xt3_picker_page.accent_kind = is_setup_tab(state->tab) ? FOCAL_ACCENT_BLUE :
                                                                     FOCAL_ACCENT_RED;
    xt3_picker_page.title = xt3_rows[index].label;
    state->picker_top = 0;
    state->value = state->virt || xt3_custom_prompt ? xt3_choices.current :
                                                      Focalized_xppChoicesHeld(&xt3_choices);
    state->choices = xt3_choices.count;
    state->property = xt3_choices.property;
    state->choice = xt3_choices.current < xt3_choices.count && xt3_choices.choice[xt3_choices.current].allowed ?
        xt3_choices.current : 0;
    while (!xt3_choices.choice[state->choice].allowed) ++state->choice;
    xt3_live = xt3_choices.live;
    Focalized_xppLiveOpen(&xt3_choices, &xt3_applied);
    state->picker_current = xt3_choices.current;
    xt3_live = xt3_live && !xt3_custom_prompt;
    xt3_film = !state->virt && !xt3_custom_prompt && xt3_choices.property == XT3_FILM_PROPERTY;
    xt3_size = !state->virt && !xt3_custom_prompt && xt3_choices.property == XT3_SIZE_PROPERTY;
    xt3_info = !state->virt && !xt3_custom_prompt &&
               (xt3_choices.property == XT3_INFO_PICKER_PROPERTY ||
                xt3_choices.property == XT3_FLOG_PICKER_PROPERTY || xt3_choices.choice[0].numbered);
    if (xt3_custom_prompt) {
        char title[FOCAL_TEXT_BYTES];
        copy_text(title, xt3_custom_prompt == XT3_PROMPT_RESET ? "CUSTOM 1 RESET?" : "CUSTOM 1 SET OK?");
        title[7] = (char)('1' + xt3_custom_slot);
        Focal_textSet(&xt3_picker_page.title, title);
    }
    if (xt3_film || xt3_info) {
        xt3_film_title = xt3_rows[index].label;
        xt3_film_title.utf8[FOCAL_TEXT_BYTES - 1] = 0;
    }
    publish_disabled();
    show_choice();
    state->picker = 1; /* published last: the labels are in place when a reader sees it */
    return 1;
}

/* A live picker applies the focused choice through the stock path, as stock's does. */
static void apply_live(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    if (!xt3_live || state->choice == xt3_applied.applied) return;
    if (Focalized_xppLiveApply(&xt3_choices, &xt3_applied, state->choice)) {
        ++state->apply_count;
    } else {
        ++state->apply_refused;
    }
    /* A refused choice can leave the camera on the one its group took back. */
    if (xt3_applied.applied < xt3_choices.count) state->picker_current = xt3_applied.applied;
}

static void move_choice(int direction)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int next = state->choice, checked;
    for (checked = 0; checked < xt3_choices.count; ++checked) {
        next = direction < 0 ? (next + xt3_choices.count - 1u) % xt3_choices.count :
                               (next + 1u) % xt3_choices.count;
        if (xt3_choices.choice[next].allowed) break;
    }
    if (xt3_choices.choice[next].allowed) state->choice = next;
    show_choice();
    apply_live();
}

enum { XT3_BUSY_TIMEOUT_MS = 40000, XT3_BUSY_SHOW_MS = 1000 };
static unsigned int xt3_busy_since;
/* The message up now is on the display; until then, whether its layout is known and which one it is. */
static unsigned char xt3_busy_shown, xt3_busy_laid;
static FM_FocalMark xt3_busy_mark;

/* The message shown while a change of FUJIMOD SET-UP works: BOOT SETUP writes flash on the timer
 * task for a while and the camera is not usable meanwhile. The page draws it itself: the mod's
 * overlay does not reach the screen over the page on the camera. */
static void busy_message(unsigned int key)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    state->busy_frames = 0;
    xt3_busy_shown = xt3_busy_laid = 0;
    copy_text((char *)state->busy_text[0], Focalized_xt3SetupBusyText(key, 0));
    copy_text((char *)state->busy_text[1], Focalized_xt3SetupBusyText(key, 1));
}

static void busy_begin(unsigned int key)
{
    Focalized_xt3MenuState.busy = 1u + (key != 0);
    busy_message(key);
    xt3_busy_since = FM_FocalHost_timestampMs();
}

/* 1 once the display has reported the frame with the message. */
static int busy_shown(void)
{
    if (!xt3_busy_laid) {
        xt3_busy_mark = FM_FocalHost_laidOutMark();
        xt3_busy_laid = 1;
    }
    if (!xt3_busy_shown) xt3_busy_shown = FM_FocalHost_presentedSince(xt3_busy_mark) != 0;
    return xt3_busy_shown;
}

/* One frame step while a message may be up: BUSY_DRAW when it needs its first frame, BUSY_WAIT
 * while the change works, BUSY_DONE once it finished (the rows show the new value then). */
enum { XT3_BUSY_NONE, XT3_BUSY_DRAW, XT3_BUSY_WAIT, XT3_BUSY_DONE };
int Focalized_xt3MenuBusyStep(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    if (!state->busy) return XT3_BUSY_NONE;
    if (!state->busy_frames) return XT3_BUSY_DRAW;
    if (Focalized_xt3SetupBusy() && FM_FocalHost_timestampMs() - xt3_busy_since < XT3_BUSY_TIMEOUT_MS) {
        const unsigned int phase = Focalized_xt3SetupBusyPhase();
        const int shown = busy_shown();
        /* The change can replace its message while it is up (the backup's progress, a refusal). Each new one shows
         * that it still works, so the time limit starts again. The old one first gets its time to reach the display. */
        if (!strcmp((const char *)state->busy_text[0], Focalized_xt3SetupBusyText(state->busy - 1u, 0)) &&
            !strcmp((const char *)state->busy_text[1], Focalized_xt3SetupBusyText(state->busy - 1u, 1))) {
            if (shown) Focalized_xt3SetupBusyShown(phase);
            return XT3_BUSY_WAIT;
        }
        if (!shown && FM_FocalHost_timestampMs() - xt3_busy_since < XT3_BUSY_SHOW_MS) return XT3_BUSY_WAIT;
        xt3_busy_since = FM_FocalHost_timestampMs();
        busy_message(state->busy - 1u);
        return XT3_BUSY_DRAW;
    }
    state->busy = 0;
    state->value = Focalized_xt3SetupCurrent(FOCALIZED_XT3_SETUP_ROWS, state->row - 1u);
    refresh();
    return XT3_BUSY_DONE;
}

/* A choice that keeps the picker open (a catalog's page turn) changed the rows the setting lists:
 * list them again, with the focus on the first row that does not keep the picker open, as stock's
 * list does. 1 when the picker stays open. */
static int reopen_picker(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int index, first = 0;
    Focalized_xppChoicesBind(&xt3_choices, xt3_choice_rows, FOCALIZED_XPP_MAX_CHOICES);
    if (!Focalized_xt3MenuChoices(state->tab, xt3_path, state->depth, state->row, &xt3_choices))
        return 0;
    for (index = 0; index < xt3_choices.count; ++index)
        if (xt3_choices.choice[index].allowed && !xt3_choices.choice[index].keep_open) {
            first = index;
            break;
        }
    while (first + 1u < xt3_choices.count && !xt3_choices.choice[first].allowed) ++first;
    state->picker_top = 0;
    state->choices = xt3_choices.count;
    state->choice = first;
    /* The page held no choice of its own: the value in use is not one of its rows. */
    xt3_choices.current = xt3_choices.count;
    Focalized_xppLiveOpen(&xt3_choices, &xt3_applied);
    publish_disabled();
    show_choice();
    return 1;
}

/* OK in the picker: apply the focused choice through the stock path (a choice already held is
 * not applied again) and return to the rows, which read the new value. */
/* WB SHIFT in a custom setting's page. Stock's X-T3 page sets the white balance mode only; once a
 * mode (or a Kelvin value) is chosen there, R and B open on a page of their own, as the X-T4's page
 * leads to its shift. The values are the live shift of that mode, which SET OK? keeps in the slot
 * (recipes' wb_shift custom extra). The settings are the target's facts (the X-T3 5.11: xt3-511.h);
 * a target that does not name them has no shift editor: the X-T3's numbers are other settings
 * elsewhere (on the X-S10: frame line positions and Q MENU slots). */
#if defined(FOCAL_XT3_WB_PROPERTY) && defined(FOCAL_XT3_KELVIN_PROPERTY) && \
    defined(FOCAL_XT3_WB_SHIFT_R_PROPERTY) && defined(FOCAL_XT3_WB_SHIFT_B_PROPERTY)
#define XT3_WB_SHIFT_EDITOR 1
#define XT3_WB_PROPERTY FOCAL_XT3_WB_PROPERTY
#define XT3_KELVIN_PROPERTY FOCAL_XT3_KELVIN_PROPERTY
static const unsigned int xt3_wb_shift_property[2] = {FOCAL_XT3_WB_SHIFT_R_PROPERTY,
                                                      FOCAL_XT3_WB_SHIFT_B_PROPERTY}; /* R, B */
#else
#define XT3_WB_SHIFT_EDITOR 0
#define XT3_WB_PROPERTY 0u
#define XT3_KELVIN_PROPERTY 0u
static const unsigned int xt3_wb_shift_property[2] = {0u, 0u};
#endif
extern const unsigned int *const setp_conv_tables[];
static int open_editor(unsigned int index, const struct Focal_Editor *definition);

static int wb_shift_row_end(const unsigned int *row)
{
    return (row[0] == 0xffffu && row[1] == 0xffffu && row[2] == 0xffffu && row[3] == 0xffffu) ||
           (row[0] == 0xffffffffu && row[1] == 0xffffffffu && row[2] == 0xffffffffu && row[3] == 0xffffffffu);
}

/* The row of the shift table whose value (word 3) is `value`, or -1. */
static int wb_shift_key(unsigned int property, int value)
{
    const unsigned int *table = setp_conv_tables[property];
    int i;
    for (i = 0; table && i < 48 && !wb_shift_row_end(table + 4 * i); ++i)
        if ((int)table[4 * i + 3] == value) return i;
    return -1;
}

static void wb_shift_read(int values[FOCAL_EDITOR_FIELDS])
{
    unsigned int field;
    for (field = 0; field < 2; ++field) {
        const unsigned int *table = setp_conv_tables[xt3_wb_shift_property[field]];
        unsigned int key = Focalized_xppSettingGet(xt3_wb_shift_property[field]), i;
        int value = 0;
        if (table && key < 48u) {
            for (i = 0; i <= key && !wb_shift_row_end(table + 4 * i); ++i) {}
            if (i > key && (int)table[4 * key + 3] >= -9 && (int)table[4 * key + 3] <= 9)
                value = (int)table[4 * key + 3];
        }
        values[field] = value + 9;
    }
}

static void wb_shift_range(unsigned int field, const int values[FOCAL_EDITOR_FIELDS], int *minimum,
                           int *maximum)
{
    (void)field; (void)values;
    *minimum = 0;
    *maximum = 18;
}

static void wb_shift_format(unsigned int field, int value, char *out, unsigned int capacity)
{
    int shift = value - 9;
    if (capacity < 5u) { if (capacity) out[0] = 0; return; }
    out[0] = field ? 'B' : 'R';
    out[1] = shift < 0 ? '-' : shift > 0 ? '+' : ' ';
    out[2] = (char)('0' + (shift < 0 ? -shift : shift));
    out[3] = 0;
}

static void wb_shift_apply(const int values[FOCAL_EDITOR_FIELDS])
{
    unsigned int field;
    for (field = 0; field < 2; ++field) {
        int key = wb_shift_key(xt3_wb_shift_property[field], values[field] - 9);
        if (key >= 0) (void)Focalized_xppKeyApply(xt3_wb_shift_property[field], (unsigned int)key);
    }
}

static const struct Focal_Editor xt3_wb_shift_editor = {
    .field_count = 2,
    .read = wb_shift_read,
    .range = wb_shift_range,
    .format = wb_shift_format,
    .apply = wb_shift_apply,
};

static int wb_shift_editor_open(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    if (state->row < state->top) return 0;
    copy_text(xt3_editor_heading, "WB SHIFT");
    xt3_editor_unit_gaps = 0;
    return open_editor(state->row - state->top, &xt3_wb_shift_editor);
}

/* Keeps the focused row of a list whose cursor row is the setting (Focalized_xt3MenuRowChoice): the row's key
 * goes through stock's setter of the list's setting, as the generic picker's choice does. 1 when the list
 * holds the row after it (or is no such list), 0 when stock refused it. */
static int row_choice_keep(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    struct Focalized_Xt3RowChoice choice;
    if (state->virt || !Focalized_xt3MenuRowChoice(state->tab, xt3_path, state->depth, state->row, &choice) ||
        choice.held)
        return 1;
    if (Focalized_xppTableKeyApply(choice.table, choice.property, choice.key)) {
        ++state->apply_count;
        return 1;
    }
    ++state->apply_refused;
    return 0;
}

static void choose(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    if (xt3_custom_prompt == XT3_PROMPT_RESET) { /* OK resets the slot and leaves the page; CANCEL stays */
        int reset = xt3_choices.choice[state->choice].key != 0;
        state->picker = 0;
        xt3_custom_prompt = 0;
        if (reset) {
            Focalized_xt3MenuCustomReset();
            Focalized_xt3MenuCustomAbandon();
        }
        refresh();
        return;
    }
    if (xt3_custom_prompt) { /* OK saves the slot, CANCEL restores; either leaves the page */
        int save = xt3_choices.choice[state->choice].key != 0;
        state->picker = 0;
        custom_close(save);
        (void)Focalized_xt3MenuBack();
        return;
    }
    unsigned int again = !state->virt && xt3_choices.choice[state->choice].keep_open;
    unsigned int key = xt3_choices.choice[state->choice].key;
    if (again || state->choice != (xt3_live ? xt3_applied.applied : xt3_choices.current)) {
        int applied;
        if (state->virt == XT3_VIRTUAL_FUJIMOD && !state->row) {
            Focalized_xt3StyleSet((int)key);
            applied = 1;
        } else if (state->virt == XT3_VIRTUAL_FUJIMOD) {
            applied = Focalized_xt3SetupApply(FOCALIZED_XT3_SETUP_ROWS, state->row - 1u, key);
            if (applied == 2) busy_begin(key);
        } else if (state->virt == XT3_VIRTUAL_FEATURES) {
            applied = Focalized_xt3SetupApply(FOCALIZED_XT3_SETUP_FEATURES, state->row, key);
        } else if (xt3_live) {
            applied = Focalized_xppLiveApply(&xt3_choices, &xt3_applied, state->choice);
        } else {
            applied = Focalized_xppMenuApplyChoice(&xt3_choices, state->choice);
        }
        if (applied && !state->virt) Focalized_xt3SettingApplied(xt3_choices.property);
        if (applied) ++state->apply_count;
        else ++state->apply_refused;
        if (applied && again && reopen_picker()) return;
    }
    if (state->virt == XT3_VIRTUAL_FUJIMOD)
        state->value = state->row ? Focalized_xt3SetupCurrent(FOCALIZED_XT3_SETUP_ROWS, state->row - 1u) :
                                    (unsigned int)Focalized_xt3StyleGet();
    else if (state->virt == XT3_VIRTUAL_FEATURES)
        state->value = Focalized_xt3SetupCurrent(FOCALIZED_XT3_SETUP_FEATURES, state->row);
    else
        state->value = Focalized_xppChoicesHeld(&xt3_choices);
    state->picker = 0;
    if (XT3_WB_SHIFT_EDITOR && !state->virt && !xt3_page_picker && xt3_custom_depth &&
        state->depth >= xt3_custom_depth && (xt3_choices.property == XT3_WB_PROPERTY || xt3_choices.property == XT3_KELVIN_PROPERTY) &&
        wb_shift_editor_open())
        return;
    if (xt3_page_picker && !state->virt && state->depth + 2u <= FOCALIZED_XPP_MENU_DEPTH) {
        /* The chosen value's page of settings opens over the rows, as stock's popup leads to it. */
        unsigned int level = state->depth;
        xt3_group_titles[level] = xt3_picker_page.title;
        xt3_group_titles[level + 1] = xt3_picker_page.rows[state->choice - state->picker_top].label;
        xt3_path[level] = (unsigned char)state->row;
        xt3_path[level + 1] = (unsigned char)state->choice;
        xt3_saved_row[level] = state->row;
        xt3_saved_top[level] = state->top;
        xt3_saved_virt[level] = XT3_VIRTUAL_NONE;
        xt3_saved_row[level + 1] = state->choice;
        xt3_saved_top[level + 1] = 0;
        xt3_saved_virt[level + 1] = XT3_VIRTUAL_NONE;
        state->depth = level + 2u;
        xt3_page_picker_depth = (unsigned char)state->depth;
        state->row = 0;
        state->top = 0;
        if (!row_count()) { /* a page with no rows of its own */
            state->depth = level;
            xt3_page_picker_depth = 0;
            state->row = xt3_saved_row[level];
            state->top = xt3_saved_top[level];
        }
    }
    Focalized_xppMenuKept(); /* MENU/OK keeps the choice: a mod's choice goes to the card */
    refresh();
}

/* The row of fields the open group of fields edits (MOUNT ADAPTOR's focal length): stock's values
 * ranked by key, read from and applied to its own tables. */
static struct Focalized_XppFields xt3_fields;
static struct Focal_Editor xt3_field_editor;

/* 1 while the open editor's fields have names (GRAIN EFFECT's ROUGHNESS and SIZE): each is a row of its own then,
 * its name where a list row has its label (the list's rows are the fields, so xt3_rows holds it), its value in the
 * value column. */
static int editor_named(void)
{
    return xt3_editor.definition == &xt3_field_editor && xt3_fields.field[0].name;
}

/* The text of the editor's fields and the focused one, for the layout. */
static void editor_refresh(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    const struct Focal_Editor *definition = xt3_editor.definition;
    unsigned int field;
    for (field = 0; definition && field < definition->field_count; ++field) {
        const char *gap = definition->separator ? definition->separator(field) : 0;
        definition->format(field, xt3_editor.values[field], xt3_editor_text[field], XT3_EDITOR_TEXT);
        unsigned int at = 0;
        while (gap && gap[at] && at < 3u) { xt3_editor_gap[field][at] = gap[at]; ++at; }
        xt3_editor_gap[field][at] = 0;
        if (editor_named()) copy_text((char *)state->values[field], xt3_editor_text[field]);
    }
    state->editor_field = xt3_editor.field_cursor;
}

static void field_read(int values[FOCAL_EDITOR_FIELDS])
{
    unsigned int field;
    for (field = 0; field < xt3_fields.count; ++field) {
        int rank = Focalized_xppFieldRank(&xt3_fields.field[field],
                                          Focalized_xppShownKey(xt3_fields.field[field].property));
        values[field] = rank < 0 ? 0 : rank;
    }
}

static void field_range(unsigned int field, const int values[FOCAL_EDITOR_FIELDS], int *minimum,
                        int *maximum)
{
    *minimum = 0;
    *maximum = field < xt3_fields.count ? (int)xt3_fields.field[field].count - 1 : 0;
    /* INTERVAL: at 24 hours the minutes and seconds stay 0, as stock's wheel shows them. */
    if ((field == 1 || field == 2) && xt3_fields.field[0].property == XT3_INTERVAL_PROPERTY &&
        values[0] >= (int)xt3_fields.field[0].count - 1)
        *maximum = 0;
}

/* The unit written after a field: MOUNT ADAPTOR's focal length digits end in mm, INTERVAL's first
 * three fields are hours, minutes and seconds. */
static const char *field_separator(unsigned int field)
{
    if (xt3_fields.field[0].property == XT3_FOCAL_LENGTH_PROPERTY)
        return field + 1u == xt3_fields.count ? "mm" : 0;
    if (xt3_fields.field[0].property == XT3_INTERVAL_PROPERTY)
        return field == 0 ? "h" : field == 1 ? "m" : field == 2 ? "s" : 0;
    return 0;
}

static void field_format(unsigned int field, int value, char *out, unsigned int capacity)
{
    if (!capacity) return;
    out[0] = 0;
    if (field >= xt3_fields.count || value < 0) return;
    if (Focalized_xt3FieldText(&xt3_fields.field[field], (unsigned int)value, out, capacity)) return;
    /* A value stock draws as an icon (ADV. FILTER's) */
    {
        char glyph[5];
        if (Focalized_xt3IconGlyph(Focalized_xt3FieldResource(&xt3_fields.field[field], (unsigned int)value),
                                   FOCALIZED_XT3_ICON_PICKER, glyph) && capacity > 4u)
            memcpy(out, glyph, 5);
    }
}

static void field_apply(const int values[FOCAL_EDITOR_FIELDS])
{
    int held[FOCAL_EDITOR_FIELDS];
    unsigned int field;
    field_read(held);
    for (field = 0; field < xt3_fields.count; ++field)
        if (values[field] != held[field])
            (void)Focalized_xppFieldApply(&xt3_fields.field[field], (unsigned int)values[field]);
}

/* The fields of one line when they have no names and their values are short (digits); a line of its own for each
 * field otherwise. */
static void field_editor_define(void)
{
    unsigned int field, shorter = !xt3_fields.field[0].name;
    char text[FOCAL_TEXT_BYTES];
    memset(&xt3_field_editor, 0, sizeof xt3_field_editor);
    for (field = 0; field < xt3_fields.count; ++field) {
        field_format(field, 0, text, sizeof text);
        if (strlen(text) > 3u) shorter = 0;
    }
    xt3_field_editor.field_count = xt3_fields.count;
    for (field = 0; field < xt3_fields.count; ++field)
        xt3_field_editor.line_index[field] = (unsigned char)(shorter ? 0 : field < XT3_STOCK_ROWS_PER_PAGE ?
                                                                 field : XT3_STOCK_ROWS_PER_PAGE - 1u);
    xt3_field_editor.read = field_read;
    xt3_field_editor.range = field_range;
    xt3_field_editor.separator = field_separator;
    /* INTERVAL's number of times is its own row of digits below the interval. */
    if (xt3_fields.field[0].property == XT3_INTERVAL_PROPERTY)
        for (field = 0; field < xt3_fields.count; ++field) xt3_field_editor.line_index[field] = field > 2;
    xt3_field_editor.format = field_format;
    xt3_field_editor.apply = field_apply;
}

/* OK on DATE/TIME or a group of fields: the editor opens in a page of its own under the row's
 * title. */
static int open_editor(unsigned int index, const struct Focal_Editor *definition)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    if (!Focal_ListEditor_open(&xt3_editor, definition)) return 0;
    xt3_group_titles[state->depth] = xt3_rows[index].label;
    xt3_path[state->depth] = (unsigned char)state->row;
    xt3_saved_row[state->depth] = state->row;
    xt3_saved_top[state->depth] = state->top;
    xt3_saved_virt[state->depth] = state->virt;
    ++state->depth;
    state->row = 0;
    state->top = 0;
    state->editor = 1;
    refresh();
    editor_refresh();
    return 1;
}

/* Back to the list the editor opened from. */
static void editor_close(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    state->editor = 0;
    --state->depth;
    state->row = xt3_saved_row[state->depth];
    state->top = xt3_saved_top[state->depth];
    refresh();
}

int Focalized_xt3MenuPrepare(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    char text[FOCAL_TEXT_BYTES];
    unsigned int tab;
    if (!xt3_tables_get()) return 0;
    xt3_tab_count = Focalized_xt3MenuTabCount();
    if (xt3_tab_count > FOCALIZED_XT3_TABS) xt3_tab_count = FOCALIZED_XT3_TABS;
    state->tabs = xt3_tab_count;
    for (tab = 0; tab < xt3_tab_count; ++tab) {
        if (Focalized_xt3MenuTabTitle(tab, text, sizeof text)) split_title(text, &xt3_tabs[tab]);
        else memset(&xt3_tabs[tab], 0, sizeof xt3_tabs[tab]);
        copy_text((char *)state->tab_titles[tab], xt3_tabs[tab].title.utf8);
    }
    return xt3_tab_count != 0;
}

/* xt3_root.c: the menu closes; an open CUSTOM n page leaves as CANCEL does, back on its list. */
void Focalized_xt3MenuCustomAbandon(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    if (!xt3_custom_depth) return;
    if (state->depth >= xt3_custom_depth) {
        state->picker = 0;
        state->editor = 0;
        state->depth = xt3_custom_depth - 1u;
        state->virt = xt3_saved_virt[state->depth];
        state->row = xt3_saved_row[state->depth];
        state->top = xt3_saved_top[state->depth];
    }
    custom_close(0);
}

void Focalized_xt3MenuReset(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    Focalized_xt3MenuCustomAbandon();
    state->tab = 0;
    Focalized_xppSetupReads = 0;
    state->row = 0;
    state->top = 0;
    state->rail = 0;
    state->depth = 0;
    state->editor = 0;
    xt3_page_picker_depth = 0;
    state->virt = XT3_VIRTUAL_NONE;
    state->picker = 0;
    state->busy = 0;
    refresh();
}

/* xt3_root.c: the page that opened or closed. */
void Focalized_xt3MenuPublishOpenPage(unsigned int page) { Focalized_xt3MenuState.open_page = page; }

unsigned int Focalized_xt3MenuDepth(void) { return Focalized_xt3MenuState.depth; }

/* Keep the focused row on screen: the window scrolls a row at a time. */
static void follow(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int per_page = XT3_STOCK_ROWS_PER_PAGE, rows;
    Focalized_xppRowMasksBegin();
    rows = row_count();
    Focalized_xppRowMasksEnd();
    if (state->row < state->top) state->top = state->row;
    if (state->row >= state->top + per_page) state->top = state->row + 1u - per_page;
    if (rows > per_page && state->top > rows - per_page) state->top = rows - per_page;
    if (rows <= per_page) state->top = 0;
}

/* UP/DOWN and the rear dial: rows, or tabs while the rail has focus. */
void Focalized_xt3MenuMove(int direction)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    if (!direction || !xt3_tab_count || state->busy) return;
    if (state->editor) { /* UP raises the focused field, DOWN lowers it */
        if (Focal_ListEditor_step(&xt3_editor, -direction, 0)) editor_refresh();
        return;
    }
    if (state->picker) {
        move_choice(direction);
        return;
    }
    if (state->rail) {
        state->tab = direction < 0 ? (state->tab + xt3_tab_count - 1u) % xt3_tab_count :
                                     (state->tab + 1u) % xt3_tab_count;
        Focalized_xppSetupReads = (unsigned char)is_setup_tab(state->tab);
        state->row = 0;
        state->top = 0;
    } else {
        unsigned int rows = state->rows, old_top = state->top;
        if (!xt3_row_cache_valid || !rows) {
            Focalized_xppRowMasksBegin();
            rows = row_count();
            Focalized_xppRowMasksEnd();
        }
        if (!rows) return;
        state->row = direction < 0 ? (state->row + rows - 1u) % rows : (state->row + 1u) % rows;
        {
            unsigned int per_page = XT3_STOCK_ROWS_PER_PAGE;
            if (state->row < state->top) state->top = state->row;
            if (state->row >= state->top + per_page) state->top = state->row + 1u - per_page;
            if (rows > per_page && state->top > rows - per_page) state->top = rows - per_page;
            if (rows <= per_page) state->top = 0;
        }
        refresh_scroll(old_top);
        return;
    }
    refresh();
}

int Focalized_xt3MenuBack(void);

static unsigned int visible_row_count(void)
{
    unsigned int rows;
    Focalized_xppRowMasksBegin();
    rows = row_count();
    Focalized_xppRowMasksEnd();
    return rows;
}

/* The front dial: one page of rows (`rows_per_page`, the 8 rows of a stock page) forward or back,
 * on the page's first row. Past a tab's last page it goes on to the next tab's first page, and
 * before its first page to the previous tab's last page; inside a group it stops at the group's
 * ends. While the rail has focus it steps tabs. */
void Focalized_xt3MenuPageStep(int direction)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int per_page = XT3_STOCK_ROWS_PER_PAGE, rows, page, pages;
    if (!direction || !xt3_tab_count || state->editor || state->picker || state->busy) return;
    if (state->rail) {
        Focalized_xt3MenuMove(direction);
        return;
    }
    rows = visible_row_count();
    pages = rows ? (rows + per_page - 1u) / per_page : 0;
    page = rows ? state->row / per_page : 0;
    if (direction > 0 && page + 1u < pages) {
        page += 1u;
    } else if (direction < 0 && page > 0 && rows) {
        page -= 1u;
    } else {
        if (state->depth) return;
        state->tab = direction < 0 ? (state->tab + xt3_tab_count - 1u) % xt3_tab_count :
                                     (state->tab + 1u) % xt3_tab_count;
        Focalized_xppSetupReads = (unsigned char)is_setup_tab(state->tab);
        rows = visible_row_count();
        page = direction < 0 && rows ? (rows - 1u) / per_page : 0;
    }
    state->row = page * per_page;
    state->top = state->row;
    follow();
    refresh();
}

/* LEFT focuses the rail, RIGHT (or OK on the rail) the rows. 1 when it moved. In a group or a
 * value picker LEFT goes back, as BACK does. */
int Focalized_xt3MenuFocusRail(int rail)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    if (state->editor) { /* LEFT and RIGHT move between the fields */
        if (state->busy || !Focal_ListEditor_move(&xt3_editor, rail ? -1 : 1)) return 0;
        editor_refresh();
        return 1;
    }
    if (rail && (state->depth || state->picker) && !state->busy) {
        if (!state->picker) xt3_boxes_changed = 0; /* LEFT keeps the boxes changed */
        return Focalized_xt3MenuBack();
    }
    if (state->depth || state->picker || state->busy || (state->rail != 0) == (rail != 0)) return 0;
    state->rail = rail != 0;
    refresh();
    return 1;
}

static int activate_row(int right_enter);

/* RIGHT on a row (d-pad or focus lever, press only): enter its submenu, value picker, editor,
 * text editor or stock screen, as MENU/OK does, without confirming pickers/editors or toggling
 * in-place checkboxes/save actions. 1 when the page changed. */
int Focalized_xt3MenuRightEnter(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    if (state->busy || state->editor || state->picker || state->rail) return 0;
    return activate_row(1);
}

/* OK on a row that opens a group of rows (no setting of its own) shows that group's rows; OK on
 * a row with an enumerated setting opens its value picker, and OK in the picker applies the
 * focused choice. 1 when the page changed. Rows with any other kind of setting do nothing. */
int Focalized_xt3MenuActivate(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    if (state->busy) return 0;
    if (state->editor) { /* OK writes every field once and returns to the list */
        if (!Focal_ListEditor_accept(&xt3_editor)) return 0;
        editor_close();
        return 1;
    }
    if (state->picker) {
        choose();
        return 1;
    }
    if (state->rail) return Focalized_xt3MenuFocusRail(0);
    return activate_row(0);
}

static int activate_row(int right_enter)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int index;
    if (state->row < state->top || state->row >= state->top + XT3_MENU_WINDOW ||
        state->row >= state->rows)
        return 0;
    index = state->row - state->top;
    if (!right_enter && custom_load_row_here() && state->row == stock_row_count()) {
        Focalized_xt3MenuCustomLoadCurrent(); /* the page shows the current settings to edit */
        refresh();
        return 1;
    }
    /* Stock's menu leaves a dimmed row shut: the cursor lands on it and OK does nothing. */
    if (!state->virt && xt3_row_dimmed[index]) return 0;
    if (!right_enter && !state->virt && xt3_custom_depth && state->depth == xt3_custom_depth &&
        Focalized_xt3MenuCustomResetRow(state->tab, xt3_path, state->depth, state->row)) {
        xt3_custom_prompt = XT3_PROMPT_RESET; /* CUSTOM n RESET?: OK, CANCEL */
        if (open_picker(index)) return 1;
        xt3_custom_prompt = 0;
        return 0;
    }
    if (!right_enter && !state->virt && state->depth &&
        Focalized_xt3MenuSaveCustom(state->tab, xt3_path, state->depth, state->row)) {
        Focalized_xt3MenuCustomAbandon(); /* back on the C1-C7 list, nothing left to save */
        refresh();
        return 1;
    }
    if (!state->virt) { /* a row of a list whose cursor row is the setting */
        struct Focalized_Xt3RowChoice choice;
        if (Focalized_xt3MenuRowChoice(state->tab, xt3_path, state->depth, state->row, &choice)) {
            /* MENU/OK or RIGHT on a row with a second list keeps the row and opens that list; MENU/OK on any
             * other row keeps it and leaves the list. Both as stock's list does. A second list that is a
             * screen of stock's own (the Q menu editor of a slot count) is handed over: stock's list stores
             * the row as its cursor reaches it. */
            struct Focalized_Xt3StockRoute route = {0};
            if (!choice.opens && right_enter) return 0;
            if (choice.opens && Focalized_xt3MenuStockAction(state->tab, xt3_path, state->depth, state->row,
                                                             &route)) {
                Focalized_xt3StockHandoff(&route);
                return 0;
            }
            if (!row_choice_keep()) return 0;
            return choice.opens ? open_picker(index) : Focalized_xt3MenuBack();
        }
    }
    if (!state->virt) { /* a text row: the keyboard opens on the string stock holds */
        unsigned int property = Focalized_xt3MenuListValueProperty(state->tab, xt3_path, state->depth,
                                                                   state->row);
        if (Focalized_xt3TextEditorHasField(property))
            return Focalized_xt3TextEditorOpen(property, is_setup_tab(state->tab) ? FOCAL_ACCENT_BLUE :
                                                                                   FOCAL_ACCENT_RED);
    }
    if (FOCALIZED_XT3_TONE_EDITOR && !state->virt) { /* the target's own HIGHLIGHT and SHADOW settings */
        unsigned int tc_prop = Focalized_xt3MenuListProperty(state->tab, xt3_path, state->depth, state->row);
        struct Focalized_XppFields pair_fields;
        unsigned int tc_item = 0;
        const int pair = pair_row(state->row, xt3_rows[index].label.utf8, &pair_fields);
        if (pair == 0 || pair == 1 || Focalized_xt3ToneCurveProperty(tc_prop, &tc_item)) {
            if (Focalized_xt3ToneCurveOpen(pair == 1, tc_item,
                                           Focalized_xt3MenuRowItem(state->tab, xt3_path, state->depth,
                                                                    state->row))) {
                refresh();
                return 1;
            }
        }
    }
    if (!state->virt && !right_enter &&
        Focalized_xt3MenuModCommand(state->tab, xt3_path, state->depth, state->row)) {
        refresh();
        return 1;
    }
    if (!state->virt) { /* an action stock runs itself: stock's menu takes over at the row */
        struct Focalized_Xt3StockRoute route = {0};
        if (Focalized_xt3MenuStockAction(state->tab, xt3_path, state->depth, state->row, &route)) {
            Focalized_xt3StockHandoff(&route);
            return 0;
        }
    }
    if (!xt3_row_opens[index]) return 0;
    if (!state->virt && state->depth) { /* a check box row: OK writes the other value in place */
        unsigned int toggle_property, checked;
        if (Focalized_xt3MenuToggle(state->tab, xt3_path, state->depth, state->row,
                                    &toggle_property, &checked)) {
            if (right_enter) return 0;
            if (Focalized_xt3MenuToggleApply(state->tab, xt3_path, state->depth, state->row)) {
                ++state->apply_count;
                if (state->row < 32u) xt3_boxes_changed ^= 1u << state->row;
            } else ++state->apply_refused;
            refresh();
            return 1;
        }
    }
    if (!state->virt && Focalized_xt3MenuValueEditor(state->tab, xt3_path, state->depth, state->row))
        { xt3_editor_heading[0] = xt3_editor_unit_gaps = 0; return open_editor(index, &Focalized_Editor_dateTime); }
    if (!state->virt && Focalized_xt3MenuFieldGroup(state->tab, xt3_path, state->depth, state->row,
                                                    &xt3_fields)) {
        int focal = xt3_fields.field[0].property == XT3_FOCAL_LENGTH_PROPERTY && state->depth;
        field_editor_define();
        /* MOUNT ADAPTOR's focal length: stock titles the page with the lens, headed INPUT FOCAL
         * LENGTH, its digits followed by mm. */
        copy_text(xt3_editor_heading, focal ? "INPUT FOCAL LENGTH" : "");
        xt3_editor_unit_gaps = 1;
        if (!open_editor(index, &xt3_field_editor)) return 0;
        if (focal && state->depth >= 2) xt3_group_titles[state->depth - 1] = xt3_group_titles[state->depth - 2];
        if (xt3_fields.field[0].property == XT3_INTERVAL_PROPERTY)
            Focal_textSet(&xt3_group_titles[state->depth - 1], "INTERVAL/NUMBER OF TIMES");
        return 1;
    }
    if ((state->virt == XT3_VIRTUAL_FUJIMOD &&
         !(state->row && Focalized_xt3SetupOpensList(FOCALIZED_XT3_SETUP_ROWS, state->row - 1u))) ||
        state->virt == XT3_VIRTUAL_FEATURES ||
        (!state->virt && state->row < stock_row_count() &&
         Focalized_xt3MenuListProperty(state->tab, xt3_path, state->depth, state->row)))
        return open_picker(index);
    /* A list at the deepest level holds pickers only; a page cannot open below it. */
    if (state->depth >= FOCALIZED_XPP_MENU_DEPTH) return 0;
    const int custom_slot = state->virt || xt3_custom_depth ? -1 :
        Focalized_xt3MenuCustomEditSlot(state->tab, xt3_path, state->depth, state->row);
    xt3_group_titles[state->depth] = xt3_rows[index].label;
    xt3_path[state->depth] = (unsigned char)state->row;
    xt3_saved_virt[state->depth] = state->virt;
    if (!state->virt) Focalized_xt3MenuPageOpens(state->tab, xt3_path, state->depth, state->row);
    /* SET UP > FUJIMOD SET-UP: FocalUI's own list, and HIDE FEATURES below it. */
    if (state->virt == XT3_VIRTUAL_FUJIMOD) state->virt = XT3_VIRTUAL_FEATURES;
    else if (fujimod_row_here() && state->row == stock_row_count()) state->virt = XT3_VIRTUAL_FUJIMOD;
    xt3_saved_row[state->depth] = state->row;
    xt3_saved_top[state->depth] = state->top;
    ++state->depth;
    state->row = 0;
    state->top = 0;
    xt3_boxes_changed = 0;
    if (!row_count()) { /* a group with no rows of its own */
        --state->depth;
        state->virt = xt3_saved_virt[state->depth];
        state->row = xt3_saved_row[state->depth];
        state->top = xt3_saved_top[state->depth];
        return 0;
    }
    if (custom_slot >= 0 && Focalized_xt3MenuCustomEditOpen((unsigned int)custom_slot)) {
        xt3_custom_depth = (unsigned char)state->depth;
        xt3_custom_slot = (unsigned char)custom_slot;
    }
    if (!state->virt) { /* a list whose cursor row is the setting opens on the row it holds, as stock's */
        struct Focalized_Xt3RowChoice choice;
        unsigned int at;
        for (at = 0; Focalized_xt3MenuRowChoice(state->tab, xt3_path, state->depth, at, &choice); ++at)
            if (choice.held) {
                state->row = at;
                break;
            }
    }
    refresh();
    return 1;
}

/* BACK leaves the picker (a live picker keeps the choice it applied, or puts back the one it opened
 * on where stock's list does, live_back_restores; any other restores the value stock holds: it
 * applied nothing), or a group for the list it opened from. 1 when it did, 0 at a tab's own list. */
int Focalized_xt3MenuBack(void)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    if (state->busy) return 1;
    if (state->editor) {
        (void)Focal_ListEditor_cancel(&xt3_editor);
        editor_close();
        return 1;
    }
    if (state->picker) {
        state->picker = 0;
        xt3_custom_prompt = 0; /* BACK at SET OK? stays on the page */
        if (xt3_live) {
            /* The choice the picker opened on goes back through the path that applied the others. */
            if (live_back_restores(xt3_choices.property) && xt3_applied.applied != xt3_choices.current &&
                xt3_choices.current < xt3_choices.count) {
                if (Focalized_xppLiveApply(&xt3_choices, &xt3_applied, xt3_choices.current)) {
                    state->picker_current = xt3_choices.current;
                    ++state->apply_count;
                } else {
                    ++state->apply_refused;
                }
            }
            state->value = Focalized_xppChoicesHeld(&xt3_choices);
            /* What BACK leaves in use is kept as MENU/OK's choice is. */
            Focalized_xppMenuKept();
            refresh();
        }
        return 1;
    }
    if (!state->depth) return 0;
    if (xt3_custom_depth && state->depth == xt3_custom_depth) {
        xt3_custom_prompt = XT3_PROMPT_SET;
        if (open_picker(state->row - state->top)) return 1;
        xt3_custom_prompt = 0;
    }
    if (xt3_boxes_changed && !state->virt && Focalized_xt3MenuBoxesUndo(state->tab, xt3_path, state->depth)) {
        unsigned int row; /* DISP/BACK: each box changed in this visit takes its other value again */
        for (row = 0; xt3_boxes_changed; ++row, xt3_boxes_changed >>= 1)
            if ((xt3_boxes_changed & 1u) && Focalized_xt3MenuToggleApply(state->tab, xt3_path, state->depth, row))
                ++state->apply_count;
    }
    xt3_boxes_changed = 0;
    --state->depth;
    if (state->depth + 1u == xt3_page_picker_depth) { /* back over the picker's own level */
        --state->depth;
        xt3_page_picker_depth = 0;
    }
    state->virt = xt3_saved_virt[state->depth];
    state->row = xt3_saved_row[state->depth];
    state->top = xt3_saved_top[state->depth];
    refresh();
    return 1;
}

/* ---- The screen ---------------------------------------------------------- */

/* The stock X-T3 tab strip, measured on its 720 by 480 screen (all in pixels): the icon strip
 * x 0..62 (x 0..81 and a 4 pixel tab colored line while the rail has focus) over a black gutter to
 * x 101, a 54 pixel pitch from y 60. The selected tab is a plate x 0..85 (light gray, a lighter
 * gray while the rail has focus) with a black icon and, to its right x 63..81, one square per page
 * of the tab: the current page 18 by 16 in the tab's accent, the others 9 by 8 dark. With list
 * focus a left-pointing triangle sits at the plate's edge (x 90..97); with rail focus the plate
 * reaches x 100 in the accent with a right-pointing triangle. An empty MY MENU shows its tab
 * dimmed. This is the only place the stock strip's numbers live, so a menu style can swap it. */
struct xt3_rail_style {
    unsigned short pitch, band, band_focused, line, plate, block, dots_width, dot_gap, pointer;
    unsigned char dot_small_width, dot_small_height, dot_big_height, max_dots, icon_size,
        icon_selected_size;
    Clay_Color band_list, band_rail, plate_list, plate_rail, icon_selected, dot_small, pointer_list,
        pointer_rail, my_list, my_rail, line_remainder;
};

static const struct xt3_rail_style xt3_rail_style = {
    .pitch = 54, .band = 63, .band_focused = 82, .line = 4, .plate = 86, .block = 15,
    .dots_width = 19, .dot_gap = 9, .pointer = 8,
    .dot_small_width = 9, .dot_small_height = 8, .dot_big_height = 16, .max_dots = 6,
    .icon_size = 40, .icon_selected_size = 56,
    .band_list = {25, 25, 25, 255}, .band_rail = {55, 55, 55, 255},
    .plate_list = {160, 160, 160, 255}, .plate_rail = {220, 220, 220, 255},
    .icon_selected = {0, 0, 0, 255}, .dot_small = {55, 55, 55, 255},
    .pointer_list = {180, 180, 180, 255}, .pointer_rail = {220, 220, 220, 255},
    .my_list = {60, 60, 60, 255}, .my_rail = {100, 100, 100, 255},
    .line_remainder = {80, 80, 80, 255},
};

/* The pointer: `pointer` one pixel strips, 2 pixels taller each, tip left or right. */
static void rail_pointer(const struct xt3_rail_style *style, int points_left, Clay_Color color)
{
    unsigned int i;
    CLAY(FOCAL_ID("xt3-pointer"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(style->pointer), CLAY_SIZING_FIXED(style->pitch)},
                   .layoutDirection = CLAY_LEFT_TO_RIGHT,
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
    }) {
        for (i = 0; i < style->pointer; ++i) FOCAL_KEYED(i)
            CLAY(FOCAL_ID("xt3-pointer-strip"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(1), CLAY_SIZING_FIXED(
                    2u * (points_left ? i + 1u : style->pointer - i))}},
                .backgroundColor = color,
            }) {}
    }
}

/* The page squares of the selected tab. */
static void rail_dots(const struct xt3_rail_style *style, Clay_Color accent)
{
    const volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int pages = state->pages ? state->pages : 1u, page;
    if (pages > style->max_dots) pages = style->max_dots;
    CLAY(FOCAL_ID("xt3-dots"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(style->dots_width), CLAY_SIZING_FIXED(style->pitch)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = style->dot_gap,
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
    }) {
        for (page = 0; page < pages; ++page) FOCAL_KEYED(page) {
            int current = page == state->page;
            CLAY(FOCAL_ID("xt3-dot"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(current ? style->dots_width :
                                                                  style->dot_small_width),
                                      CLAY_SIZING_FIXED(current ? style->dot_big_height :
                                                                  style->dot_small_height)}},
                .backgroundColor = current ? accent : style->dot_small,
            }) {}
        }
    }
}

/* One tab of the strip. `glyph` is empty for the dimmed MY MENU placeholder, which draws "MY". */
static void rail_tab(const struct xt3_rail_style *style, const struct Focal_Theme *theme,
                     const char *glyph, int selected, int dimmed, unsigned char accent_kind,
                     unsigned int size)
{
    const volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    int focused = state->rail != 0;
    Clay_Color accent = Focal_Theme_accent(theme, accent_kind);
    Clay_Color line = dimmed ? style->line_remainder :
        accent_kind == FOCAL_ACCENT_BLUE ? theme->tab_strip_blue : theme->tab_strip_red;
    Clay_Color ink = dimmed ? (focused ? style->my_rail : style->my_list) :
        selected ? style->icon_selected : (focused ? theme->tab_ink_focused : theme->tab_ink);
    Clay_Color band = focused ? style->band_rail : style->band_list;
    CLAY(FOCAL_ID("xt3-tab"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(style->pitch)},
                   .layoutDirection = CLAY_LEFT_TO_RIGHT},
    }) {
        CLAY(FOCAL_ID("xt3-tab-icon"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(style->band), CLAY_SIZING_GROW(0)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = selected ? (focused ? style->plate_rail : style->plate_list) : band,
        }) {
            if (glyph[0])
                CLAY_TEXT(Focal_text(glyph, 3), CLAY_TEXT_CONFIG({
                    .fontSize = size, .textColor = ink, .wrapMode = CLAY_TEXT_WRAP_NONE}));
            else
                CLAY_TEXT(CLAY_STRING("MY"), CLAY_TEXT_CONFIG({
                    .fontSize = size, .textColor = ink, .fontId = 1,
                    .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
        if (selected) {
            CLAY(FOCAL_ID("xt3-tab-plate"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(style->plate - style->band),
                                      CLAY_SIZING_GROW(0)}},
                .backgroundColor = focused ? style->plate_rail : style->plate_list,
            }) {
                rail_dots(style, accent);
            }
            CLAY(FOCAL_ID("xt3-tab-block"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(style->block), CLAY_SIZING_GROW(0)},
                           .padding = {4, 0, 0, 0}},
                .backgroundColor = focused ? accent : (Clay_Color){0, 0, 0, 255},
            }) {
                rail_pointer(style, !focused, focused ? style->pointer_rail : style->pointer_list);
            }
        } else if (focused) {
            CLAY(FOCAL_ID("xt3-tab-gap"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(style->band_focused - style->band),
                                      CLAY_SIZING_GROW(0)}},
                .backgroundColor = band,
            }) {}
            CLAY(FOCAL_ID("xt3-tab-line"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(style->line), CLAY_SIZING_GROW(0)}},
                .backgroundColor = line,
            }) {}
        }
    }
}

/* A group page keeps the strip on the left, narrower and dimmed (measured on stock's group pages):
 * 34 pixel icon cells with the current tab's plate, then a rule and shaded edge to x 60 with the
 * left-pointing triangle at the current tab. The list, rows and title then start at x 61. */
enum { XT3_NEST_LIST_LEFT = 61, XT3_NEST_SHIFT = 22, XT3_NEST_TITLE_LEFT = 41,
       XT3_NEST_ARROW_LEFT = 636 };

struct xt3_nest_style {
    unsigned char icon_width, icon_size, icon_selected_size;
    Clay_Color plate, ink, black, rule, shade_a, shade_b, edge_a, edge_b, edge_c, pointer;
};

static const struct xt3_nest_style xt3_nest_style = {
    .icon_width = 34, .icon_size = 28, .icon_selected_size = 38,
    .plate = {110, 110, 110, 255}, .ink = {90, 90, 90, 255}, .black = {0, 0, 0, 255},
    .rule = {60, 60, 60, 255}, .shade_a = {38, 38, 38, 255}, .shade_b = {30, 30, 30, 255},
    .edge_a = {27, 27, 27, 255}, .edge_b = {10, 10, 10, 255}, .edge_c = {2, 2, 2, 255},
    .pointer = {180, 180, 180, 255},
};

/* `slot` numbers the pieces of one scope: FOCAL_ID names are scoped by component and key, not by
 * Clay parent, so two pieces of a scope with one slot are a duplicate identity (layout error). */
static void nest_piece(unsigned int slot, unsigned int width, Clay_Color color)
{
    CLAY(FOCAL_IDI("xt3-nest-piece", slot), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_GROW(0)}},
        .backgroundColor = color,
    }) {}
}

static void nest_tab(const char *glyph, int selected)
{
    const struct xt3_nest_style *nest = &xt3_nest_style;
    const struct xt3_rail_style *style = &xt3_rail_style;
    CLAY(FOCAL_ID("xt3-nest-tab"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(style->pitch)},
                   .layoutDirection = CLAY_LEFT_TO_RIGHT},
    }) {
        CLAY(FOCAL_ID("xt3-nest-icon"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(nest->icon_width), CLAY_SIZING_GROW(0)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = selected ? nest->plate : style->band_list,
        }) {
            if (glyph && glyph[0])
                CLAY_TEXT(Focal_text(glyph, 3), CLAY_TEXT_CONFIG({
                    .fontSize = selected ? nest->icon_selected_size : nest->icon_size,
                    .textColor = selected ? style->icon_selected : nest->ink,
                    .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
        nest_piece(0, 2, nest->black);
        nest_piece(1, 4, nest->rule);
        nest_piece(2, 1, nest->shade_a);
        CLAY(FOCAL_ID("xt3-nest-pointer"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(17), CLAY_SIZING_GROW(0)},
                       .padding = {6, 0, 0, 0}},
            .backgroundColor = nest->shade_b,
        }) {
            if (selected) rail_pointer(style, 1, nest->pointer);
        }
        nest_piece(3, 1, nest->edge_a);
        nest_piece(4, 1, nest->edge_b);
        nest_piece(5, 1, nest->edge_c);
    }
}

static void nest_rail(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct xt3_nest_style *nest = &xt3_nest_style;
    const struct xt3_rail_style *style = &xt3_rail_style;
    const volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int tab;
    CLAY(FOCAL_ID("xt3-rail"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_NEST_LIST_LEFT), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .backgroundColor = style->band_list,
    }) {
        CLAY(FOCAL_ID("xt3-nest-head"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->title_height)},
                       .layoutDirection = CLAY_LEFT_TO_RIGHT},
        }) {
            CLAY(FOCAL_ID("xt3-nest-head-icon"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(nest->icon_width + 2), CLAY_SIZING_GROW(0)}},
                .backgroundColor = nest->black,
            }) {}
            nest_piece(0, 4, nest->rule);
            nest_piece(1, 1, nest->shade_a);
            nest_piece(2, 17, nest->shade_b);
            nest_piece(3, 1, nest->edge_a);
            nest_piece(4, 1, nest->edge_b);
            nest_piece(5, 1, nest->edge_c);
        }
        for (tab = 0; tab < xt3_tab_count; ++tab) FOCAL_KEYED(tab) {
            int selected = tab == state->tab;
            nest_tab(xt3_tabs[tab].glyph, selected);
        }
        CLAY(FOCAL_ID("xt3-nest-rest"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_LEFT_TO_RIGHT},
        }) {
            CLAY(FOCAL_ID("xt3-nest-rest-icon"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(nest->icon_width), CLAY_SIZING_GROW(0)}},
                .backgroundColor = style->band_list,
            }) {}
            nest_piece(6, 2, nest->black);
            nest_piece(7, 4, nest->rule);
            nest_piece(8, 1, nest->shade_a);
            nest_piece(9, 17, nest->shade_b);
            nest_piece(10, 1, nest->edge_a);
            nest_piece(11, 1, nest->edge_b);
            nest_piece(12, 1, nest->edge_c);
        }
    }
}

/* The rail: the black gutter behind a 60 pixel head (the tab color tag), the tabs, and the strip's
 * remainder. The tab icons are the stock glyphs the tab titles start with. */

/* ---- Touch gestures ------------------------------------------------------------------------ */

struct xt3_rail_touch {
    float top_offset;
    float pitch;
    unsigned int down_tab;
};

struct xt3_rows_touch {
    float row_height;
    unsigned int down_index;
    unsigned int pan_start_top;
    int pan_last_steps;
};

struct xt3_picker_touch {
    float row_height;
    unsigned int lead;
    unsigned int visible;
    unsigned int down_choice;
    int pan_last_steps;
};

static struct xt3_rail_touch xt3_rail_touch;
static struct xt3_rows_touch xt3_rows_touch;
static struct xt3_picker_touch xt3_picker_touch;

static int xt3_touch_rail_tab(const struct xt3_rail_touch *t, float local_y, unsigned int *tab)
{
    float y = local_y - t->top_offset;
    unsigned int index;
    if (t->pitch <= 0.0f || y < 0.0f) return 0;
    index = (unsigned int)(y / t->pitch);
    if (index >= xt3_tab_count) return 0;
    *tab = index;
    return 1;
}

static int xt3_rail_tap(void *context, const struct Focal_Gesture *gesture)
{
    struct xt3_rail_touch *t = context;
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int tab;
    if (!t || !xt3_tab_count || state->busy || state->depth || state->picker || state->editor)
        return 0;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) {
        if (!xt3_touch_rail_tab(t, gesture->local_y, &tab)) return 0;
        t->down_tab = tab;
        return 1;
    }
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) {
        if (!xt3_touch_rail_tab(t, gesture->local_y, &tab) || tab != t->down_tab) return 1;
        state->tab = tab;
        Focalized_xppSetupReads = (unsigned char)is_setup_tab(state->tab);
        state->row = 0;
        state->top = 0;
        state->rail = 0;
        refresh();
        FM_FocalHost_redraw();
        FM_FocalHost_inputSound();
        return 1;
    }
    return 1;
}

static int xt3_rows_tap(void *context, const struct Focal_Gesture *gesture)
{
    struct xt3_rows_touch *t = context;
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int index;
    if (!t || t->row_height <= 0.0f || state->busy || state->picker || state->editor ||
        !state->window_count)
        return 0;
    if (gesture->local_y < 0.0f) return 0;
    index = (unsigned int)(gesture->local_y / t->row_height);
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) {
        if (index >= state->window_count) return 0;
        t->down_index = index;
        return 1;
    }
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) {
        float dx = gesture->x - gesture->start_x;
        float dy = gesture->y - gesture->start_y;
        if (dx < 0.0f) dx = -dx;
        if (dy < 0.0f) dy = -dy;
        if (dx > 36.0f || dy > 36.0f || index >= state->window_count || index != t->down_index)
            return 1;
        state->rail = 0;
        state->row = state->top + index;
        refresh();
        (void)Focalized_xt3MenuActivate();
        FM_FocalHost_redraw();
        FM_FocalHost_inputSound();
        return 1;
    }
    return 1;
}

static int xt3_rows_pan(void *context, const struct Focal_Gesture *gesture)
{
    struct xt3_rows_touch *t = context;
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int per_page = XT3_STOCK_ROWS_PER_PAGE;
    if (!t || t->row_height <= 0.0f || state->busy || state->picker || state->editor ||
        state->rows <= per_page)
        return 0;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return 1;
    if (gesture->phase == FOCAL_GESTURE_BEGAN) {
        t->pan_start_top = state->top;
        t->pan_last_steps = 0;
        return 1;
    }
    if (gesture->phase == FOCAL_GESTURE_CHANGED) {
        int steps = (int)(-gesture->translation_y / t->row_height);
        if (steps != t->pan_last_steps) {
            int max_top = (int)(state->rows - per_page);
            int target = (int)t->pan_start_top + steps;
            if (target < 0) target = 0;
            if (target > max_top) target = max_top;
            state->top = (unsigned int)target;
            if (state->row < state->top) state->row = state->top;
            if (state->row >= state->top + per_page) state->row = state->top + per_page - 1u;
            if (state->row >= state->rows) state->row = state->rows - 1u;
            state->rail = 0;
            t->pan_last_steps = steps;
            refresh();
            FM_FocalHost_redraw();
        }
        return 1;
    }
    return 1;
}

static int xt3_picker_choice_at(const struct xt3_picker_touch *t, float local_y,
                                unsigned int *choice)
{
    const volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    int slot, index;
    unsigned int c;
    if (!t || t->row_height <= 0.0f || local_y < 0.0f) return 0;
    slot = (int)(local_y / t->row_height);
    index = slot - (int)t->lead;
    if (index < 0 || (unsigned int)index >= t->visible) return 0;
    c = state->picker_top + (unsigned int)index;
    if (c >= xt3_choices.count || !xt3_choices.choice[c].allowed) return 0;
    *choice = c;
    return 1;
}

static int xt3_picker_tap(void *context, const struct Focal_Gesture *gesture)
{
    struct xt3_picker_touch *t = context;
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int choice;
    if (!t || state->busy || !state->picker) return 0;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) {
        if (!xt3_picker_choice_at(t, gesture->local_y, &choice)) return 0;
        t->down_choice = choice;
        return 1;
    }
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) {
        float dx = gesture->x - gesture->start_x;
        float dy = gesture->y - gesture->start_y;
        if (dx < 0.0f) dx = -dx;
        if (dy < 0.0f) dy = -dy;
        if (dx > 36.0f || dy > 36.0f) return 1;
        if (!xt3_picker_choice_at(t, gesture->local_y, &choice) || choice != t->down_choice)
            return 1;
        state->choice = choice;
        show_choice();
        choose();
        FM_FocalHost_redraw();
        FM_FocalHost_inputSound();
        return 1;
    }
    return 1;
}

static int xt3_picker_pan(void *context, const struct Focal_Gesture *gesture)
{
    struct xt3_picker_touch *t = context;
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    if (!t || t->row_height <= 0.0f || state->busy || !state->picker || xt3_choices.count <= 1u)
        return 0;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return 1;
    if (gesture->phase == FOCAL_GESTURE_BEGAN) {
        t->pan_last_steps = 0;
        return 1;
    }
    if (gesture->phase == FOCAL_GESTURE_CHANGED) {
        int steps = (int)(-gesture->translation_y / t->row_height);
        while (t->pan_last_steps < steps) { move_choice(1); ++t->pan_last_steps; }
        while (t->pan_last_steps > steps) { move_choice(-1); --t->pan_last_steps; }
        FM_FocalHost_redraw();
        return 1;
    }
    return 1;
}



static int xt3_back_tap(void *context, const struct Focal_Gesture *gesture)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    (void)context;
    if (state->busy) return 0;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return 1;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) {
        if (Focalized_xt3MenuBack()) {
            FM_FocalHost_redraw();
            FM_FocalHost_inputSound();
        } else {
            Focalized_xt3RequestClose();
        }
        return 1;
    }
    return 1;
}

static int xt3_scrim_tap(void *context, const struct Focal_Gesture *gesture)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    (void)context;
    if (state->busy || !state->picker) return 0;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return 1;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) {
        if (Focalized_xt3MenuBack()) {
            FM_FocalHost_redraw();
            FM_FocalHost_inputSound();
        }
        return 1;
    }
    return 1;
}

static void stock_rail(void)
{
    if (Focalized_xt3MenuState.depth) {
        nest_rail();
        return;
    }
    const struct Focal_Theme *theme = Focal_theme();
    const struct xt3_rail_style *style = &xt3_rail_style;
    const volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    int focused = state->rail != 0, has_my = 0;
    unsigned int tab;
    {
        const Clay_ElementId rail_id = FOCAL_ID("xt3-rail");
        xt3_rail_touch.top_offset = (float)theme->title_height;
        xt3_rail_touch.pitch = (float)style->pitch;
        FOCAL_LAYER(rail_id,
            .layout = {.sizing = {CLAY_SIZING_FIXED(theme->list_left), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = theme->rail_gutter,
            .interactive = true,
        ) {
            if (Focal_hasContext())
                (void)Focal_Gesture_attach(rail_id.id, FOCAL_GESTURE_TAP, 0,
                                           xt3_rail_tap, &xt3_rail_touch);
            CLAY(FOCAL_ID("xt3-rail-head"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->title_height)},
                       .padding = {0, 0, 12, 0}},
        }) {
            CLAY(FOCAL_ID("xt3-rail-tag"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(11), CLAY_SIZING_FIXED(36)}},
                .backgroundColor = is_setup_tab(state->tab) ? theme->tab_strip_blue :
                                                              theme->tab_strip_red,
            }) {}
        }
        for (tab = 0; tab < xt3_tab_count; ++tab) FOCAL_KEYED(tab) {
            int selected = tab == state->tab;
            int setup = is_setup_tab(tab);
            unsigned int size = selected ? style->icon_selected_size : style->icon_size;
            if (Focalized_xt3MenuTabKey(tab) == FOCALIZED_XT3_KEY_MY_MENU) has_my = 1;
            rail_tab(style, theme, xt3_tabs[tab].glyph, selected, 0,
                     setup ? FOCAL_ACCENT_BLUE : FOCAL_ACCENT_RED, size);
        }
        if (!has_my)
            rail_tab(style, theme, "", 0, 1, FOCAL_ACCENT_RED, theme->tab_camera_size);
        CLAY(FOCAL_ID("xt3-rail-rest"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_LEFT_TO_RIGHT},
        }) {
            CLAY(FOCAL_ID("xt3-rail-rest-band"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(focused ? style->band_focused : style->band),
                                      CLAY_SIZING_GROW(0)}},
                .backgroundColor = focused ? style->band_rail : style->band_list,
            }) {}
            if (focused)
                CLAY(FOCAL_ID("xt3-rail-rest-line"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(style->line), CLAY_SIZING_GROW(0)}},
                    .backgroundColor = style->line_remainder,
                }) {}
        }
        }
    }
}

/* The persistent scroll thumb of a list taller than its window, drawn with the list: a bar at the
 * right edge of the parent, `visible` of `total` rows long, `top` rows down. Nothing is drawn
 * while the list fits. A static element, like OptionList's persistent indicator. */
static void scroll_thumb(unsigned int total, unsigned int top, unsigned int visible,
                         float row_height, int z_index)
{
    const struct Focal_Theme *theme = Focal_theme();
    float track = row_height * (float)visible, length, offset;
    if (total <= visible || track <= 0) return;
    length = track * (float)visible / (float)total;
    if (length < theme->scrollbar_min_length) length = theme->scrollbar_min_length;
    if (top > total - visible) top = total - visible;
    offset = (track - length) * (float)top / (float)(total - visible);
    CLAY(FOCAL_IDI("xt3-thumb", (unsigned int)z_index), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(theme->scrollbar_width), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .attachPoints = {.parent = CLAY_ATTACH_POINT_RIGHT_TOP,
                                      .element = CLAY_ATTACH_POINT_RIGHT_TOP},
                     .offset = {-(float)theme->scrollbar_inset, 0}, .zIndex = (int16_t)z_index},
    }) {
        CLAY(FOCAL_IDI("xt3-thumb-gap", (unsigned int)z_index), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(offset)}},
        }) {}
        CLAY(FOCAL_IDI("xt3-thumb-bar", (unsigned int)z_index), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(length)}},
            .backgroundColor = theme->scrollbar_color,
            .cornerRadius = CLAY_CORNER_RADIUS(theme->scrollbar_width / 2.0f),
        }) {}
    }
}

/* The stock focused row (measured on the stock menu): a flat rectangle inset XT3_HIGHLIGHT_INSET
 * from the row's top and bottom and running to the screen's right edge, behind dark text; the
 * accent bar stands in the gutter before it, XT3_BAR_LEFT from the list's edge. */
enum {
    XT3_HIGHLIGHT_INSET = 3,
    XT3_HIGHLIGHT_LEFT = 17,
    XT3_BAR_LEFT = 11,
    XT3_BAR_WIDTH = 6,
    XT3_HELD_INSET = 4, /* the bar of the row a list holds is shorter by this at both ends */
    /* The black triangle of a focused row that opens a picker or a group: its left edge from the
     * list's edge, its width, and its height (a column of 1 pixel strips). */
    XT3_ARROW_LEFT = 596,
    XT3_ARROW_WIDTH = 9,
    XT3_ARROW_HEIGHT = 16,
};

/* The right-pointing triangle, strip by strip: stock's black marker. One is drawn at a time, on
 * the focused row. */
static void focus_arrow(const struct Focal_Theme *theme, float band_height, unsigned int left)
{
    static const unsigned char strip[XT3_ARROW_WIDTH] = {16, 14, 12, 11, 9, 7, 5, 3, 1};
    unsigned int i;
    CLAY(FOCAL_ID("xt3-arrow"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_ARROW_WIDTH), CLAY_SIZING_FIXED(XT3_ARROW_HEIGHT)},
                   .layoutDirection = CLAY_LEFT_TO_RIGHT,
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .attachPoints = {.parent = CLAY_ATTACH_POINT_LEFT_TOP,
                                      .element = CLAY_ATTACH_POINT_LEFT_TOP},
                     .offset = {(float)left, (float)(unsigned int)((band_height - XT3_ARROW_HEIGHT) / 2.0f)},
                     .zIndex = 3},
    }) {
        for (i = 0; i < XT3_ARROW_WIDTH; ++i) FOCAL_KEYED(i)
            CLAY(FOCAL_ID("xt3-arrow-strip"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(1), CLAY_SIZING_FIXED(strip[i])}},
                .backgroundColor = theme->text_selected,
            }) {}
    }
}

/* The 1 pixel of page ground and the 2 black pixels that close a stock row (the pitch is the
 * separator, the inset, the band, then these three). */
static void stock_row_close(const struct Focal_Theme *theme)
{
    CLAY(FOCAL_ID("xt3-close-gap"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1)}},
        .backgroundColor = theme->background,
    }) {}
    CLAY(FOCAL_ID("xt3-close-black"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(2)}},
        .backgroundColor = (Clay_Color){0, 0, 0, 255},
    }) {}
}

/* A row slot past the page's last row: stock keeps drawing its separator and ground. */
static void stock_empty_row(const struct Focal_Theme *theme, float row_height)
{
    CLAY(FOCAL_ID("xt3-empty-cell"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(row_height)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .backgroundColor = theme->background,
    }) {
        CLAY(FOCAL_ID("xt3-empty-separator"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->row_gap)}},
            .backgroundColor = theme->separator,
        }) {}
        CLAY(FOCAL_ID("xt3-empty-ground"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                  CLAY_SIZING_FIXED(row_height - theme->row_gap - 3.0f)}},
        }) {}
        stock_row_close(theme);
    }
}

static void stock_rows(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    const volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int i;
    Clay_Dimensions viewport = Clay_GetLayoutDimensions();
    float row_height = Focal_Row_height(theme, viewport.height);
    float band_height = row_height - 2.0f * XT3_HIGHLIGHT_INSET;
    unsigned char accent = is_setup_tab(state->tab) ? FOCAL_ACCENT_BLUE :
                                                              FOCAL_ACCENT_RED;
    unsigned int nest = state->depth ? XT3_NEST_SHIFT : 0;
    {
        const Clay_ElementId rows_id = FOCAL_ID("xt3-rows");
        xt3_rows_touch.row_height = row_height;
        FOCAL_LAYER(rows_id,
            .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                  CLAY_SIZING_FIXED(row_height * XT3_STOCK_ROWS_PER_PAGE)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .clip = {.vertical = true},
            .interactive = true,
        ) {
            if (Focal_hasContext()) {
                (void)Focal_Gesture_attach(rows_id.id, FOCAL_GESTURE_TAP, 0,
                                           xt3_rows_tap, &xt3_rows_touch);
                (void)Focal_Gesture_attach(rows_id.id, FOCAL_GESTURE_PAN, 0,
                                           xt3_rows_pan, &xt3_rows_touch);
            }
        for (i = 0; i < state->window_count; ++i) FOCAL_KEYED(i) {
            int focused = state->top + i == state->row;
            int bright = focused && !state->rail;
            /* The row: its separator, then the band that holds the row's text. */
            FOCAL_LAYER(FOCAL_ID("xt3-cell"),
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(row_height)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM},
                .backgroundColor = theme->background,
            ) {
                CLAY(FOCAL_ID("xt3-separator"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->row_gap)}},
                    .backgroundColor = theme->separator,
                }) {}
                CLAY(FOCAL_ID("xt3-inset"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                          CLAY_SIZING_FIXED(XT3_HIGHLIGHT_INSET - theme->row_gap)}},
                }) {}
                CLAY(FOCAL_ID("xt3-band"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(band_height)},
                               .padding = {nest, 0, 0, 0}},
                    .backgroundColor = bright ? theme->row_selected : focused ?
                        theme->row_selected_unfocused : theme->background,
                }) {
                    /* The band starts at the list's edge so the row's text keeps its place; the
                     * gutter before the highlight is painted over it, the accent bar in it. The row a
                     * list holds has stock's shorter gray bar there while the cursor is on another row
                     * (measured on the stock X-S10 list of slot counts). */
                    if (bright || xt3_row_held[i]) {
                        const uint16_t inset = bright ? 0 : XT3_HELD_INSET;
                        CLAY(FOCAL_ID("xt3-gutter"), {
                            .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_HIGHLIGHT_LEFT + nest),
                                                  CLAY_SIZING_FIXED(band_height)},
                                       .padding = {0, 0, inset, inset},
                                       .layoutDirection = CLAY_LEFT_TO_RIGHT},
                            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = 2},
                            .backgroundColor = theme->background,
                        }) {
                            CLAY(FOCAL_ID("xt3-gutter-gap"), {
                                .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_BAR_LEFT + nest),
                                                      CLAY_SIZING_GROW(0)}},
                            }) {}
                            CLAY(FOCAL_ID("xt3-stripe"), {
                                .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_BAR_WIDTH),
                                                      CLAY_SIZING_GROW(0)}},
                                .backgroundColor = bright ? Focal_Theme_accent(theme, accent) :
                                                            (Clay_Color){90, 90, 90, 255},
                            }) {}
                        }
                        if (bright && xt3_row_opens[i]) focus_arrow(theme, band_height, nest ? XT3_NEST_ARROW_LEFT : XT3_ARROW_LEFT);
                    }
                    FOCAL_LIST_ITEM(.row = &xt3_rows[i], .clip_label = 1, .no_separator = 1,
                                    .ink = bright ? theme->text_selected : (Clay_Color){0});
                }
                stock_row_close(theme);
            }
        }
        for (i = state->window_count; i < XT3_STOCK_ROWS_PER_PAGE; ++i) FOCAL_KEYED(i)
            stock_empty_row(theme, row_height);
        scroll_thumb(state->rows, state->top, XT3_STOCK_ROWS_PER_PAGE, row_height, 3);
        }
    }
}

/* The title band as stock draws it: the tab's icon glyph in its title color, the title in wide
 * capitals, and at the right the page's number over a smaller "/ pages". */
enum { XT3_TITLE_LEFT = 13, XT3_TITLE_ICON_GAP = 5, XT3_TITLE_COUNTER_RIGHT = 60,
       XT3_TITLE_TRACKING = 3, XT3_TITLE_LONG = 18, XT3_TITLE_LONG_PERCENT = 77 };

static void stock_title(const struct Focal_Theme *theme, const struct Focal_TitleBarProps *props,
                        const char *glyph)
{
    const struct Focal_Text *title = &props->title;
    const unsigned int page = props->page + 1u, pages = props->pages;
    Clay_String name = Focal_modelString(title);
    name = Focal_text(name.chars, (unsigned int)name.length);
    CLAY(FOCAL_ID("xt3-title"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->title_height)},
                   .padding = {glyph ? XT3_TITLE_LEFT : XT3_NEST_TITLE_LEFT, XT3_TITLE_COUNTER_RIGHT, 0, 0},
                   .childGap = XT3_TITLE_ICON_GAP,
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = theme->title_background,
    }) {
        if (glyph && glyph[0])
            CLAY_TEXT(Focal_text(glyph, 3), CLAY_TEXT_CONFIG({
                .fontSize = theme->tab_camera_size, .textColor = theme->title_text,
                .wrapMode = CLAY_TEXT_WRAP_NONE}));
        /* A long title is drawn condensed, as stock narrows it to fit its band. */
        if (name.length)
            CLAY_TEXT(name, CLAY_TEXT_CONFIG({
                .fontSize = theme->title_text_size, .textColor = theme->title_text,
                .fontId = name.length >= XT3_TITLE_LONG ?
                    (uint16_t)X70_FONT_CONDENSED(0, X70_FONT_CONDENSE_PERCENT(XT3_TITLE_LONG_PERCENT)) : 0,
                .letterSpacing = XT3_TITLE_TRACKING, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        CLAY(FOCAL_ID("xt3-title-spacer"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}},
        }) {}
        if (pages > 1) {
            char *digit = Focal_layoutText(8), *total = Focal_layoutText(8);
            if (digit && total) {
                unsigned int length = 0;
                digit[0] = (char)('0' + page % 10u);
                digit[1] = 0;
                total[length++] = '/';
                total[length++] = (char)('0' + pages % 10u);
                total[length] = 0;
                CLAY(FOCAL_ID("xt3-counter"), {
                    .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)},
                               .padding = {0, 0, 0, 1},
                               .childGap = theme->title_counter_gap,
                               .childAlignment = {.y = CLAY_ALIGN_Y_BOTTOM}},
                }) {
                    /* The page number is bold, as stock draws it (font weight 1). */
                    CLAY_TEXT(((Clay_String){.length = 1, .chars = digit}), CLAY_TEXT_CONFIG({
                        .fontSize = theme->title_page_size, .textColor = theme->title_text,
                        .fontId = 1,
                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
                    CLAY_TEXT(((Clay_String){.length = (int32_t)length, .chars = total}),
                              CLAY_TEXT_CONFIG({
                        .fontSize = theme->title_total_size, .textColor = theme->title_text,
                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            }
        }
    }
}

/* The guide band below the list, "BACK EXIT" as stock words it: the BACK button's glyph (U+F000,
 * the plate the X70's cancel guide uses) and EXIT, at the right. */
/* The guide's gray, a little darker than the title's. */
static const Clay_Color XT3_GUIDE_INK = {140, 140, 140, 255};
enum { XT3_FOOTER_RIGHT = 67, XT3_FOOTER_TRACKING = 5, XT3_FOOTER_EXIT_SIZE = 25 };

static void stock_footer(const struct Focal_Theme *theme)
{
    const Clay_ElementId footer_id = FOCAL_ID("xt3-footer");
    FOCAL_LAYER(footer_id,
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .padding = {0, XT3_FOOTER_RIGHT, 0, 0},
                   .childGap = theme->value_gap,
                   .childAlignment = {.x = CLAY_ALIGN_X_RIGHT, .y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = theme->title_background,
        .interactive = true,
    ) {
        if (Focal_hasContext())
            (void)Focal_Gesture_attach(footer_id.id, FOCAL_GESTURE_TAP, 0, xt3_back_tap, 0);
        CLAY_TEXT(Focal_text("\xef\x80\x80", 3), CLAY_TEXT_CONFIG({
            .fontSize = theme->guide_height, .textColor = XT3_GUIDE_INK,
            .wrapMode = CLAY_TEXT_WRAP_NONE}));
        CLAY_TEXT(Focal_text("EXIT", 4), CLAY_TEXT_CONFIG({
            .fontSize = XT3_FOOTER_EXIT_SIZE, .textColor = XT3_GUIDE_INK,
            .letterSpacing = XT3_FOOTER_TRACKING, .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

/* The value picker as the stock X-T3 draws it (measured on the stock menu): a panel at a fixed place
 * over the dimmed page, a left-pointing triangle at the screen's middle, 8 slots at a 48 pixel pitch
 * each starting with a black and a gray separator, the choices centered in the slots when there are
 * fewer than 8. The focused choice has the flat gray highlight and the accent bar; the value in use
 * has a short gray bar in the same column. Coordinates are from the panel's left and top. */
enum {
    XT3_POPUP_LEFT = 264, XT3_POPUP_TOP = 27, XT3_POPUP_WIDTH = 456, XT3_POPUP_HEIGHT = 400,
    XT3_POPUP_FRAME = 21,           /* the black frame at the left: x264..284 */
    XT3_POPUP_BODY = XT3_POPUP_WIDTH - XT3_POPUP_FRAME,
    XT3_POPUP_SLOTS_TOP = 6,        /* below the 1 pixel top line: the first separator is at y34 */
    XT3_POPUP_PITCH = 48,
    XT3_POPUP_BLACK = 2, XT3_POPUP_GAP = 2, XT3_POPUP_BAND = 42,
    XT3_POPUP_BAR_LEFT = 19,        /* x304, from the body's left (x285) */
    XT3_POPUP_BAR_WIDTH = 7,
    XT3_POPUP_HIGHLIGHT_LEFT = 26,  /* x311 */
    XT3_POPUP_TEXT_LEFT = 42,       /* x327 */
    XT3_POPUP_BADGE_RIGHT = 32,     /* the badge's ink ends at x688, the band at x720 */
    XT3_POPUP_STORED_TOP = 4, XT3_POPUP_STORED_HEIGHT = 34,
    XT3_POPUP_TRIANGLE_TOP = 196, XT3_POPUP_TRIANGLE_LEFT = 24, XT3_POPUP_TRIANGLE_WIDTH = 7,
    XT3_POPUP_Z = 8,
};
enum { XT3_SIZE_INFO_LEFT = 14, XT3_SIZE_INFO_TEXT = 30 };
static const Clay_Color XT3_SIZE_INFO_BAND = {140, 140, 140, 255};
static const Clay_Color XT3_POPUP_HIGHLIGHT = {163, 163, 163, 255};
static const Clay_Color XT3_POPUP_STORED = {90, 90, 90, 255};
static const Clay_Color XT3_POPUP_TOP_LINE = {100, 100, 100, 255};
static const Clay_Color XT3_POPUP_TEXT = {160, 160, 160, 255};
static const Clay_Color XT3_POPUP_SCRIM = {0, 0, 0, 120};

/* The panel's left-pointing triangle: four strips from its tip, each as wide as the stock
 * triangle's steps (7 pixels) allow. */
static void popup_triangle(const struct Focal_Theme *theme)
{
    static const unsigned char width[4] = {2, 2, 2, 1}, height[4] = {3, 7, 11, 13};
    unsigned int i;
    CLAY(FOCAL_ID("xt3-popup-pointer"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_POPUP_TRIANGLE_WIDTH), CLAY_SIZING_FIXED(13)},
                   .layoutDirection = CLAY_LEFT_TO_RIGHT,
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .attachPoints = {.parent = CLAY_ATTACH_POINT_LEFT_TOP,
                                      .element = CLAY_ATTACH_POINT_LEFT_TOP},
                     .offset = {XT3_POPUP_TRIANGLE_LEFT, XT3_POPUP_TRIANGLE_TOP},
                     .zIndex = XT3_POPUP_Z + 2},
    }) {
        for (i = 0; i < 4; ++i) FOCAL_KEYED(i)
            CLAY(FOCAL_ID("xt3-popup-pointer-strip"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(width[i]), CLAY_SIZING_FIXED(height[i])}},
                .backgroundColor = theme->text,
            }) {}
    }
}

/* One slot: its separators (the top 2 pixels a black border, then a gray line), then the band that
 * holds the choice, drawn with as few elements as possible (the runtime lays out a bounded number
 * with the menu page underneath). `row` is null for an empty slot. */
static void popup_slot(const struct Focal_Theme *theme, const struct Focal_Row *row, int focused,
                       int stored, unsigned char accent)
{
    CLAY(FOCAL_ID("xt3-slot"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_POPUP_BODY), CLAY_SIZING_FIXED(XT3_POPUP_PITCH)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM,
                   .padding = {0, 0, 0, 0}, .childGap = 0},
        .backgroundColor = theme->background,
        .border = {.color = {0, 0, 0, 255}, .width = {.top = XT3_POPUP_BLACK}},
    }) {
        CLAY(FOCAL_ID("xt3-slot-separator"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(XT3_POPUP_BLACK + theme->row_gap)}},
            .backgroundColor = theme->separator,
        }) {}
        if (row) CLAY(FOCAL_ID("xt3-slot-band"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_POPUP_BODY - XT3_POPUP_HIGHLIGHT_LEFT),
                                  CLAY_SIZING_FIXED(XT3_POPUP_BAND)},
                       .padding = {XT3_POPUP_TEXT_LEFT - XT3_POPUP_HIGHLIGHT_LEFT, 0, 0, 0},
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                         .attachPoints = {.parent = CLAY_ATTACH_POINT_LEFT_TOP,
                                          .element = CLAY_ATTACH_POINT_LEFT_TOP},
                         .offset = {XT3_POPUP_HIGHLIGHT_LEFT, XT3_POPUP_BLACK + XT3_POPUP_GAP + 1},
                         .zIndex = XT3_POPUP_Z + 1},
            .backgroundColor = focused ? XT3_POPUP_HIGHLIGHT : theme->background,
            .clip = {.horizontal = true},
        }) {
            Clay_String label = Focal_modelString(&row->label);
            CLAY_TEXT(Focal_text(label.chars, (unsigned int)label.length), CLAY_TEXT_CONFIG({
                .fontSize = theme->text_size,
                .textColor = row->disabled ? theme->text_disabled :
                             focused ? theme->text_selected : XT3_POPUP_TEXT,
                .fontId = (uint16_t)X70_FONT_FIT,
                .letterSpacing = (uint16_t)theme->row_letter_spacing,
                .wrapMode = CLAY_TEXT_WRAP_NONE}));
            if (row->value.utf8[0]) {
                Clay_String badge = Focal_modelString(&row->value);
                CLAY(FOCAL_ID("xt3-slot-badge"), {
                    .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(XT3_POPUP_BAND)},
                               .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                                 .attachPoints = {.parent = CLAY_ATTACH_POINT_RIGHT_TOP,
                                                  .element = CLAY_ATTACH_POINT_RIGHT_TOP},
                                 .offset = {-XT3_POPUP_BADGE_RIGHT, 0}, .zIndex = XT3_POPUP_Z + 2},
                }) {
                    CLAY_TEXT(Focal_text(badge.chars, (unsigned int)badge.length), CLAY_TEXT_CONFIG({
                        .fontSize = theme->text_size, .textColor = focused ? theme->text_selected :
                                                                      XT3_POPUP_TEXT,
                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            }
        }
        if (row && (focused || stored)) {
            /* The bar in the column before the highlight: the accent's full height when focused,
             * stock's shorter gray one for the value in use. */
            CLAY(FOCAL_ID("xt3-slot-bar"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_POPUP_BAR_WIDTH),
                                      CLAY_SIZING_FIXED(focused ? XT3_POPUP_BAND : XT3_POPUP_STORED_HEIGHT)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                             .attachPoints = {.parent = CLAY_ATTACH_POINT_LEFT_TOP,
                                              .element = CLAY_ATTACH_POINT_LEFT_TOP},
                             .offset = {XT3_POPUP_BAR_LEFT,
                                        XT3_POPUP_BLACK + XT3_POPUP_GAP + 1 +
                                        (focused ? 0 : XT3_POPUP_STORED_TOP)},
                             .zIndex = XT3_POPUP_Z + 2},
                .backgroundColor = focused ? Focal_Theme_accent(theme, accent) : XT3_POPUP_STORED,
            }) {}
        }
    }
}

/* The dimmed page's scrim and the picker's panel, both floating over the menu page. */
/* The H.265(HEVC)/H.264 picker as the stock X-T3 draws it (measured on the stock menu): the whole
 * screen under a title line, five 48 pixel slots from y 60 with the choices centered in them, the
 * focused one on the flat gray highlight with the accent bar, and below them the description panel
 * (gray, from y 300 to 440) holding the focused choice's lines. */
enum {
    XT3_INFO_TITLE_HEIGHT = 60, XT3_INFO_TITLE_LEFT = 102, XT3_INFO_PANEL_HEIGHT = 140,
    XT3_INFO_BAR_LEFT = 93, XT3_INFO_TEXT_LEFT = 117, XT3_INFO_PANEL_TEXT_LEFT = 125,
    XT3_INFO_TITLE_TRACKING = 8, XT3_INFO_LINE = 36, XT3_INFO_TEXT_SIZE = 28, XT3_INFO_Z = 8,
};
static const Clay_Color XT3_INFO_PANEL = {64, 64, 64, 255};
static const Clay_Color XT3_INFO_INK = {200, 200, 200, 255};

static void stock_info_picker(const struct Focal_Theme *theme)
{
    const volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    Clay_Dimensions viewport = Clay_GetLayoutDimensions();
    const unsigned int rows = xt3_picker_page.row_count;
    const unsigned int lead = rows < XT3_INFO_SLOTS ? (XT3_INFO_SLOTS - rows) / 2u : 0;
    Clay_String title = Focal_modelString(&xt3_film_title);
    unsigned int slot, length = 0, shown;
    title = Focal_text(title.chars, (unsigned int)title.length);
    while (length < XT3_FILM_DESCRIPTION_BYTES && xt3_film_description[length]) ++length;
    CLAY(FOCAL_ID("xt3-info"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(viewport.width), CLAY_SIZING_FIXED(viewport.height)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = XT3_INFO_Z},
        .backgroundColor = theme->background,
    }) {
        CLAY(FOCAL_ID("xt3-info-title"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(XT3_INFO_TITLE_HEIGHT)},
                       .padding = {XT3_INFO_TITLE_LEFT, 0, 0, 0},
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = theme->title_background,
        }) {
            if (title.length)
                CLAY_TEXT(title, CLAY_TEXT_CONFIG({
                    .fontSize = theme->title_text_size, .textColor = XT3_INFO_INK,
                    .letterSpacing = XT3_INFO_TITLE_TRACKING, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
        for (slot = 0; slot < XT3_INFO_SLOTS; ++slot) FOCAL_KEYED(slot) {
            int index = (int)slot - (int)lead;
            int valid = index >= 0 && (unsigned int)index < rows;
            int focused = valid && state->choice - state->picker_top == (unsigned int)index;
            Clay_String label;
            CLAY(FOCAL_ID("xt3-info-slot"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(XT3_POPUP_PITCH)},
                           .padding = {XT3_INFO_TEXT_LEFT, 0, 0, 0},
                           .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                .backgroundColor = focused ? theme->row_selected : theme->background,
                .border = {.color = theme->separator, .width = {.top = 1}},
            }) {
                if (valid) {
                    label = Focal_modelString(&xt3_picker_page.rows[index].label);
                    label = Focal_text(label.chars, (unsigned int)label.length);
                    CLAY_TEXT(label, CLAY_TEXT_CONFIG({
                        .fontSize = theme->text_size, .fontId = (uint16_t)X70_FONT_FIT,
                        .textColor = focused ? theme->text_selected : theme->text,
                        .letterSpacing = (uint16_t)theme->row_letter_spacing,
                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
                if (focused)
                    CLAY(FOCAL_ID("xt3-info-bar"), {
                        .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_POPUP_BAR_WIDTH), CLAY_SIZING_FIXED(XT3_POPUP_PITCH)}},
                        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                                     .attachPoints = {.parent = CLAY_ATTACH_POINT_LEFT_TOP,
                                                      .element = CLAY_ATTACH_POINT_LEFT_TOP},
                                     .offset = {XT3_INFO_BAR_LEFT, 0}, .zIndex = XT3_INFO_Z + 1},
                        .backgroundColor = Focal_Theme_accent(theme, FOCAL_ACCENT_RED),
                    }) {}
            }
        }
        CLAY(FOCAL_ID("xt3-info-panel"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(XT3_INFO_PANEL_HEIGHT)},
                       .padding = {XT3_INFO_PANEL_TEXT_LEFT, 0, 20, 0},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = XT3_INFO_PANEL,
            .clip = {.horizontal = true}, /* a line wider than the panel is condensed to fit, as stock's */
        }) {
            const char *at = xt3_film_description, *end = at + length;
            for (shown = 0; shown < XT3_FILM_DESCRIPTION_LINES && at < end; ++shown) FOCAL_KEYED(shown) {
                const char *stop = at;
                Clay_String line;
                while (stop < end && *stop != '\n') ++stop;
                line = Focal_text(at, (unsigned int)(stop - at));
                if (line.length)
                    CLAY_TEXT(line, CLAY_TEXT_CONFIG({
                        .fontSize = XT3_INFO_TEXT_SIZE, .textColor = XT3_INFO_INK,
                        .fontId = (uint16_t)X70_FONT_FIT,
                        .lineHeight = XT3_INFO_LINE, .letterSpacing = (uint16_t)theme->row_letter_spacing,
                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
                at = stop < end ? stop + 1 : end;
            }
        }
    }
}

static void stock_picker(const struct Focal_Theme *theme)
{
    if (xt3_info) {
        stock_info_picker(theme);
        return;
    }
    const volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    Clay_Dimensions viewport = Clay_GetLayoutDimensions();
    const unsigned int rows = xt3_picker_page.row_count;
    const unsigned int lead = rows < XT3_STOCK_ROWS_PER_PAGE ? (XT3_STOCK_ROWS_PER_PAGE - rows) / 2u : 0;
    const unsigned char accent = is_setup_tab(state->tab) ? FOCAL_ACCENT_BLUE : FOCAL_ACCENT_RED;
    unsigned int slot;
    {
        const Clay_ElementId scrim_id = FOCAL_ID("xt3-popup-scrim");
        FOCAL_LAYER(scrim_id,
            .layout = {.sizing = {CLAY_SIZING_FIXED(viewport.width), CLAY_SIZING_FIXED(viewport.height)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = XT3_POPUP_Z - 1},
            .backgroundColor = XT3_POPUP_SCRIM,
            .interactive = true,
        ) {
            if (Focal_hasContext())
                (void)Focal_Gesture_attach(scrim_id.id, FOCAL_GESTURE_TAP, 0, xt3_scrim_tap, 0);
        }
    }
    CLAY(FOCAL_ID("xt3-popup"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_POPUP_WIDTH), CLAY_SIZING_FIXED(XT3_POPUP_HEIGHT)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT,
                     .attachPoints = {.parent = CLAY_ATTACH_POINT_LEFT_TOP,
                                      .element = CLAY_ATTACH_POINT_LEFT_TOP},
                     .offset = {XT3_POPUP_LEFT, XT3_POPUP_TOP}, .zIndex = XT3_POPUP_Z},
        .backgroundColor = theme->background,
    }) {
        CLAY(FOCAL_ID("xt3-popup-line"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1)}},
            .backgroundColor = XT3_POPUP_TOP_LINE,
        }) {}
        CLAY(FOCAL_ID("xt3-popup-main"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_LEFT_TO_RIGHT},
        }) {
            CLAY(FOCAL_ID("xt3-popup-frame"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_POPUP_FRAME), CLAY_SIZING_GROW(0)}},
                .backgroundColor = {0, 0, 0, 255},
                .border = {.color = {55, 55, 55, 255}, .width = {.right = 5}},
            }) {}
            CLAY(FOCAL_ID("xt3-popup-body"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_POPUP_BODY), CLAY_SIZING_GROW(0)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM,
                           .padding = {0, 0, XT3_POPUP_SLOTS_TOP, 0}},
            }) {
                {
                    const Clay_ElementId slots_id = FOCAL_ID("xt3-popup-slots");
                    xt3_picker_touch.row_height = (float)XT3_POPUP_PITCH;
                    xt3_picker_touch.lead = lead;
                    xt3_picker_touch.visible = rows;
                    /* A plain interactive element, not a sublayer: a sublayer inside the floating popup
                     * drew nothing on the X-T3 (blank option lists). Its HIT item still takes the taps. */
                    CLAY(slots_id, {
                        .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                              CLAY_SIZING_FIXED(XT3_POPUP_PITCH * XT3_STOCK_ROWS_PER_PAGE)},
                                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
                        .interactive = true,
                    }) {
                        if (Focal_hasContext()) {
                            (void)Focal_Gesture_attach(slots_id.id, FOCAL_GESTURE_TAP, 0,
                                                       xt3_picker_tap, &xt3_picker_touch);
                            (void)Focal_Gesture_attach(slots_id.id, FOCAL_GESTURE_PAN, 0,
                                                       xt3_picker_pan, &xt3_picker_touch);
                        }
                    for (slot = 0; slot < XT3_STOCK_ROWS_PER_PAGE; ++slot) FOCAL_KEYED(slot) {
                        int index = (int)slot - (int)lead;
                        int valid = index >= 0 && (unsigned int)index < rows;
                        popup_slot(theme, valid ? &xt3_picker_page.rows[index] : 0,
                                   valid && state->choice - state->picker_top == (unsigned int)index,
                                   valid && (int)xt3_applied.applied - (int)state->picker_top == index,
                                   accent);
                    }
                    scroll_thumb(state->choices, state->picker_top, XT3_STOCK_ROWS_PER_PAGE,
                                 XT3_POPUP_PITCH, XT3_POPUP_Z + 2);
                    }
                }
                /* The separator that closes the last slot. */
                CLAY(FOCAL_ID("xt3-popup-end"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                          CLAY_SIZING_FIXED(XT3_POPUP_BLACK + theme->row_gap)}},
                    .backgroundColor = theme->separator,
                    .border = {.color = {0, 0, 0, 255}, .width = {.top = XT3_POPUP_BLACK}},
                }) {}
            }
        }
        popup_triangle(theme);
    }
    if (xt3_size && xt3_size_info[0]) {
        Clay_String info = Focal_text(xt3_size_info, (unsigned int)strlen(xt3_size_info));
        CLAY(FOCAL_ID("xt3-size-info"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(viewport.width), CLAY_SIZING_FIXED(theme->guide_height)},
                       .padding = {XT3_SIZE_INFO_LEFT, 0, 0, 0},
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .floating = {.attachTo = CLAY_ATTACH_TO_ROOT,
                         .attachPoints = {.parent = CLAY_ATTACH_POINT_LEFT_TOP,
                                          .element = CLAY_ATTACH_POINT_LEFT_TOP},
                         .offset = {0, viewport.height - theme->guide_height}, .zIndex = XT3_POPUP_Z + 3},
            .backgroundColor = XT3_SIZE_INFO_BAND,
        }) {
            CLAY_TEXT(info, CLAY_TEXT_CONFIG({
                .fontSize = XT3_SIZE_INFO_TEXT, .textColor = {0, 0, 0, 255},
                .letterSpacing = (uint16_t)theme->row_letter_spacing, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
    }
}

/* The FILM SIMULATION picker as the stock X-T3 draws it (measured on the stock menu): the menu is
 * gone and the live view shows through. A dark plate at the top left names the setting, a black
 * strip at the right holds the films' icon tiles 50 pixels apart with the focused one always at
 * y 240 (white, a red tick at its left) while the strip scrolls past it, and left of it a caption:
 * the focused film's name in a white band over its description on light gray. A white triangle
 * points left at x 37. */
enum {
    XT3_FILM_TITLE_LEFT = 101, XT3_FILM_TITLE_TOP = 10, XT3_FILM_TITLE_WIDTH = 394,
    XT3_FILM_TITLE_HEIGHT = 40, XT3_FILM_TITLE_PAD = 15, XT3_FILM_TITLE_SIZE = 30, XT3_FILM_TITLE_TRACKING = 8,
    XT3_FILM_STRIP_LEFT = 518, XT3_FILM_STRIP_WIDTH = 67, XT3_FILM_CENTER = 240, XT3_FILM_PITCH = 50,
    XT3_FILM_TILE_LEFT = 11, XT3_FILM_TILE_WIDTH = 56, XT3_FILM_TILE_HEIGHT = 44,
    XT3_FILM_TICK_WIDTH = 10, XT3_FILM_TICK_HEIGHT = 2, XT3_FILM_RED_WIDTH = 11, XT3_FILM_RED_HEIGHT = 6,
    XT3_FILM_CAPTION_LEFT = 214, XT3_FILM_CAPTION_TOP = 218, XT3_FILM_CAPTION_WIDTH = 304,
    XT3_FILM_NAME_HEIGHT = 44, XT3_FILM_NAME_PAD = 19, XT3_FILM_NAME_SIZE = 32,
    XT3_FILM_DESCRIPTION_HEIGHT = 110, XT3_FILM_DESCRIPTION_PAD = 12, XT3_FILM_DESCRIPTION_TOP = 10,
    XT3_FILM_DESCRIPTION_WIDTH = 290, XT3_FILM_DESCRIPTION_SIZE = 26, XT3_FILM_DESCRIPTION_LINE = 30,
    XT3_FILM_TRIANGLE_LEFT = 37, XT3_FILM_TRIANGLE_TOP = 234,
    XT3_FILM_Z = 4,
};
static const Clay_Color XT3_FILM_PLATE = {0, 0, 0, 77};
static const Clay_Color XT3_FILM_TICK = {140, 140, 140, 255};
static const Clay_Color XT3_FILM_TILE = {67, 67, 67, 255};
static const Clay_Color XT3_FILM_NAME_BAND = {242, 242, 242, 255};
static const Clay_Color XT3_FILM_DESCRIPTION_BAND = {205, 205, 205, 255};

#define XT3_FILM_FLOAT(x, y, z) \
    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, \
                 .attachPoints = {.parent = CLAY_ATTACH_POINT_LEFT_TOP, \
                                  .element = CLAY_ATTACH_POINT_LEFT_TOP}, \
                 .offset = {(x), (y)}, .zIndex = (int16_t)(z)}

/* One cell of the strip: its tick, and its tile with the film's mark. */
static void film_cell(unsigned int slot, int focused)
{
    /* The cells fill the strip from its top, so a cell's center is its place in the strip. */
    const int center = (int)slot * XT3_FILM_PITCH + XT3_FILM_PITCH / 2;
    Clay_String mark = Focal_modelString(&xt3_film_cell[slot]);
    mark = Focal_text(mark.chars, (unsigned int)mark.length);
    CLAY(FOCAL_ID("xt3-film-tick"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(focused ? XT3_FILM_RED_WIDTH : XT3_FILM_TICK_WIDTH),
                              CLAY_SIZING_FIXED(focused ? XT3_FILM_RED_HEIGHT : XT3_FILM_TICK_HEIGHT)}},
        XT3_FILM_FLOAT(0, center - (focused ? XT3_FILM_RED_HEIGHT / 2 : XT3_FILM_TICK_HEIGHT), XT3_FILM_Z + 1),
        .backgroundColor = focused ? Focal_Theme_accent(Focal_theme(), FOCAL_ACCENT_RED) : XT3_FILM_TICK,
    }) {}
    CLAY(FOCAL_ID("xt3-film-tile"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_FILM_TILE_WIDTH), CLAY_SIZING_FIXED(XT3_FILM_TILE_HEIGHT)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        XT3_FILM_FLOAT(XT3_FILM_TILE_LEFT, center - XT3_FILM_TILE_HEIGHT / 2, XT3_FILM_Z + 1),
        .backgroundColor = focused ? (Clay_Color){255, 255, 255, 255} : XT3_FILM_TILE,
        .clip = {.horizontal = true},
    }) {
        /* An icon glyph is drawn at its own size in the text color (dark on the focused tile's
         * white, white on the others, as stock inverts its icons); a caption fits the tile. */
        if (mark.length)
            CLAY_TEXT(mark, CLAY_TEXT_CONFIG({
                .fontSize = xt3_film_cell_icon[slot] ? FOCALIZED_XT3_ICON_PICKER_HEIGHT : 22,
                .fontId = xt3_film_cell_icon[slot] ? 0 : (uint16_t)X70_FONT_FIT,
                .textColor = focused ? (Clay_Color){0, 0, 0, 255} : (Clay_Color){255, 255, 255, 255},
                .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}


static int xt3_film_strip_tap(void *context, const struct Focal_Gesture *gesture)
{
    volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    unsigned int slot, choice;
    (void)context;
    if (state->busy || !state->picker || !xt3_film_cells || gesture->local_y < 0.0f) return 0;
    slot = (unsigned int)(gesture->local_y / (float)XT3_FILM_PITCH);
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) {
        if (slot >= xt3_film_cells) return 0;
        xt3_picker_touch.down_choice = xt3_film_first + slot;
        return 1;
    }
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) {
        if (slot >= xt3_film_cells) return 1;
        choice = xt3_film_first + slot;
        if (choice != xt3_picker_touch.down_choice || choice >= xt3_choices.count) return 1;
        if (choice == state->choice) {
            choose();
        } else {
            state->choice = choice;
            show_choice();
            apply_live();
        }
        FM_FocalHost_redraw();
        FM_FocalHost_inputSound();
        return 1;
    }
    return 1;
}

static void film_picker(const struct Focal_Theme *theme)
{
    const volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    const unsigned int above = state->choice - xt3_film_first;
    const unsigned int below = xt3_film_first + xt3_film_cells - 1u - state->choice;
    Clay_String title = Focal_modelString(&xt3_film_title);
    Clay_String name = Focal_modelString(&xt3_film_name);
    unsigned int slot, length = 0;
    static const unsigned char width[4] = {2, 2, 2, 1}, height[4] = {3, 7, 11, 13};
    title = Focal_text(title.chars, (unsigned int)title.length);
    name = Focal_text(name.chars, (unsigned int)name.length);
    while (length < XT3_FILM_DESCRIPTION_BYTES && xt3_film_description[length]) ++length;
    CLAY(FOCAL_ID("xt3-film"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
    }) {
        CLAY(FOCAL_ID("xt3-film-title"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_FILM_TITLE_WIDTH), CLAY_SIZING_FIXED(XT3_FILM_TITLE_HEIGHT)},
                       .padding = {XT3_FILM_TITLE_PAD, 0, 0, 0},
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            XT3_FILM_FLOAT(XT3_FILM_TITLE_LEFT, XT3_FILM_TITLE_TOP, XT3_FILM_Z),
            .backgroundColor = XT3_FILM_PLATE,
        }) {
            if (title.length)
                CLAY_TEXT(title, CLAY_TEXT_CONFIG({
                    .fontSize = XT3_FILM_TITLE_SIZE, .textColor = {255, 255, 255, 255},
                    .letterSpacing = XT3_FILM_TITLE_TRACKING, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
        /* The strip: black from the first cell's top to the last cell's bottom. */
        {
            const Clay_ElementId strip_id = FOCAL_ID("xt3-film-strip");
            FOCAL_LAYER(strip_id,
                .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_FILM_STRIP_WIDTH),
                                      CLAY_SIZING_FIXED((above + below + 1u) * XT3_FILM_PITCH)}},
                XT3_FILM_FLOAT(XT3_FILM_STRIP_LEFT, XT3_FILM_CENTER - XT3_FILM_PITCH / 2 - (int)above * XT3_FILM_PITCH,
                               XT3_FILM_Z),
                .backgroundColor = {0, 0, 0, 255},
                .interactive = true,
            ) {
                if (Focal_hasContext())
                    (void)Focal_Gesture_attach(strip_id.id, FOCAL_GESTURE_TAP, 0,
                                               xt3_film_strip_tap, 0);
                for (slot = 0; slot < xt3_film_cells; ++slot) FOCAL_KEYED(slot)
                    film_cell(slot, xt3_film_first + slot == state->choice);
            }
        }
        CLAY(FOCAL_ID("xt3-film-caption"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_FILM_CAPTION_WIDTH),
                                  CLAY_SIZING_FIXED(XT3_FILM_NAME_HEIGHT + XT3_FILM_DESCRIPTION_HEIGHT)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            XT3_FILM_FLOAT(XT3_FILM_CAPTION_LEFT, XT3_FILM_CAPTION_TOP, XT3_FILM_Z),
            .backgroundColor = XT3_FILM_DESCRIPTION_BAND,
        }) {
            CLAY(FOCAL_ID("xt3-film-name"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(XT3_FILM_NAME_HEIGHT)},
                           .padding = {XT3_FILM_NAME_PAD, 0, 0, 0},
                           .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                .backgroundColor = XT3_FILM_NAME_BAND,
                .clip = {.horizontal = true},
            }) {
                if (name.length)
                    CLAY_TEXT(name, CLAY_TEXT_CONFIG({
                        .fontSize = XT3_FILM_NAME_SIZE, .fontId = (uint16_t)X70_FONT_FIT,
                        .textColor = {0, 0, 0, 255}, .letterSpacing = (uint16_t)theme->row_letter_spacing,
                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
            CLAY(FOCAL_ID("xt3-film-description"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(XT3_FILM_DESCRIPTION_PAD + XT3_FILM_DESCRIPTION_WIDTH),
                                      CLAY_SIZING_GROW(0)},
                           .padding = {XT3_FILM_DESCRIPTION_PAD, 0, XT3_FILM_DESCRIPTION_TOP, 0},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM},
                .clip = {.horizontal = true}, /* a line wider than the card is condensed to fit, as stock's */
            }) {
                /* Stock breaks the description into its message's lines, each at the line pitch. A line that
                 * wrapped here would be drawn over the next one. */
                const char *at = xt3_film_description, *end = at + length;
                unsigned int shown;
                for (shown = 0; shown < XT3_FILM_DESCRIPTION_LINES && at < end; ++shown) FOCAL_KEYED(shown) {
                    const char *stop = at;
                    Clay_String line;
                    while (stop < end && *stop != '\n') ++stop;
                    line = Focal_text(at, (unsigned int)(stop - at));
                    if (line.length)
                        CLAY_TEXT(line, CLAY_TEXT_CONFIG({
                            .fontSize = XT3_FILM_DESCRIPTION_SIZE, .textColor = {0, 0, 0, 255},
                            .fontId = (uint16_t)X70_FONT_FIT,
                            .lineHeight = XT3_FILM_DESCRIPTION_LINE,
                            .letterSpacing = (uint16_t)theme->row_letter_spacing,
                            .wrapMode = CLAY_TEXT_WRAP_NONE}));
                    at = stop < end ? stop + 1 : end;
                }
            }
        }
        CLAY(FOCAL_ID("xt3-film-pointer"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(7), CLAY_SIZING_FIXED(13)},
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            XT3_FILM_FLOAT(XT3_FILM_TRIANGLE_LEFT, XT3_FILM_TRIANGLE_TOP, XT3_FILM_Z),
        }) {
            for (slot = 0; slot < 4; ++slot) FOCAL_KEYED(slot)
                CLAY(FOCAL_ID("xt3-film-pointer-strip"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(width[slot]), CLAY_SIZING_FIXED(height[slot])}},
                    .backgroundColor = {255, 255, 255, 255},
                }) {}
        }
        scroll_thumb(state->choices, state->picker_top, XT3_STOCK_ROWS_PER_PAGE, 60, XT3_FILM_Z + 2);
    }
}

/* The stock X-T3 menu's rows (measured on its 720 by 480 screen): a 60 pixel title bar and
 * 48 pixel rows, 8 to a page (8.75 per list height, the 36 pixel footer band below), label
 * ink from x 137 in wide-tracked capitals 22 pixels tall, values left-aligned from x 530. */
/* xt3_root.c: the STOCK look's assignments over the shared theme. */
void Focalized_xt3MenuStockTheme(struct Focal_Theme *theme)
{
    theme->title_height = 60;
    theme->rows_per_page = 8.75f;
    theme->text_size = 32;
    theme->row_letter_spacing = 3;
    theme->icon_column_width = 0;
    theme->row_padding_left = 33;
    theme->value_gap = 4;
    theme->value_column_left = 426;
    theme->value_column_width = 160;
    theme->label_value_clearance = 20;
    theme->separator = (Clay_Color){40, 40, 40, 255};
    theme->background = (Clay_Color){25, 25, 25, 255};
    theme->title_background = (Clay_Color){15, 15, 15, 255};
    /* The stock focused row (flat light gray under black text, its accent bar red, blue in SET UP),
     * the dimmed gray of a disabled row and the gray of the title band and guide: the title in 21
     * pixel capitals, its page number 26 pixels tall over a 18 pixel "/ pages". */
    theme->row_selected = (Clay_Color){180, 180, 180, 255};
    theme->accent_red = (Clay_Color){185, 16, 0, 255};
    theme->accent_blue = (Clay_Color){0, 90, 220, 255};
    theme->text_disabled = (Clay_Color){100, 100, 100, 255};
    theme->title_text = (Clay_Color){160, 160, 160, 255};
    theme->title_text_size = 30;
    theme->title_tracking = 0;
    theme->title_page_size = 38;
    theme->title_total_size = 26;
    theme->title_counter_gap = 11;
    theme->guide_height = 36;
}

/* xt3_text_editor.c: a string was written; the rows read their values again. */
void Focalized_xt3MenuRefresh(void) { refresh(); }

/* 1 while the FILM SIMULATION picker is open: the page has no background (the live view shows). */
int Focalized_xt3MenuFilmPicker(void)
{
    return Focalized_xt3MenuState.picker && xt3_film;
}

/* The DATE/TIME editor: a row for the date, one for the time and its AM or PM, and one for the
 * date format, as the stock rows are drawn, the focused field marked by the focus color. */
static void editor_field(const struct Focal_Theme *theme, unsigned int field, int focused)
{
    char *text = Focal_layoutText(XT3_EDITOR_TEXT + 1);
    unsigned int length = 0;
    if (!text) return;
    while (xt3_editor_text[field][length] && length < XT3_EDITOR_TEXT) {
        text[length] = xt3_editor_text[field][length];
        ++length;
    }
    text[length] = 0;
    CLAY(FOCAL_IDI("xt3-editor-field", field), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0)},
                   .padding = {XT3_EDITOR_FIELD_PADDING, XT3_EDITOR_FIELD_PADDING, 0, 0},
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = focused ? theme->row_selected : (Clay_Color){0},
    }) {
        CLAY_TEXT(((Clay_String){.length = (int32_t)length, .chars = text}), CLAY_TEXT_CONFIG({
            .fontSize = theme->text_size,
            .textColor = focused ? theme->text_selected : theme->text,
            .letterSpacing = (uint16_t)theme->row_letter_spacing,
            .wrapMode = CLAY_TEXT_WRAP_NONE,
        }));
    }
}

/* Plain text in the editor's band: a separator, a unit or the heading. */
static void editor_label(const struct Focal_Theme *theme, uint32_t id, const char *source)
{
    unsigned int length = (unsigned int)strlen(source);
    char *text = Focal_layoutText(length + 1u);
    if (!text) return;
    memcpy(text, source, length + 1u);
    CLAY(FOCAL_IDI("xt3-editor-label", id), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0)},
                   .padding = {0, 0, 0, 0},
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
    }) {
        CLAY_TEXT(((Clay_String){.length = (int32_t)length, .chars = text}), CLAY_TEXT_CONFIG({
            .fontSize = theme->text_size,
            .textColor = theme->text,
            .wrapMode = CLAY_TEXT_WRAP_NONE,
        }));
    }
}

/* The name of a field, in the label's place of a list row below a tab's; a long one condenses to its room there. */
static void editor_name(const struct Focal_Theme *theme, unsigned int field)
{
    Clay_String name = Focal_modelString(&xt3_rows[field].label);
    CLAY(FOCAL_IDI("xt3-editor-name", field), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(theme->value_column_left - theme->row_padding_left -
                                                XT3_EDITOR_FIELD_PADDING), CLAY_SIZING_GROW(0)},
                   .padding = {0, theme->label_value_clearance, 0, 0},
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .clip = {.horizontal = true},
    }) {
        if (name.length) CLAY_TEXT(Focal_text(name.chars, (unsigned int)name.length), CLAY_TEXT_CONFIG({
            .fontId = X70_FONT_FIT,
            .fontSize = theme->text_size,
            .textColor = theme->text,
            .letterSpacing = (uint16_t)theme->row_letter_spacing,
            .wrapMode = CLAY_TEXT_WRAP_NONE,
        }));
    }
}

static void editor_body(const struct Focal_Theme *theme)
{
    const volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    /* The editor's fields by row: the date, the time and AM or PM, the date format; a group of
     * fields by the lines its definition names. */
    static const signed char date_rows[3][4] = {{0, 1, 2, -1}, {3, 4, 6, -1}, {5, -1, -1, -1}};
    signed char rows[XT3_STOCK_ROWS_PER_PAGE][4];
    unsigned int lines = 3, built;
    if (xt3_editor.definition == &Focalized_Editor_dateTime) {
        memset(rows, -1, sizeof rows);
        memcpy(rows, date_rows, sizeof date_rows);
    } else {
        const struct Focal_Editor *definition = xt3_editor.definition;
        memset(rows, -1, sizeof rows);
        lines = 0;
        for (built = 0; definition && built < definition->field_count; ++built) {
            unsigned int at = definition->line_index[built], slot = 0;
            if (at >= XT3_STOCK_ROWS_PER_PAGE) at = XT3_STOCK_ROWS_PER_PAGE - 1u;
            while (slot < 3 && rows[at][slot] >= 0) ++slot;
            rows[at][slot] = (signed char)built;
            if (at + 1u > lines) lines = at + 1u;
        }
    }
    float row_height = Focal_Row_height(theme, Clay_GetLayoutDimensions().height);
    float band_height = row_height - 2.0f * XT3_HIGHLIGHT_INSET;
    unsigned int line, slot, shift = xt3_editor_heading[0] ? 1u : 0u;
    const int named = editor_named();
    lines += shift;
    CLAY(FOCAL_ID("xt3-editor"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(row_height * XT3_STOCK_ROWS_PER_PAGE)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .clip = {.vertical = true},
    }) {
        for (line = 0; line < XT3_STOCK_ROWS_PER_PAGE; ++line) FOCAL_KEYED(line) {
            if (line >= lines) stock_empty_row(theme, row_height);
            else CLAY(FOCAL_ID("xt3-editor-cell"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(row_height)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM},
                .backgroundColor = theme->background,
            }) {
                CLAY(FOCAL_ID("xt3-editor-separator"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->row_gap)}},
                    .backgroundColor = theme->separator,
                }) {}
                CLAY(FOCAL_ID("xt3-editor-inset"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                          CLAY_SIZING_FIXED(XT3_HIGHLIGHT_INSET - theme->row_gap)}},
                }) {}
                CLAY(FOCAL_ID("xt3-editor-band"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(band_height)},
                               .padding = {(uint16_t)(theme->row_padding_left + (named ? XT3_NEST_SHIFT : 0)), 0, 0, 0},
                               .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                }) {
                    if (named) editor_name(theme, line);
                    if (shift && !line) editor_label(theme, 100u, xt3_editor_heading);
                    else for (slot = 0; slot < 4 && rows[line - shift][slot] >= 0; ++slot) {
                        unsigned int field = (unsigned int)rows[line - shift][slot];
                        FOCAL_KEYED(field) {
                            editor_field(theme, field, field == state->editor_field);
                            if (xt3_editor_gap[field][0] &&
                                (xt3_editor_unit_gaps || rows[line - shift][slot + 1u] >= 0))
                                editor_label(theme, field, xt3_editor_gap[field]);
                        }
                    }
                }
                stock_row_close(theme);
            }
        }
    }
}

/* The menu page: rail (tab lists only), then the title and rows. */
void Focalized_xt3MenuScreen(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    const volatile struct Focalized_Xt3MenuState *state = &Focalized_xt3MenuState;
    struct Focal_TitleBarProps title = {0};
    if (state->busy) {
        volatile struct Focalized_Xt3MenuState *drawn = &Focalized_xt3MenuState;
        unsigned int line;
        CLAY(FOCAL_ID("xt3-busy"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = theme->text_size / 2u,
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = theme->background,
        }) {
            for (line = 0; line < 2; ++line) FOCAL_KEYED(line)
                CLAY_TEXT(Focal_text((const char *)state->busy_text[line],
                                     (unsigned int)strlen((const char *)state->busy_text[line])),
                          CLAY_TEXT_CONFIG({.fontSize = theme->text_size, .textColor = theme->text,
                                            .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
        ++drawn->busy_frames;
        return;
    }
    if (state->depth) title.title = xt3_group_titles[state->depth - 1];
    else if (state->tab < xt3_tab_count) title.title = xt3_tabs[state->tab].title;
    title.page = (unsigned char)state->page;
    title.pages = (unsigned char)state->pages;
    title.accent = is_setup_tab(state->tab) ? FOCAL_ACCENT_BLUE : FOCAL_ACCENT_RED;
    if (Focalized_xt3ToneCurveActive()) {
        Focalized_xt3ToneCurveScreen();
        return;
    }
    if (Focalized_xt3MenuFilmPicker()) {
        film_picker(theme);
        return;
    }
    CLAY(FOCAL_ID("xt3-menu"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_LEFT_TO_RIGHT},
        .backgroundColor = theme->title_background,
    }) {
        stock_rail();
        CLAY(FOCAL_ID("xt3-column"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
        }) {
            stock_title(theme, &title,
                        !state->depth && state->tab < xt3_tab_count ? xt3_tabs[state->tab].glyph : 0);
            if (state->editor) editor_body(theme);
            else stock_rows();
            stock_footer(theme);
        }
        if (state->picker) stock_picker(theme);
    }
}
