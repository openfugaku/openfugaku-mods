/* Q's assignment page: the slots, the open slot's choice sheet and the hints,
 * drawn the same way for every body. The data is the body's
 * (q_assignment_view.h); the session around it (keys, the assignment
 * transaction, when the page is up) stays with each body's app. */
#include "q_assignment_view.h"
#include "focal_components.h"
#include "focal_layout_text.h"
#include "focal_ui.h"
#include <stdint.h>
#include <string.h>

#define Q_ASSIGNMENT_SLOTS 16u

const struct Focal_FooterHint Focalized_QAssignmentSlotHints[2] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, 0, "SET"}, {FOCAL_FOOTER_GLYPH_CANCEL, 0, "EXIT"},
};
const struct Focal_FooterHint Focalized_QAssignmentChoiceHints[2] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, 0, "SET"}, {FOCAL_FOOTER_GLYPH_CANCEL, 0, "CANCEL"},
};

/* The page's grid: the body's layout, with this page's slot content. One page
 * per body, as the X-T20's own copy of the grid was. */
static struct Focal_Grid view_grid;

static unsigned int slot_count(const struct Focalized_QAssignmentView *view)
{
    return view->count ? view->count : Q_ASSIGNMENT_SLOTS;
}

/* ---- The slots -------------------------------------------------------- */

/* A body-measured badge, trimmed to its ink: stock's canvas around the painted
 * columns is empty plate, so the cell shows the ink and the image keeps its
 * canvas size. */
