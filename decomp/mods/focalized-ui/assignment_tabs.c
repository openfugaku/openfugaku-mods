#include "assignment_tabs.h"
#include "q_assignment_view.h"
#include "focal_ui.h"
#include "x70_glyphs.h"
#include <string.h>

enum {
    CHOICES = 192, HEADINGS = 32, ROWS = 224, RECENT = 4,
    ROW_HEADING = 0x400, ROW_SLOT = 0x200, ROW_VALUE = 0x1ff,
    NOWHERE = 0xffu,
};

static struct {
    struct Focalized_AssignmentSource source;
    const char *headings[HEADINGS];
    uint32_t serial, revision;
    unsigned short key[CHOICES];
    unsigned char place[CHOICES], heading[CHOICES];
    unsigned short held[FOCALIZED_ASSIGNMENT_SLOTS];
    unsigned short rows[ROWS];
    unsigned short at[FOCALIZED_ASSIGNMENT_TABS];
    unsigned short choices, count;
    short none;
    unsigned char open, quick, tab, heading_count, slots, target;
} sheet;

/* What was assigned last, newest first, for each of the two lists. */
static unsigned short recent[2][RECENT];
static unsigned char recent_count[2];

static const char *const tab_names[FOCALIZED_ASSIGNMENT_TABS] = {
    "IN USE", "I.Q.", "AF/MF", "SHOOTING", "FLASH", "MOVIE", "SET UP",
};
enum { HEAD_RECENT, HEAD_SWAP, HEAD_OWN };

/* A choice's place byte: its tab, and whether it is a mod's. */
enum { PLACE_TAB = 0x0f, PLACE_MOD = 0x10 };

static int choice_of(unsigned int key)
{
    for (unsigned int i = 0; i < sheet.choices; ++i)
        if (sheet.key[i] == key) return (int)i;
    return -1;
}

static void add(unsigned int row)
{
    if (sheet.count < ROWS) sheet.rows[sheet.count++] = (unsigned short)row;
}

static void fill(void)
{
    sheet.count = 0;
    if (sheet.tab == FOCALIZED_ASSIGNMENT_IN_USE) {
        int headed = 0;
        if (sheet.none >= 0) add((unsigned int)sheet.none);
        for (unsigned int i = 0; i < recent_count[sheet.quick]; ++i) {
            const int choice = choice_of(recent[sheet.quick][i]);
            if (choice < 0) continue;
            if (!headed++) add(ROW_HEADING | HEAD_RECENT);
            add((unsigned int)choice);
        }
        headed = !sheet.source.swaps;
        for (unsigned int i = 0; i < sheet.slots && sheet.source.swaps; ++i) {
            if (i == sheet.target || choice_of(sheet.held[i]) < 0) continue;
            if (!headed++) add(ROW_HEADING | HEAD_SWAP);
            add(ROW_SLOT | i);
        }
    } else {
        /* First what stands alone, then each group under its heading. */
        for (unsigned int head = 0; head <= sheet.heading_count; ++head) {
            int headed = !head;
            for (unsigned int i = 0; i < sheet.choices; ++i) {
                if ((sheet.place[i] & PLACE_TAB) != sheet.tab || sheet.heading[i] != head) continue;
                if (!headed++) add(ROW_HEADING | (HEAD_OWN + head - 1u));
                add(i);
            }
        }
    }
    ++sheet.revision;
}

static int selectable(int choice)
{
    return choice >= 0 && (!sheet.source.allowed ||
                           sheet.source.allowed(sheet.source.context, (unsigned int)choice));
}

int Focalized_assignmentAllowed(unsigned int row)
{
    unsigned int index;
    const unsigned int kind = Focalized_assignmentPick(row, &index);
    if (kind == FOCALIZED_ASSIGNMENT_SWAP)
        /* A Q swap moves stock's cursor, which skips a grayed function and
         * would then apply its neighbour. An Fn swap assigns directly. */
        return !sheet.quick || (selectable(choice_of(sheet.held[index])) &&
                                selectable(choice_of(sheet.held[sheet.target])));
    return kind && selectable((int)index);
}

int Focalized_assignmentCurrent(void)
{
    const int choice = choice_of(sheet.held[sheet.target]);
    for (unsigned int i = 0; choice >= 0 && i < sheet.count; ++i)
        if (sheet.rows[i] == choice) return (int)i;
    return -1;
}

static unsigned int next_row(unsigned int from, int direction)
{
    unsigned int row = from;
    for (unsigned int i = 0; i < sheet.count; ++i) {
        row = direction < 0 ? (row ? row : sheet.count) - 1u : row + 1u < sheet.count ? row + 1u : 0u;
        if (Focalized_assignmentAllowed(row)) return row;
    }
    return from;
}

