/* EDIT/SAVE QUICK MENU on the X-T3, as the X70 shows it: a Q hold (xt3_root.c) or a long touch on
 * a tile opens the slots of the set in use with their coordinates (A1..D4) and the icon of the function each
 * holds; OK, or a tap, opens the slot's functions in a sheet over the slots, where a function
 * another slot holds shows that slot's coordinate. Choosing a function assigns it at once through
 * stock's setting (lib/focal/xpp-menu-model/xt3_quick_model.c), as the stock editor does.
 *
 * The page is the shared one (q_assignment_view.c). Its keys come from xt3_root.c, which owns every
 * key on the X-T3, so the page only follows (`owns_input` 0); touch reaches it through the view's
 * delegate. The functions are read once on the stock UI task when the page opens; the layout draws
 * from that copy. All of it lives in one graphics-pool block taken when the page opens and given
 * back when it closes. */
#include "focal_components.h"
#include "focal_footer.h"
#include "fm_focal_host.h"
#include "focal_xt3_quick_model.h"
#include "q_assignment_view.h"
#include "q_menu_view.h"
#include "xt3_film_icons.h"
#include "x70_menu.h"
#include "xt3_look.h"
#include <string.h>

enum {
    EDIT_SLOTS = FOCALIZED_XT3_QUICK_TILES,
    EDIT_LABEL = 40,
#ifdef FOCAL_XT3_Q_MIDDLE_STILL
    EDIT_HINTS = 0, /* no page of the X-T4's shows any: their row was an empty band */
#else
    EDIT_HINTS = 2,
#endif
};

volatile struct Focalized_Xt3QuickEditState Focalized_xt3QuickEditState;

struct edit_function {
    char title[EDIT_LABEL];
    /* The stock icon's atlas glyphs (xt3_film_icons.h) for a slot and for a row of the list, 0 when it draws none. */
    unsigned int icon, row_icon;
};

struct edit_block {
    struct Focalized_QAssignmentView view;
    struct Focalized_QArtwork art[EDIT_SLOTS];
    /* The function index each slot holds. */
    unsigned int holds[EDIT_SLOTS];
    unsigned int serial, revision, count;
    /* The slots of the set in use, laid out as Q lays them out. */
    unsigned int slots;
    struct Focal_Grid grid;
    struct edit_function functions[];
};

static struct edit_block *edit;

/* The functions' icons are Q art, 80 by 48: the picker's square cells squeezed them to half their width. A slot draws
 * them as Q does, a row cropped to their ink. (The X-T3's page is as it was.) */
#ifdef FOCAL_XT3_Q_MIDDLE_STILL
enum { SLOT_ICON = FOCALIZED_XT3_ICON_QUICK, ROW_ICON = FOCALIZED_XT3_ICON_BADGE, SLOT_ICON_SIZE = 47 };
#else
enum { SLOT_ICON = FOCALIZED_XT3_ICON_PICKER, ROW_ICON = SLOT_ICON, SLOT_ICON_SIZE = FOCALIZED_XT3_ICON_PICKER_HEIGHT };
#endif

/* Q's grid, with the slot coordinates. */
static const struct Focal_Grid edit_grid = {FOCAL_QUICK_MENU_GRID_LAYOUT, .coordinates = 1,
                                           .icon_size = SLOT_ICON_SIZE};

static void place_slots(void)
{
    edit->grid = edit_grid;
    edit->slots = EDIT_SLOTS;
#ifdef FOCAL_XT3_Q_MIDDLE_STILL
    edit->slots = Focalized_xt3QuickTileCount();
    Focalized_QPlaceSet(&edit->grid, edit->slots, Focalized_xt3QuickColumns(), FOCAL_XT3_Q_MIDDLE_STILL);
    edit->grid.icon_size = (unsigned short)(SLOT_ICON_SIZE * edit->grid.tile_height / edit_grid.tile_height);
#endif
}

int Focalized_xt3QuickEditActive(void)
{
    return Focalized_xt3QuickEditState.page != XT3_QUICK_EDIT_CLOSED;
}

/* The slot the function `index` sits in other than `slot`, or -1. */
static int holder(unsigned int index, unsigned int slot)
{
    unsigned int s;
    for (s = 0; s < edit->slots; ++s)
        if (s != slot && edit->holds[s] == index) return (int)s;
    return -1;
}

/* Every slot's function again (stock may move one when another is assigned), and the page title:
 * the focused slot's function and its coordinate. */