static void slot_badge(const struct Focalized_QArtwork *art, unsigned int index,
                       Clay_Color color)
{
    if (art->fixed_ink) color = (Clay_Color){255, 255, 255, color.a};
    switch (art->kind) {
    case FOCALIZED_Q_VALUE_VECTOR:
        if (!art->width || !art->height) break;
        if (art->ink && art->ink < art->width) {
            CLAY(FOCAL_IDI("slot-badge-ink", index), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(art->ink),
                                      CLAY_SIZING_FIXED(art->height)}},
                .clip = {.horizontal = true, .childOffset = {-(float)art->left, 0}},
            }) {
                CLAY(FOCAL_IDI("slot-badge", index), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(art->width),
                                          CLAY_SIZING_FIXED(art->height)}},
                    .image = {.imageData = (void *)(uintptr_t)art->id},
                    .backgroundColor = color,
                    .userData = (void *)(uintptr_t)art->paint_set,
                }) {}
            }
            break;
        }
        CLAY(FOCAL_IDI("slot-badge", index), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(art->width),
                                  CLAY_SIZING_FIXED(art->height)}},
            .image = {.imageData = (void *)(uintptr_t)art->id},
            .backgroundColor = color,
            .userData = (void *)(uintptr_t)art->paint_set,
        }) {}
        break;
    case FOCALIZED_Q_VALUE_GLYPH:
        FOCAL_GRID_GLYPH(.index = index, .artwork = art->id,
                         .size = view_grid.icon_size, .color = color);
        break;
    case FOCALIZED_Q_VALUE_TEXT: {
        const Clay_String model = Focal_modelString(&art->text);
        char *text = Focal_layoutText((unsigned int)model.length + 1u);
        if (!text) break;
        memcpy(text, model.chars, (size_t)model.length);
        text[model.length] = '\0';
        CLAY(FOCAL_IDI("slot-caption-box", index), {
            .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)},
                       .padding = {6, 6, 0, 0},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                          .y = CLAY_ALIGN_Y_CENTER}},
            .clip = {.horizontal = true},
        }) {
            CLAY_TEXT(((Clay_String){.chars = text, .length = model.length}),
                CLAY_TEXT_CONFIG({.fontSize = model.length > 6 ? 22 : 28,
                                  .textColor = color,
                                  .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
        break;
    }
    default:
        break;
    }
}

/* The slot's own text: a slot whose function has no badge the body can draw. */
static void slot_caption(const char *caption, unsigned int index)
{
    unsigned int length;
    char *text;
    if (!caption || !caption[0]) return;
    length = (unsigned int)strlen(caption);
    text = Focal_layoutText(length + 1u);
    if (!text) return;
    memcpy(text, caption, length + 1u);
    CLAY(FOCAL_IDI("slot-caption-box", index), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)},
                   .padding = {6, 6, 0, 0},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        .clip = {.horizontal = true},
    }) {
        CLAY_TEXT(((Clay_String){.chars = text, .length = (int32_t)length}),
            CLAY_TEXT_CONFIG({.fontSize = length > 6u ? 22 : 28,
                              .textColor = Focal_theme()->text_disabled,
                              .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

/* What a tile of a body that draws its slots shows: the focus stripe, the
 * slot's measured badge or, without one, its text. */
static void slot_content(unsigned int index, const void *context)
{
    const struct Focalized_QAssignmentView *view = context;
    const struct Focalized_QAssignmentSlot *slot = &view->slots[index];
    const struct Focal_Theme *theme = Focal_theme();
    if (view->stripe && index == view->focused) {
        CLAY(FOCAL_IDI("slot-stripe", index), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(theme->focus_stripe_width),
                                  CLAY_SIZING_FIXED(view_grid.tile_height)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = 2},
            .backgroundColor = theme->accent_blue,
        }) {}
    }
    if (slot->art && slot->art->kind) slot_badge(slot->art, 64u + index, theme->text);
    else if (slot->caption) slot_caption(slot->caption, 64u + index);
}

static void slot_tile(void *context, unsigned int index, int focused)
{
    const struct Focalized_QAssignmentView *view = context;
    const struct Focalized_QAssignmentSlot *slot = &view->slots[index];
    FOCAL_GRID_TILE(.grid = &view_grid, .index = index,
                    .artwork = view->draws_slots ? 0u : slot->artwork,
                    .focused = focused);
}

/* ---- The slots' input ------------------------------------------------- */

static int slot_enabled(const void *context, uint32_t index)
{
    const struct Focalized_QAssignmentView *view = context;
    return index < slot_count(view) && view->slots[index].enabled;
}

static void slot_focused(void *context, unsigned int index)
{
    const struct Focalized_QAssignmentView *view = context;
    if (view->delegate && view->delegate->slot_focused)
        view->delegate->slot_focused(view->context, index);
}

static void slot_selected(void *context, unsigned int index)
{
    const struct Focalized_QAssignmentView *view = context;
    if (view->delegate && view->delegate->slot_selected)
        view->delegate->slot_selected(view->context, index);
}

static void page_back(void *context)
{
    const struct Focalized_QAssignmentView *view = context;
    if (view->delegate && view->delegate->back) view->delegate->back(view->context);
}

static void slot_tapped(void *context, unsigned int index)
{
    const struct Focalized_QAssignmentView *view = context;
    if (index < slot_count(view) && view->delegate && view->delegate->slot_tapped)
        view->delegate->slot_tapped(view->context, index);
}

static const struct Focal_GridViewSource assignment_source = {
    .can_focus = slot_enabled, .tile = slot_tile,
};
static const struct Focal_GridViewDelegate assignment_delegate = {
    .focused = slot_focused, .selected = slot_selected, .cancelled = page_back,
};
static const struct Focal_GridDelegate tapped_delegate = {
    .tapped = slot_tapped,
};

/* ---- The choice sheet ------------------------------------------------- */

static int choice_row(const void *context, unsigned int index, struct Focal_Row *out)
{
    const struct Focalized_QAssignmentView *view = context;
    return view->choices.rows.row ?
        view->choices.rows.row(view->choices.rows_context, index, out) : 0;
}

static int choice_allowed(const void *context, uint32_t index)
{
    const struct Focalized_QAssignmentView *view = context;
    return view->choices.rows.allowed ?
        view->choices.rows.allowed(view->choices.rows_context, index) : 0;
}

static uint32_t choice_revision(const void *context)
{
    const struct Focalized_QAssignmentView *view = context;
    return view->choices.rows.revision ?
        view->choices.rows.revision(view->choices.rows_context) : 0;
}

static int choice_current(const void *context)
{
    const struct Focalized_QAssignmentView *view = context;
    return view->choices.rows.current ?
        view->choices.rows.current(view->choices.rows_context) : view->choices.current;
}

static void choice_focused(void *context, unsigned int index)
{
    const struct Focalized_QAssignmentView *view = context;
    if (view->delegate && view->delegate->choice_focused)
        view->delegate->choice_focused(view->context, index);
}

static void choice_chosen(void *context, unsigned int index)
{
    const struct Focalized_QAssignmentView *view = context;
    if (view->delegate && view->delegate->choice_chosen)
        view->delegate->choice_chosen(view->context, index);
}

static void choice_dismissed(void *context)
{
    const struct Focalized_QAssignmentView *view = context;
    if (view->delegate && view->delegate->choice_dismissed)
        view->delegate->choice_dismissed(view->context);
}

static void choice_rows(void *context, const struct Focal_LazyRows *rows)
{
    const struct Focalized_QAssignmentView *view = context;
    if (view->delegate && view->delegate->choice_rows)
        view->delegate->choice_rows(view->context, rows);
}

static void choices_moved_out(void *context)
{
    const struct Focalized_QAssignmentView *view = context;
    if (view->delegate && view->delegate->choice_moved_out)
        view->delegate->choice_moved_out(view->context);
}

static const struct Focal_OptionListSource choice_source = {
    .row = choice_row, .allowed = choice_allowed, .revision = choice_revision,
    .current = choice_current,
};

static const struct Focal_OptionListDelegate choice_delegate = {
    .focused = choice_focused,
    .chosen = choice_chosen,
    .dismissed = choice_dismissed, .rows = choice_rows, .moved_out = choices_moved_out,
};

static void declare_choices(const struct Focalized_QAssignmentView *view)
{
    const struct Focalized_QAssignmentChoices *choices = &view->choices;
    FOCAL_KEYED(choices->tile) {
        FOCAL_OPTION_LIST(
            .id = FOCAL_ID("q-assignment-options").id,
            .source = &choice_source, .delegate = &choice_delegate, .context = (void *)view,
            .title = &choices->title, .underneath = view->page.id,
            .hints = choices->hints, .hint_count = choices->hint_count,
            .count = choices->count, .current = choices->current,
            .band = choices->band, .band_height = choices->band_height, .page = choices->page,
            .focus = {.index = choices->focused, .serial = choices->serial},
            .presented = choices->presented,
            .accent = FOCAL_ACCENT_BLUE,
        );
    }
}

/* ---- The page --------------------------------------------------------- */

void Focalized_QAssignmentViewDeclare(const struct Focalized_QAssignmentView *view)
{
    const struct Focal_Theme *theme = Focal_theme();
    if (!view || !view->grid) return;
    view_grid = *view->grid;
    view_grid.content = view->draws_slots || view->stripe ? slot_content : 0;
    view_grid.context = (void *)view;
    FOCAL_LAYER(view->page,
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .backgroundColor = view->paints_background ? theme->background :
            (Clay_Color){0, 0, 0, 0},
    ) {
        FOCAL_FULL_PAGE_TITLE(.title = &view->title,
                              .appearance = FOCAL_TITLE_APPEARANCE_FULL_PAGE);
        FOCAL_BACK_BUTTON(.on_back = page_back, .context = (void *)view);
        CLAY(CLAY_ID("focalized-ui-q-assignment-grid"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        }) {
            if (view->owns_input) {
                FOCAL_GRID_VIEW(
                    .grid = &view_grid, .count = slot_count(view),
                    .focus = {.index = view->focused, .serial = 1},
                    .source = &assignment_source, .delegate = &assignment_delegate,
                    .context = (void *)view,
                );
            } else {
                FOCAL_GRID(
                    .grid = &view_grid, .count = slot_count(view),
                    .focused = view->focused, .tile = slot_tile,
                    .context = (void *)view,
                    .delegate = &tapped_delegate, .input_context = (void *)view,
                );
            }
        }
        if (view->hint_count) {
            FOCAL_KEY_ACTION_ROW(.hints = view->hints, .count = view->hint_count,
                                 .placement = FOCAL_KEY_ACTION_PANEL,
                                 .anchor = view->page.id);
        }
    }
    if (view->choices.count) declare_choices(view);
}

void (*const Focalized_QAssignmentDrawPage)(const struct Focalized_QAssignmentView *view) =
    Focalized_QAssignmentViewDeclare;