void Focalized_assignmentShow(unsigned int tab)
{
    if (!sheet.open || tab >= FOCALIZED_ASSIGNMENT_TABS) return;
    sheet.tab = (unsigned char)tab;
    fill();
    if (sheet.at[tab] >= sheet.count) {
        const int current = Focalized_assignmentCurrent();
        sheet.at[tab] = (unsigned short)(current >= 0 ? current : 0);
    }
    if (!Focalized_assignmentAllowed(sheet.at[tab]))
        sheet.at[tab] = (unsigned short)next_row(sheet.at[tab], 1);
    ++sheet.serial;
}

static int occupied(unsigned int tab)
{
    if (tab == FOCALIZED_ASSIGNMENT_IN_USE) return 1;
    for (unsigned int i = 0; i < sheet.choices; ++i)
        if ((sheet.place[i] & PLACE_TAB) == tab) return 1;
    return 0;
}

void Focalized_assignmentTurn(int direction)
{
    unsigned int tab = sheet.tab;
    do {
        tab = (tab + (direction < 0 ? FOCALIZED_ASSIGNMENT_TABS - 1u : 1u)) % FOCALIZED_ASSIGNMENT_TABS;
    } while (tab != sheet.tab && !occupied(tab));
    Focalized_assignmentShow(tab);
}

void Focalized_assignmentStep(int direction)
{
    if (!sheet.open || !sheet.count) return;
    sheet.at[sheet.tab] = (unsigned short)next_row(sheet.at[sheet.tab], direction);
    ++sheet.serial;
}

void Focalized_assignmentFocused(unsigned int row)
{
    if (row < sheet.count) sheet.at[sheet.tab] = (unsigned short)row;
}

static unsigned int heading_of(const char *text)
{
    if (!text || !text[0]) return 0;
    for (unsigned int i = 0; i < sheet.heading_count; ++i)
        if (!strcmp(sheet.headings[i], text)) return i + 1u;
    if (sheet.heading_count == HEADINGS) return 0;
    sheet.headings[sheet.heading_count++] = text;
    return sheet.heading_count;
}

int Focalized_assignmentOpen(int quick, const struct Focalized_AssignmentSource *source,
                             unsigned int choices, const uint32_t *held,
                             unsigned int slots, unsigned int target)
{
    int current;
    const uint32_t serial = sheet.serial, revision = sheet.revision;
    Focalized_assignmentClose();
    if (!Focalized_assignmentPlace || !choices || choices > CHOICES ||
        slots > FOCALIZED_ASSIGNMENT_SLOTS || target >= slots) return 0;
    sheet.source = *source;
    sheet.serial = serial;
    sheet.revision = revision;
    sheet.quick = quick != 0;
    sheet.choices = (unsigned short)choices;
    sheet.slots = (unsigned char)slots;
    sheet.target = (unsigned char)target;
    sheet.none = -1;
    memset(sheet.at, 0xff, sizeof sheet.at);
    for (unsigned int i = 0; i < slots; ++i) sheet.held[i] = (unsigned short)held[i];
    for (unsigned int i = 0; i < choices; ++i) {
        struct Focalized_AssignmentPlace place = {.tab = FOCALIZED_ASSIGNMENT_SETUP};
        const uint32_t key = source->key(source->context, i);
        sheet.key[i] = (unsigned short)key;
        (void)Focalized_assignmentPlace(quick, key, &place);
        if (place.none) {
            sheet.none = (short)i;
            sheet.place[i] = NOWHERE & PLACE_TAB;
            continue;
        }
        sheet.place[i] = (unsigned char)(place.tab | (place.mod ? PLACE_MOD : 0));
        sheet.heading[i] = (unsigned char)heading_of(place.heading);
    }
    sheet.open = 1;
    current = choice_of(sheet.held[target]);
    Focalized_assignmentShow(current < 0 || current == sheet.none ? FOCALIZED_ASSIGNMENT_IN_USE :
                             sheet.place[current] & PLACE_TAB);
    return 1;
}

void Focalized_assignmentClose(void)
{
    const uint32_t serial = sheet.serial, revision = sheet.revision;
    memset(&sheet, 0, sizeof sheet);
    sheet.serial = serial;
    sheet.revision = revision;
}

int Focalized_assignmentOpened(void) { return sheet.open; }
unsigned int Focalized_assignmentTab(void) { return sheet.tab; }
const char *Focalized_assignmentTabName(void) { return tab_names[sheet.tab]; }
unsigned int Focalized_assignmentCount(void) { return sheet.count; }
unsigned int Focalized_assignmentFocus(void) { return sheet.at[sheet.tab]; }
uint32_t Focalized_assignmentSerial(void) { return sheet.serial; }
uint32_t Focalized_assignmentRevision(void) { return sheet.revision; }