static void read_slots(void)
{
    volatile struct Focalized_Xt3QuickEditState *state = &Focalized_xt3QuickEditState;
    unsigned int slot;
    char coordinate[4];
    for (slot = 0; slot < edit->slots; ++slot) {
        unsigned int index = Focalized_xt3QuickAssignCurrent(slot);
        struct Focalized_QArtwork *art = &edit->art[slot];
        edit->holds[slot] = index;
        memset(art, 0, sizeof *art);
        if (index < edit->count && edit->functions[index].icon) {
            art->kind = FOCALIZED_Q_VALUE_GLYPH;
            art->id = edit->functions[index].icon;
        }
        edit->view.slots[slot].art = art->kind ? art : 0;
        edit->view.slots[slot].caption = index < edit->count ? edit->functions[index].title : 0;
        edit->view.slots[slot].enabled = Focalized_xt3QuickAssignable(slot) != 0;
    }
    memset(&edit->view.title, 0, sizeof edit->view.title);
    if (edit->holds[state->slot] < edit->count) {
        const struct edit_function *function = &edit->functions[edit->holds[state->slot]];
        Focal_textSet(&edit->view.title.label, function->title);
    }
    Focal_Grid_coordinate(coordinate, &edit->grid, state->slot);
    Focal_textSet(&edit->view.title.value, coordinate);
    state->current = (int)edit->holds[state->slot];
    ++edit->revision;
}

/* The atlas glyph of stock icon `id`; 0 for none. */
static unsigned int icon_glyph(unsigned int id, enum Focalized_Xt3IconStyle style)
{
    unsigned char text[5];
    if (!id || !Focalized_xt3IconGlyph(id, style, (char *)text) || (text[0] & 0xf8u) != 0xf0u)
        return 0;
    return (text[0] & 0x07u) << 18 | (text[1] & 0x3fu) << 12 | (text[2] & 0x3fu) << 6 | (text[3] & 0x3fu);
}

static void changed(void)
{
    FM_FocalHost_redraw();
}

int Focalized_xt3QuickEditOpen(unsigned int slot)
{
    volatile struct Focalized_Xt3QuickEditState *state = &Focalized_xt3QuickEditState;
    unsigned int count = Focalized_xt3QuickAssignCount(), index, bytes;
    if (slot >= EDIT_SLOTS || !count) return 0;
    if (edit) Focalized_xt3QuickEditClose();
    bytes = sizeof *edit + count * sizeof edit->functions[0];
    edit = FM_FocalHost_allocate(bytes);
    if (!edit) return 0;
    memset(edit, 0, bytes);
    edit->count = count;
    place_slots();
    if (slot >= edit->slots) slot = 0;
    for (index = 0; index < count; ++index) {
        unsigned int icon = 0;
        (void)Focalized_xt3QuickAssignOption(index, edit->functions[index].title, EDIT_LABEL, &icon);
        edit->functions[index].icon = icon_glyph(icon, SLOT_ICON);
        edit->functions[index].row_icon = icon_glyph(icon, ROW_ICON);
    }
    state->page = XT3_QUICK_EDIT_SLOTS;
    state->slot = slot;
    state->count = count;
    state->cursor = 0;
    read_slots();
    changed();
    return 1;
}

static void (*edit_left)(void);

void Focalized_xt3QuickEditThen(void (*left)(void)) { edit_left = left; }

void Focalized_xt3QuickEditClose(void)
{
    volatile struct Focalized_Xt3QuickEditState *state = &Focalized_xt3QuickEditState;
    void (*left)(void) = edit_left;
    if (!edit) return;
    edit_left = 0;
    FM_FocalHost_free(edit);
    edit = 0;
    state->page = XT3_QUICK_EDIT_CLOSED;
    /* Q's tiles show what the slots hold now. */
    Focalized_xt3QuickReread();
    changed();
    if (left) (void)x70_menu_post(left);
}

static void focus_slot(unsigned int slot)
{
    Focalized_xt3QuickEditState.slot = slot % edit->slots;
    read_slots();
}

static void open_choices(void)
{
    volatile struct Focalized_Xt3QuickEditState *state = &Focalized_xt3QuickEditState;
    unsigned int current = edit->holds[state->slot];
    /* A tile stock's own edit screen cannot give a function (the X-S10's first) opens no list. */
    if (!Focalized_xt3QuickAssignable(state->slot)) return;
    state->cursor = current < edit->count ? current : 0;
    state->page = XT3_QUICK_EDIT_CHOICES;
    ++edit->serial;
}

static void close_choices(void)
{
    Focalized_xt3QuickEditState.page = XT3_QUICK_EDIT_SLOTS;
}

/* Assigns function `index` to the open slot, then back to the slots. */
static void choose(unsigned int index)
{
    volatile struct Focalized_Xt3QuickEditState *state = &Focalized_xt3QuickEditState;
    if (index >= edit->count) return;
    if (index != edit->holds[state->slot]) {
        (void)Focalized_xt3QuickAssignApply(state->slot, index);
        read_slots();
        if (edit->holds[state->slot] == index) ++state->apply_count;
        else ++state->apply_refused;
    }
    close_choices();
}

static void move_cursor(int delta)
{
    volatile struct Focalized_Xt3QuickEditState *state = &Focalized_xt3QuickEditState;
    state->cursor = (state->cursor + edit->count + (unsigned int)(delta < 0 ? -1 : 1)) % edit->count;
    ++edit->serial;
}

