/* What the menu shows, for tools; see menu_observation.h. Each part is
 * written by the component that owns it, between two steps of `sequence`. */
#include "menu_observation.h"
#include "menu_row_query.h"
#include "x70mod.h"
#include <string.h>

X70_SHARED struct Focalized_MenuObservation Focalized_observedMenuTree;

#define observed Focalized_observedMenuTree
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))

static int Focalized_MenuObservation_listing;  /* rows written since beginRows */
static int Focalized_MenuObservation_hiding;   /* hidden rows written since beginRows */
static int Focalized_MenuObservation_forgetting; /* rows listed start unread */
static int Focalized_MenuObservation_choosing; /* options written since beginOptions */
static int Focalized_MenuObservation_relisting; /* the same node's options, listed again */
/* The options listed are kept while nothing can have changed them. */
static int Focalized_MenuObservation_kept;
static uint32_t Focalized_MenuObservation_keptRevision;

static void Focalized_MenuObservation_begin(void)
{
    WRITE(observed.sequence, observed.sequence | 1u);
    __sync_synchronize();
}

static void Focalized_MenuObservation_end(void)
{
    __sync_synchronize();
    WRITE(observed.sequence, observed.sequence + 1u);
}

/* Copy a whole fixed text; a null one clears. */
static void Focalized_MenuObservation_copyText(struct Focal_Text *out,
                                               const struct Focal_Text *text)
{
    if (text) memcpy(out->utf8, text->utf8, sizeof out->utf8);
    else memset(out->utf8, 0, sizeof out->utf8);
    out->utf8[sizeof out->utf8 - 1u] = 0;
}

/* Nothing on the menu shows a live picker. Called between sequence steps. */
static void Focalized_MenuObservation_liveClear(void)
{
    observed.live_picker = 0;
    observed.live_shift = 0;
    observed.live_row = FM_MENU_NONE;
    observed.live_count = 0;
    observed.live_index = -1;
    observed.live_key = FM_ACTION_NONE;
    observed.live_current = -1;
    observed.live_first = observed.live_visible = 0;
    observed.live_values[0] = observed.live_values[1] = 0;
    observed.live_title.utf8[0] = 0;
    observed.live_name.utf8[0] = 0;
    observed.live_axis[0].utf8[0] = observed.live_axis[1].utf8[0] = 0;
    observed.live_left = observed.live_width = 0.0f;
    observed.live_top = observed.live_scroll = 0.0f;
    if (observed.options_kind == FOCALIZED_MENU_OPTIONS_LIVE) {
        observed.options_kind = FOCALIZED_MENU_OPTIONS_NONE;
        observed.options_listed = 0;
    }
}