unsigned int Focalized_assignmentPick(unsigned int row, unsigned int *index)
{
    if (!sheet.open || row >= sheet.count || (sheet.rows[row] & ROW_HEADING)) return 0;
    *index = sheet.rows[row] & ROW_SLOT ? sheet.rows[row] & (ROW_SLOT - 1u) : sheet.rows[row];
    return sheet.rows[row] & ROW_SLOT ? FOCALIZED_ASSIGNMENT_SWAP : FOCALIZED_ASSIGNMENT_CHOICE;
}

int Focalized_assignmentShown(unsigned int row)
{
    unsigned int index;
    const unsigned int kind = Focalized_assignmentPick(row, &index);
    return !kind ? -1 : kind == FOCALIZED_ASSIGNMENT_SWAP ? choice_of(sheet.held[index]) : (int)index;
}

int Focalized_assignmentRow(unsigned int row, struct Focal_Row *out)
{
    unsigned int index;
    const unsigned int kind = Focalized_assignmentPick(row, &index);
    const int choice = Focalized_assignmentShown(row);
    if (!sheet.open || row >= sheet.count) return 0;
    memset(out, 0, sizeof *out);
    if (!kind) {
        const unsigned int head = sheet.rows[row] & (ROW_HEADING - 1u);
        Focal_textSet(&out->label, head == HEAD_RECENT ? "RECENT" :
            head == HEAD_SWAP ? (sheet.quick ? "SWAP WITH A TILE" : "SWAP WITH A BUTTON") :
            sheet.headings[head - HEAD_OWN]);
        out->label_secondary = 1;
        return 1;
    }
    if (choice < 0 || !sheet.source.row(sheet.source.context, (unsigned int)choice, out)) return 0;
    memset(&out->value, 0, sizeof out->value);
    if (kind == FOCALIZED_ASSIGNMENT_SWAP) {
        sheet.source.slot_name(sheet.source.context, index, &out->value);
        out->disabled = (unsigned char)!Focalized_assignmentAllowed(row);
        return 1;
    }
    if (choice == sheet.none) return 1;
    /* The slot that has it already; else that it is a mod's. */
    for (unsigned int i = 0; i < sheet.slots; ++i)
        if (i != sheet.target && sheet.held[i] == sheet.key[choice]) {
            sheet.source.slot_name(sheet.source.context, i, &out->value);
            return 1;
        }
    if (sheet.place[choice] & PLACE_MOD) Focal_textSet(&out->value, "MOD");
    return 1;
}

void Focalized_assignmentTook(unsigned int choice)
{
    unsigned short *const list = recent[sheet.quick];
    unsigned char *const count = &recent_count[sheet.quick];
    unsigned int i = 0;
    if (choice >= sheet.choices || (int)choice == sheet.none) return;
    while (i < *count && list[i] != sheet.key[choice]) ++i;
    if (i == *count) {
        if (*count < RECENT) ++*count;
        else --i;
    }
    for (; i; --i) list[i] = list[i - 1u];
    list[0] = sheet.key[choice];
}

const struct Focal_FooterHint *Focalized_assignmentHints(int swapping)
{
    static const struct Focal_FooterHint hints[2][3] = {
        {{FOCAL_FOOTER_GLYPH_CONFIRM, 0, "SET"}, {FOCAL_FOOTER_GLYPH_INLINE, 0, "\xef\x80\x88 TAB"},
         {FOCAL_FOOTER_GLYPH_CANCEL, 0, "CANCEL"}},
        {{FOCAL_FOOTER_GLYPH_CONFIRM, 0, "SWAP"}, {FOCAL_FOOTER_GLYPH_INLINE, 0, "\xef\x80\x88 TAB"},
         {FOCAL_FOOTER_GLYPH_CANCEL, 0, "CANCEL"}},
    };
    return hints[swapping != 0];
}

/* ---- The tab strip ------------------------------------------------------ */

/* The sheet closes on a tap on its panel: the strip takes its own, and a tab
 * shows. `context` is the tab, or past the last for the strip between them. */
static int tab_tapped(void *context, const struct Focal_Gesture *gesture)
{
    const unsigned int tab = (unsigned int)(uintptr_t)context;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return sheet.open;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED && tab < FOCALIZED_ASSIGNMENT_TABS && occupied(tab)) {
        Focalized_assignmentShow(tab);
        Focal_relayout(&sheet);
    }
    return 1;
}