int Focalized_xt3QuickEditEvent(const struct Focal_Event *event)
{
    volatile struct Focalized_Xt3QuickEditState *state = &Focalized_xt3QuickEditState;
    if (!edit) return 0;
    if (state->page == XT3_QUICK_EDIT_SLOTS) {
        const unsigned int columns = edit->grid.columns;
        unsigned int slot = state->slot;
        switch (event->kind) {
        case FOCAL_MOVE:
            /* As Q's tiles move: across a row and through a column, both wrapping. */
            if (event->direction == FOCAL_LEFT || event->direction == FOCAL_RIGHT)
                slot = slot - slot % columns +
                    (slot % columns + (event->direction == FOCAL_RIGHT ? 1u : columns - 1u)) % columns;
            else
                slot = (slot + (event->direction == FOCAL_DOWN ? columns : edit->slots - columns)) % edit->slots;
            focus_slot(slot);
            break;
        case FOCAL_ADJUST:
            focus_slot(slot + (event->amount < 0 ? edit->slots - 1u : 1u));
            break;
        case FOCAL_ACTIVATE:
            open_choices();
            break;
        case FOCAL_BACK:
            Focalized_xt3QuickEditClose();
            return 1;
        default:
            return 0;
        }
    } else {
        switch (event->kind) {
        case FOCAL_MOVE:
            if (event->direction != FOCAL_UP && event->direction != FOCAL_DOWN) return 0;
            move_cursor(event->direction == FOCAL_UP ? -1 : 1);
            break;
        case FOCAL_ADJUST:
            move_cursor(event->amount);
            break;
        case FOCAL_ACTIVATE:
            choose(state->cursor);
            break;
        case FOCAL_BACK:
            close_choices();
            break;
        default:
            return 0;
        }
    }
    changed();
    return 1;
}

/* ---- Touch, through the shared page ------------------------------------ */

static void touched(void)
{
    changed();
    FM_FocalHost_inputSound();
}

static void slot_tapped(void *context, unsigned int index)
{
    (void)context;
    if (!edit || Focalized_xt3QuickEditState.page != XT3_QUICK_EDIT_SLOTS) return;
    focus_slot(index);
    open_choices();
    touched();
}

static void page_back(void *context)
{
    (void)context;
    if (!edit) return;
    if (Focalized_xt3QuickEditState.page == XT3_QUICK_EDIT_CHOICES) close_choices();
    else Focalized_xt3QuickEditClose();
    touched();
}

static void choice_chosen(void *context, unsigned int index)
{
    (void)context;
    if (!edit || Focalized_xt3QuickEditState.page != XT3_QUICK_EDIT_CHOICES) return;
    Focalized_xt3QuickEditState.cursor = index;
    choose(index);
    touched();
}

static void choice_dismissed(void *context)
{
    (void)context;
    if (!edit || Focalized_xt3QuickEditState.page != XT3_QUICK_EDIT_CHOICES) return;
    close_choices();
    touched();
}

static const struct Focalized_QAssignmentViewDelegate edit_delegate = {
    .back = page_back,
    .slot_tapped = slot_tapped,
    .choice_chosen = choice_chosen,
    .choice_dismissed = choice_dismissed,
};

/* ---- The sheet's rows ---------------------------------------------------- */

static int choice_row(const void *context, unsigned int index, struct Focal_Row *out)
{
    int slot;
    (void)context;
    if (!edit || index >= edit->count) return 0;
    memset(out, 0, sizeof *out);
    Focal_textSet(&out->label, edit->functions[index].title);
    out->icon_glyph = edit->functions[index].row_icon;
    slot = holder(index, Focalized_xt3QuickEditState.slot);
    if (slot >= 0) Focal_Grid_coordinate(out->value.utf8, &edit->grid, (unsigned int)slot);
    return 1;
}

static int choice_allowed(const void *context, uint32_t index)
{
    (void)context;
    return edit && index < edit->count;
}

static uint32_t choice_revision(const void *context)
{
    (void)context;
    return edit ? edit->revision : 0;
}

void Focalized_xt3QuickEditScreen(void)
{
    const volatile struct Focalized_Xt3QuickEditState *state = &Focalized_xt3QuickEditState;
    struct Focalized_QAssignmentView *view;
    if (!edit) return;
    view = &edit->view;
    view->page = CLAY_ID("focalized-xt3-quick-edit");
    view->grid = &edit->grid;
    view->count = edit->slots;
    memcpy(view->hints, Focalized_QAssignmentSlotHints, sizeof view->hints);
    view->hint_count = EDIT_HINTS;
    view->focused = state->slot;
    view->delegate = &edit_delegate;
    view->owns_input = 0;
    view->draws_slots = 1;
    view->paints_background = 1;
    memset(&view->choices, 0, sizeof view->choices);
    if (state->page == XT3_QUICK_EDIT_CHOICES) {
        view->choices.title = view->title;
        memcpy(view->choices.hints, Focalized_QAssignmentChoiceHints, sizeof Focalized_QAssignmentChoiceHints);
        view->choices.hint_count = EDIT_HINTS;
        view->choices.tile = state->slot;
        view->choices.count = edit->count;
        view->choices.current = state->current;
        view->choices.focused = state->cursor;
        view->choices.serial = edit->serial;
        view->choices.presented = 1;
        view->choices.rows.row = choice_row;
        view->choices.rows.allowed = choice_allowed;
        view->choices.rows.revision = choice_revision;
    }
    Focalized_QAssignmentViewDeclare(view);
}