void Focalized_MenuObservation_stack(const FM_MenuId *nodes, const FM_MenuId *rows, int depth,
                                     int picker, int leaving, uint32_t navigation)
{
    const int was_picker = observed.picker;
    int index, kept;
    if (depth > FOCALIZED_MENU_OBSERVED_DEPTH) depth = FOCALIZED_MENU_OBSERVED_DEPTH;
    /* When what is open changes, whatever lists options next lists them
     * anew. The stack is written every pass; the same stack keeps them. */
    if (depth != observed.depth || (picker != 0) != (observed.picker != 0))
        Focalized_MenuObservation_kept = 0;
    for (index = 0; index < depth && Focalized_MenuObservation_kept; ++index)
        if (observed.stack[index] != nodes[index]) Focalized_MenuObservation_kept = 0;
    Focalized_MenuObservation_begin();
    observed.leaving = (unsigned char)(leaving != 0);
    observed.navigation = navigation;
    observed.question = 0;
    observed.question_index = -1;
    observed.frames = 0;
    observed.frame_index = -1;
    observed.frame_count = 0;
    observed.recipe_count = 0;
    observed.editor = 0;
    observed.editor_definition = 0;
    observed.editor_field = -1;
    observed.editor_field_count = 0;
    memset(observed.editor_values, 0, sizeof observed.editor_values);
    /* A newly drawn live picker publishes again after this stack update.
     * Cleanup of an old picker can run after its replacement draws. */
    Focalized_MenuObservation_liveClear();
    /* A node pushed over the listed page is one of its rows, and the list
     * still holds that page's rows here: the new page lists its own after
     * the stack is written. */
    for (kept = 0; kept < depth && kept < observed.depth &&
                   observed.stack[kept] == nodes[kept]; ++kept) {}
    for (index = kept; index < depth; ++index) {
        int place = FOCALIZED_MENU_PLACE_UNKNOWN, row;
        if (index && index == kept && kept == observed.depth && !was_picker)
            for (row = 0; row < observed.row_count &&
                          row < FOCALIZED_MENU_OBSERVED_ROWS; ++row)
                if (observed.rows[row] == nodes[index]) { place = row; break; }
        observed.stack_place[index] = (unsigned char)place;
        observed.stack[index] = nodes[index];
    }
    for (index = 0; index < depth; ++index)
        observed.stack_row[index] = rows ? rows[index] : FM_MENU_NONE;
    observed.depth = (unsigned char)depth;
    observed.picker = (unsigned char)(picker != 0);
    if (!picker) observed.picker_action = FM_ACTION_NONE;
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_tabs(const FM_MenuId *pages, int count, int tab, int rail)
{
    Focalized_MenuObservation_tabsShaped(pages, 0, count, tab, rail);
}

void Focalized_MenuObservation_tabsShaped(const FM_MenuId *pages,
                                          const struct Focalized_MenuTabShape *shapes,
                                          int count, int tab, int rail)
{
    int index;
    Focalized_MenuObservation_begin();
    if (count > FOCALIZED_MENU_OBSERVED_TABS) count = FOCALIZED_MENU_OBSERVED_TABS;
    observed.tab_count = (unsigned char)count;
    observed.tab = (unsigned char)tab;
    observed.rail = (unsigned char)(rail != 0);
    for (index = 0; index < count; ++index) {
        observed.tabs[index] = pages[index];
        observed.tab_first[index] = shapes ? shapes[index].first_row : 0;
        observed.tab_rows[index] = shapes ? shapes[index].row_count : 0;
        observed.tab_vector[index] = shapes ? shapes[index].vector : 0;
        observed.tab_badge[index] = shapes ? shapes[index].badge : 0;
    }
    Focalized_MenuObservation_end();
}

static int Focalized_MenuObservation_textDiffers(const struct Focal_Text *held, const char *text)
{
    unsigned int at;
    if (!text) text = "";
    for (at = 0; at < sizeof held->utf8 - 1u; ++at) {
        if (held->utf8[at] != text[at]) return 1;
        if (!text[at]) return 0;
    }
    return 0;
}

static void Focalized_MenuObservation_setText(struct Focal_Text *held, const char *text)
{
    unsigned int at;
    if (!text) text = "";
    for (at = 0; at < sizeof held->utf8 - 1u && text[at]; ++at) held->utf8[at] = text[at];
    held->utf8[at] = 0;
}

/* A text is filled while its row or its option is listed, which is inside
 * that list's own two steps of `sequence`: only a text written outside them
 * takes two steps of its own. */
static void Focalized_MenuObservation_writeText(struct Focal_Text *held, const char *text)
{
    const int listing = (observed.sequence & 1u) != 0;
    if (!Focalized_MenuObservation_textDiffers(held, text)) return;
    if (!listing) Focalized_MenuObservation_begin();
    Focalized_MenuObservation_setText(held, text);
    if (!listing) Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_title(const char *title)
{
    Focalized_MenuObservation_writeText(&observed.title, title);
}

void Focalized_MenuObservation_focusedText(const char *label, const char *value)
{
    Focalized_MenuObservation_writeText(&observed.focused_label, label);
    if (value) Focalized_MenuObservation_writeText(&observed.focused_value, value);
}

void Focalized_MenuObservation_optionText(const char *label)
{
    Focalized_MenuObservation_writeText(&observed.option_label, label);
}

int Focalized_MenuObservation_hasRows(FM_MenuId page, uint32_t list)
{
    return observed.page == page && observed.list == list;
}

void Focalized_MenuObservation_beginRows(FM_MenuId page, uint32_t scroll, uint32_t list)
{
    Focalized_MenuObservation_begin();
    observed.page = page;
    observed.scroll = scroll;
    observed.list = list;
    observed.truncated = 0;
    Focalized_MenuObservation_listing = 0;
    Focalized_MenuObservation_hiding = 0;
    Focalized_MenuObservation_forgetting = 0;
}

void Focalized_MenuObservation_forgetValues(void)
{
    Focalized_MenuObservation_forgetting = 1;
}

void Focalized_MenuObservation_row(FM_MenuId row, unsigned int status)
{
    if (Focalized_MenuObservation_listing < FOCALIZED_MENU_OBSERVED_ROWS) {
        const int at = Focalized_MenuObservation_listing;
        /* The same row in the same place keeps the value read for it. */
        if (Focalized_MenuObservation_forgetting || at >= observed.row_count ||
            observed.rows[at] != row)
            observed.row_value[at] = FOCALIZED_MENU_VALUE_UNREAD;
        else
            status |= observed.row_status[at] & FOCALIZED_MENU_ROW_TOGGLE;
        observed.rows[at] = row;
        observed.row_status[at] = (unsigned char)status;
    } else {
        observed.truncated = 1;
    }
    ++Focalized_MenuObservation_listing;
}

void Focalized_MenuObservation_hiddenRow(FM_MenuId row)
{
    if (Focalized_MenuObservation_hiding < FOCALIZED_MENU_OBSERVED_HIDDEN &&
        Focalized_MenuObservation_listing <= FOCALIZED_MENU_OBSERVED_ROWS) {
        observed.hidden[Focalized_MenuObservation_hiding] = row;
        observed.hidden_before[Focalized_MenuObservation_hiding] =
            (unsigned char)Focalized_MenuObservation_listing;
        ++Focalized_MenuObservation_hiding;
    } else {
        observed.truncated = 1;
    }
}

void Focalized_MenuObservation_rowValue(int index, FM_MenuId row, uint32_t key, int toggle)
{
    const unsigned char value = key == FM_ACTION_NONE ? FOCALIZED_MENU_VALUE_NONE :
        key < FOCALIZED_MENU_VALUE_WIDE ? (unsigned char)key : FOCALIZED_MENU_VALUE_WIDE;
    unsigned char status;
    if (index < 0 || index >= observed.row_count || index >= FOCALIZED_MENU_OBSERVED_ROWS ||
        observed.rows[index] != row) return;
    status = (unsigned char)((observed.row_status[index] & ~FOCALIZED_MENU_ROW_TOGGLE) |
                             (toggle ? FOCALIZED_MENU_ROW_TOGGLE : 0u));
    if (observed.row_value[index] == value && observed.row_status[index] == status) return;
    Focalized_MenuObservation_begin();
    observed.row_value[index] = value;
    observed.row_status[index] = status;
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_columns(unsigned int columns)
{
    if (columns > 0xffu) columns = 0xffu;
    if (observed.columns == columns) return;
    Focalized_MenuObservation_begin();
    observed.columns = (unsigned char)columns;
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_endRows(FM_MenuId focused, int index)
{
    observed.row_count = Focalized_MenuObservation_listing;
    observed.hidden_count = (unsigned char)Focalized_MenuObservation_hiding;
    observed.focused = focused;
    observed.focused_index = index;
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_focus(FM_MenuId focused, int index)
{
    Focalized_MenuObservation_begin();
    observed.focused = focused;
    observed.focused_index = index;
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_window(int first, int count)
{
    Focalized_MenuObservation_begin();
    observed.first_visible = first;
    observed.visible_count = count;
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_beginOptions(enum Focalized_MenuOptionsKind kind,
                                            FM_MenuId node, FM_ActionId action, uint32_t current)
{
    Focalized_MenuObservation_relisting =
        observed.options_kind == (unsigned char)kind && observed.picker_node == node;
    Focalized_MenuObservation_begin();
    observed.options_kind = (unsigned char)kind;
    observed.picker_node = node;
    observed.picker_action = action;
    observed.picker_current = current;
    Focalized_MenuObservation_choosing = 0;
}

void Focalized_MenuObservation_pickerAction(FM_ActionId action)
{
    const int listing = (observed.sequence & 1u) != 0;
    if (observed.picker_action == action) return;
    if (!listing) Focalized_MenuObservation_begin();
    observed.picker_action = action;
    if (!listing) Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_option(uint32_t key, int allowed)
{
    if (Focalized_MenuObservation_choosing >= FOCALIZED_MENU_OBSERVED_OPTIONS) return;
    observed.option_keys[Focalized_MenuObservation_choosing] = key;
    observed.option_allowed[Focalized_MenuObservation_choosing] = (unsigned char)(allowed != 0);
    ++Focalized_MenuObservation_choosing;
}

void Focalized_MenuObservation_operation(FM_MenuId node, int allowed, int runs)
{
    const int at = Focalized_MenuObservation_choosing;
    unsigned int bits = (allowed ? FOCALIZED_MENU_OPTION_ALLOWED : 0u) |
        (runs ? FOCALIZED_MENU_OPTION_RUNS : 0u);
    if (at >= FOCALIZED_MENU_OBSERVED_OPTIONS) return;
    if (Focalized_MenuObservation_relisting && at < observed.options_listed &&
        observed.option_keys[at] == node)
        bits |= observed.option_allowed[at] &
            (FOCALIZED_MENU_OPTION_BOX | FOCALIZED_MENU_OPTION_CHECKED);
    observed.option_keys[at] = node;
    observed.option_allowed[at] = (unsigned char)bits;
    ++Focalized_MenuObservation_choosing;
}

void Focalized_MenuObservation_optionBox(int index, FM_MenuId node, int checked)
{
    unsigned char bits;
    if (index < 0 || index >= observed.options_listed ||
        observed.options_kind != FOCALIZED_MENU_OPTIONS_CHECKLIST ||
        observed.option_keys[index] != node) return;
    bits = (unsigned char)((observed.option_allowed[index] &
                            ~FOCALIZED_MENU_OPTION_CHECKED) | FOCALIZED_MENU_OPTION_BOX |
                           (checked ? FOCALIZED_MENU_OPTION_CHECKED : 0u));
    if (observed.option_allowed[index] == bits) return;
    Focalized_MenuObservation_begin();
    observed.option_allowed[index] = bits;
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_endOptions(uint32_t key, int count, int index)
{
    observed.options_listed = (unsigned char)Focalized_MenuObservation_choosing;
    observed.picker_key = key;
    observed.option_count = count;
    observed.option_index = index;
    Focalized_MenuObservation_kept = 0;
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_keepOptions(uint32_t revision)
{
    Focalized_MenuObservation_kept = 1;
    Focalized_MenuObservation_keptRevision = revision;
}

int Focalized_MenuObservation_optionsKept(enum Focalized_MenuOptionsKind kind, FM_MenuId node,
                                          uint32_t revision)
{
    return Focalized_MenuObservation_kept && Focalized_MenuObservation_keptRevision == revision &&
        observed.options_kind == (unsigned char)kind && observed.picker_node == node;
}

void Focalized_MenuObservation_optionFocus(uint32_t key, int index)
{
    if (observed.picker_key == key && observed.option_index == index) return;
    Focalized_MenuObservation_begin();
    observed.picker_key = key;
    observed.option_index = index;
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_pickerList(uint32_t list)
{
    if (observed.picker_list == list) return;
    Focalized_MenuObservation_begin();
    observed.picker_list = list;
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_liveWheel(FM_MenuId row, int count, int index,
    uint32_t key, int current, int first, int visible,
    float left, float width, float top, float scroll,
    const struct Focal_Text *title, const struct Focal_Text *name)
{
    Focalized_MenuObservation_begin();
    observed.live_picker = 1;
    observed.live_shift = 0;
    observed.live_row = row;
    observed.live_count = count;
    observed.live_index = index;
    observed.live_key = key;
    observed.live_current = current;
    observed.live_first = first;
    observed.live_visible = visible;
    observed.live_values[0] = observed.live_values[1] = 0;
    observed.live_axis[0].utf8[0] = observed.live_axis[1].utf8[0] = 0;
    Focalized_MenuObservation_copyText(&observed.live_title, title);
    Focalized_MenuObservation_copyText(&observed.live_name, name);
    observed.live_left = left;
    observed.live_width = width;
    observed.live_top = top;
    observed.live_scroll = scroll;
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_liveGrid(FM_MenuId row, int count, int index,
    uint32_t key, int current, const int values[2],
    const struct Focal_Text *title, const char *const axis_labels[2])
{
    Focalized_MenuObservation_begin();
    observed.live_picker = 1;
    observed.live_shift = 1;
    observed.live_row = row;
    observed.live_count = count;
    observed.live_index = index;
    observed.live_key = key;
    observed.live_current = current;
    observed.live_first = observed.live_visible = 0;
    observed.live_values[0] = values ? values[0] : 0;
    observed.live_values[1] = values ? values[1] : 0;
    for (int axis = 0; axis < 2; ++axis) {
        const char *label = axis_labels ? axis_labels[axis] : 0;
        if (label) Focal_textSet(&observed.live_axis[axis], label);
        else observed.live_axis[axis].utf8[0] = 0;
    }
    Focalized_MenuObservation_copyText(&observed.live_title, title);
    observed.live_name.utf8[0] = 0;
    observed.live_left = observed.live_width = 0.0f;
    observed.live_top = observed.live_scroll = 0.0f;
    Focalized_MenuObservation_end();
}

__attribute__((noinline)) void Focalized_MenuObservation_applied(FM_MenuId node,
                                                                 FM_ActionId action,
                                                                 uint32_t key)
{
    Focalized_MenuObservation_begin();
    observed.applied_node = node;
    observed.applied_action = action;
    observed.applied_key = key;
    ++observed.applied_count;
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_question(int presented, int index)
{
    Focalized_MenuObservation_begin();
    observed.question = (unsigned char)(presented != 0);
    observed.question_index = presented ? index : -1;
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_modal(int dialog, int focus, int keyboard, int key,
                                     const struct Focal_Text *title,
                                     const struct Focal_Text *text)
{
    Focalized_MenuObservation_begin();
    observed.modal_dialog = (unsigned char)dialog;
    observed.modal_focus = (unsigned char)focus;
    observed.modal_keyboard = (unsigned char)(keyboard != 0);
    observed.modal_key = (unsigned char)key;
    Focalized_MenuObservation_copyText(&observed.modal_title, title);
    Focalized_MenuObservation_copyText(&observed.modal_text, text);
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_frames(int presented, int index, int count)
{
    Focalized_MenuObservation_begin();
    observed.frames = (unsigned char)(presented != 0);
    observed.frame_index = presented ? index : -1;
    observed.frame_count = presented ? count : 0;
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_recipe(unsigned int focused, unsigned int options,
                                      const struct Focalized_MenuRecipeRow *rows,
                                      unsigned int count)
{
    if (count > FOCALIZED_MENU_RECIPE_ROWS) count = FOCALIZED_MENU_RECIPE_ROWS;
    Focalized_MenuObservation_begin();
    observed.recipe_count = count;
    observed.recipe_focused = focused;
    observed.recipe_options = options;
    memcpy(observed.recipe_rows, rows, count * sizeof *rows);
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_editor(uint32_t definition, int field, int count,
                                      const int *values)
{
    int index;
    if (count < 0) count = 0;
    if (count > FOCAL_EDITOR_FIELDS) count = FOCAL_EDITOR_FIELDS;
    Focalized_MenuObservation_begin();
    observed.editor = 1;
    observed.editor_definition = definition;
    observed.editor_field = field;
    observed.editor_field_count = count;
    for (index = 0; index < count; ++index)
        observed.editor_values[index] = values ? values[index] : 0;
    Focalized_MenuObservation_end();
}

void Focalized_MenuObservation_clear(void)
{
    Focalized_MenuObservation_begin();
    observed.depth = 0;
    observed.rail = 0;
    observed.picker = 0;
    observed.question = 0;
    observed.question_index = -1;
    observed.frames = 0;
    observed.frame_index = -1;
    observed.frame_count = 0;
    observed.recipe_count = 0;
    observed.editor = 0;
    observed.editor_definition = 0;
    observed.editor_field = -1;
    observed.editor_field_count = 0;
    memset(observed.editor_values, 0, sizeof observed.editor_values);
    observed.truncated = 0;
    observed.tab = observed.tab_count = 0;
    observed.page = observed.focused = observed.picker_node = FM_MENU_NONE;
    observed.picker_action = FM_ACTION_NONE;
    observed.row_count = observed.option_count = 0;
    observed.focused_index = observed.option_index = -1;
    observed.first_visible = observed.visible_count = 0;
    observed.picker_key = observed.picker_current = FM_ACTION_NONE;
    observed.options_kind = FOCALIZED_MENU_OPTIONS_NONE;
    observed.options_listed = 0;
    observed.hidden_count = 0;
    observed.columns = 0;
    memset(observed.row_value, FOCALIZED_MENU_VALUE_UNREAD, sizeof observed.row_value);
    memset(observed.stack_place, FOCALIZED_MENU_PLACE_UNKNOWN, sizeof observed.stack_place);
    observed.navigation = observed.scroll = observed.list = 0;
    observed.picker_list = 0;
    observed.applied_node = FM_MENU_NONE;
    observed.applied_action = FM_ACTION_NONE;
    observed.applied_key = FM_ACTION_NONE;
    observed.modal_dialog = observed.modal_focus = 0;
    observed.modal_keyboard = observed.modal_key = 0;
    observed.modal_title.utf8[0] = observed.modal_text.utf8[0] = 0;
    observed.title.utf8[0] = observed.focused_label.utf8[0] = 0;
    observed.focused_value.utf8[0] = observed.option_label.utf8[0] = 0;
    memset(observed.stack_row, 0xff, sizeof observed.stack_row);
    Focalized_MenuObservation_liveClear();
    Focalized_MenuObservation_end();
    Focalized_MenuObservation_publish();
}

void Focalized_MenuObservation_publish(void)
{
    Focalized_MenuRowQuery_answer();
    /* One word, written whole: it takes no step of `sequence`. */
    WRITE(observed.complete, observed.sequence);
}