void Focalized_assignmentBand(void *context)
{
    static char glyphs[FOCALIZED_ASSIGNMENT_TABS][5];
    const struct Focal_Theme *theme = Focal_theme();
    /* A strip raised off the sheet, so the tabs read as one control. */
    const Clay_Color strip = theme->background.r < 10.0f ?
        (Clay_Color){34, 35, 38, 255} : (Clay_Color){44, 44, 47, 255};
    (void)context;
    CLAY(FOCAL_ID("assignment-tabs"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .padding = {6, 6, 4, 4}, .childGap = 4},
        .backgroundColor = strip,
        .interactive = true,
    }) {
    (void)Focal_Gesture_attach(FOCAL_ID("assignment-tabs").id, FOCAL_GESTURE_TAP, 0, tab_tapped,
                               (void *)(uintptr_t)FOCALIZED_ASSIGNMENT_TABS);
    for (unsigned int i = 0; i < FOCALIZED_ASSIGNMENT_TABS; ++i) {
        const int on = i == sheet.tab;
        const unsigned int code = Focalized_assignmentTabGlyph ? Focalized_assignmentTabGlyph(i) : 0u;
        const Clay_String mark = {.length = (int32_t)x70_utf8_encode(glyphs[i], code ? code : '?'),
                                  .chars = glyphs[i]};
        FOCAL_LAYER(FOCAL_IDI("assignment-tab", i),
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = on ? theme->accent_blue : strip,
            .interactive = true) {
            (void)Focal_Gesture_attach(FOCAL_IDI("assignment-tab", i).id, FOCAL_GESTURE_TAP, 0,
                                       tab_tapped, (void *)(uintptr_t)i);
            CLAY_TEXT(mark, CLAY_TEXT_CONFIG({.fontSize = 35,
                .textColor = on ? (Clay_Color){255, 255, 255, 255} : theme->tab_ink,
                .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
    }
    }
}

/* ---- The sheet ----------------------------------------------------------- */

static int sheet_row(const void *context, unsigned int index, struct Focal_Row *out)
{
    (void)context;
    return Focalized_assignmentRow(index, out);
}

static int sheet_allowed(const void *context, uint32_t index)
{
    (void)context;
    return Focalized_assignmentAllowed(index);
}

static int sheet_current(const void *context)
{
    (void)context;
    return Focalized_assignmentCurrent();
}

static uint32_t sheet_revision(const void *context)
{
    (void)context;
    return (sheet.source.revision ? sheet.source.revision(sheet.source.context) : 0u) ^
        (Focalized_assignmentRevision() << 8);
}

const struct Focal_OptionListSource Focalized_assignmentRows = {
    .row = sheet_row, .allowed = sheet_allowed, .current = sheet_current, .revision = sheet_revision,
};

int Focalized_assignmentChoiceOf(uint32_t key) { return choice_of(key); }

int Focalized_assignmentSwapping(void)
{
    unsigned int slot;
    return Focalized_assignmentPick(Focalized_assignmentFocus(), &slot) == FOCALIZED_ASSIGNMENT_SWAP;
}

void Focalized_assignmentChoices(struct Focalized_QAssignmentChoices *out)
{
    memset(&out->title.label, 0, sizeof out->title.label);
    Focal_textSet(&out->title.label, Focalized_assignmentTabName());
    memcpy(out->hints, Focalized_assignmentHints(Focalized_assignmentSwapping()), sizeof out->hints);
    out->hint_count = 3;
    out->count = Focalized_assignmentCount();
    out->current = Focalized_assignmentCurrent();
    out->focused = Focalized_assignmentFocus();
    out->serial = Focalized_assignmentSerial();
    out->page = (unsigned short)(1u + Focalized_assignmentTab());
    out->band = Focalized_assignmentBand;
    out->band_height = FOCALIZED_ASSIGNMENT_BAND;
    out->rows = Focalized_assignmentRows;
}

void Focalized_assignmentSheet(const struct Focalized_AssignmentSheet *view)
{
    struct Focal_Row title = {.value = *view->name};
    Focal_textSet(&title.label, Focalized_assignmentTabName());
    FOCAL_OPTION_LIST(
        .id = view->id,
        .source = &Focalized_assignmentRows, .delegate = view->delegate, .context = view->context,
        .count = Focalized_assignmentCount(), .current = Focalized_assignmentCurrent(),
        .focus = {.index = Focalized_assignmentFocus(), .serial = Focalized_assignmentSerial()},
        .title = &title,
        .band = Focalized_assignmentBand, .band_height = FOCALIZED_ASSIGNMENT_BAND,
        .page = (unsigned short)(1u + Focalized_assignmentTab()),
        /* Stock's function icons fill the left 1.6 heights of a wider image. */
        .icon_column = (unsigned short)(Focal_theme()->icon_vector_left +
                                        Focal_theme()->icon_vector_height * 7u / 4u),
        .hints = Focalized_assignmentHints(Focalized_assignmentSwapping()), .hint_count = 3,
        .underneath = view->underneath, .presented = view->presented,
        .accent = FOCAL_ACCENT_BLUE,
    );
}
