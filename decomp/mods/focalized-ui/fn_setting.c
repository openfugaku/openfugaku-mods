/* FUNCTION (Fn) SETTING's page and its assignment sheet, for every body.
 *
 * The page shows the camera body beside the buttons. What the body draws there
 * is its own (fn_setting.h): the X70's stock 420x408 body, its leaders layer
 * and the per-button marker artwork; the X-T20's 416x384 body with a filled
 * box on the focused button's control. The rows beside it are stock's buttons,
 * each showing the icon of the function it holds. */
#include "fn_setting.h"
#include "MenuStack.h"
#include "OptionList.h"
#include "assignment_tabs.h"
#include "fm_action.h"
#include "fm_menu_declare.h"
#include "focal_components.h"
#include "focal_ui.h"
#include "menu_observation.h"
#include "x70_action_resources.h"
#include "menu_model.h"
#include "menu_rows.h"
#include <stdint.h>
#include <string.h>

#define FN_ROW_PITCH 48

static unsigned int fn_row_pitch(void)
{
    const struct Focalized_FnDiagram *diagram = Focalized_fnDiagram ? Focalized_fnDiagram() : 0;
    return diagram && diagram->row_pitch ? diagram->row_pitch : FN_ROW_PITCH;
}

/* Leaders the page asked for, for the tools. */
volatile unsigned int Focalized_fnLeaderDraws;

/* ---- FUNCTION (Fn) SETTING's page --------------------------------------- */

static void fn_diagram_layer(unsigned int artwork, unsigned int place,
                             unsigned int width, unsigned int height)
{
    CLAY(FOCAL_IDI("fn-diagram-layer", place), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT},
        .image = {.imageData = (void *)(uintptr_t)artwork},
    }) {}
}

/* A marker a body draws itself: the focused button's box on the control, or
 * only the rows inside its shape. */
static void fn_marker_box(const struct Focalized_FnMarker *marker)
{
    unsigned int row;
    if (marker->spans) {
        for (row = 0; row < marker->span_count; ++row) {
            const struct Focalized_FnSpan *span = &marker->spans[row];
            CLAY(FOCAL_IDI("fn-marker-row", row), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(span->width), CLAY_SIZING_FIXED(1)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                             .offset = {(float)span->x, (float)span->y}, .zIndex = 1},
                .backgroundColor = marker->color,
            }) {}
        }
        return;
    }
    CLAY(FOCAL_ID("fn-marker"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(marker->w), CLAY_SIZING_FIXED(marker->h)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .offset = {(float)marker->x, (float)marker->y}, .zIndex = 1},
        .backgroundColor = marker->color,
    }) {}
}

/* The body with the focused button marked, beside the buttons' rows. */
static void MenuFnButtons(const struct FM_MenuView *view)
{
    const struct Focalized_FnDiagram *diagram = Focalized_fnDiagram ?
        Focalized_fnDiagram() : 0;
    const FM_MenuId focused = FM_Menu_focusedSlot();
    int index, marked = -1;
    for (index = 0; index < view->node->child_count; ++index)
        if (FM_Menu_getChildId(view->id, index) == focused) marked = index;
    if (!diagram) {
        /* A body with no drawing of its own lists the buttons alone. */
        CLAY(FOCAL_ID("fn-rows"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
        }) {
            for (index = 0; index < view->node->child_count; ++index)
                FM_Menu_slot(FM_Menu_getChildId(view->id, index));
        }
        return;
    }
    const unsigned short title_height = Focal_theme()->title_height;
    const unsigned short content_top = diagram->top > title_height ? diagram->top : title_height;
    const unsigned short rows_pad = diagram->rows_top > content_top ?
        diagram->rows_top - content_top : 0;
    CLAY(FOCAL_ID("fn-buttons"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                   .padding = {diagram->left, 0, content_top - title_height, 0}},
    }) {
        CLAY(FOCAL_ID("fn-diagram"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(diagram->width),
                                  CLAY_SIZING_FIXED(diagram->height)}},
            .image = {.imageData = (void *)(uintptr_t)diagram->artwork},
        }) {
            if (diagram->leaders &&
                (!diagram->leaders_drawn || diagram->leaders_drawn()))
                fn_diagram_layer(diagram->leaders, 0, diagram->width, diagram->height);
            if (marked >= 0 && diagram->marker_box) {
                struct Focalized_FnMarker marker;
                if (diagram->marker_box((unsigned int)marked, &marker)) {
                    if (diagram->leader) {
                        ++Focalized_fnLeaderDraws;
                        /* Stock's leader: the focused row's left edge to the
                         * marker on the control. */
                        const float row_y =
                            (float)(rows_pad + (unsigned int)marked * fn_row_pitch() + fn_row_pitch() / 2);
                        const struct Focal_LinePoint button = {
                            (float)(marker.x + marker.w / 2), (float)(marker.y + marker.h / 2)};
                        FOCAL_LINE("fn-leader", .color = diagram->leader_color,
                                   .width = diagram->leader_width,
                                   .points = {
                                       {(float)(diagram->width - 1), row_y},
                                       diagram->leader_bend ?
                                           (struct Focal_LinePoint){(float)diagram->leader_bend, row_y} :
                                           button,
                                       button,
                                   },
                                   .count = diagram->leader_bend ? 3 : 2,
                                   .box_width = (float)diagram->width,
                                   .box_height = (float)diagram->height);
                    }
                    fn_marker_box(&marker);
                }
            } else if (marked >= 0 && diagram->markers && marked < diagram->marker_count) {
                fn_diagram_layer(diagram->markers[marked], 1, diagram->width,
                                 diagram->height);
            }
        }
        CLAY(FOCAL_ID("fn-rows"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                       .padding = {0, 0, rows_pad, 0},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
        }) {
            for (index = 0; index < view->node->child_count; ++index)
                FM_Menu_slot(FM_Menu_getChildId(view->id, index));
        }
    }
}
FM_MENU_VIEW(MenuFnButtons);

/* Plan the camera body schematic while the row that opens FUNCTION (Fn)
 * SETTING is listed, so its first open does not pay the 250 ms raster pass. */
extern void FM_FocalRenderer_planSizedVector(unsigned int id, unsigned int width,
                                             unsigned int height) __attribute__((weak));
void Focalized_prewarmPage(const struct FM_MenuNode *node)
{
    const struct Focalized_FnDiagram *diagram;
    if (!FM_FocalRenderer_planSizedVector || !node ||
        FM_MenuView_function(node->detail_view) != MenuFnButtons)
        return;
    diagram = Focalized_fnDiagram ? Focalized_fnDiagram() : 0;
    if (diagram && diagram->artwork && diagram->height)
        FM_FocalRenderer_planSizedVector(diagram->artwork, diagram->width, diagram->height);
}

/* An option's name and its icon: stock's artwork, or a glyph of its font. */
static void fn_option_label(struct Focal_Row *row, const struct FM_ActionOption *option)
{
    Focalized_menuOptionLabel(row, option->caption.utf8,
        option->artwork.kind != FM_IconKind_NONE ? option->artwork.value : 0);
    /* A body that knows its font's glyphs has placed this one already. */
    if (option->artwork.kind == FM_IconKind_GLYPH && row->icon_role == FOCAL_ASSET_NONE &&
        !row->icon_glyph) {
        row->icon_vector = 0;
        row->icon_glyph = (unsigned short)option->artwork.value;
    }
}

/* A button's row beside the diagram: its name and the icon of the function
 * it holds, as stock lists them. */
static void MenuFnButtonRow(const struct FM_MenuView *view)
{
    struct Focal_Row row = {0}, shown = {0};
    struct FM_Action action;
    struct FM_ActionOption option;
    int index;
    int read = 0;
    Focalized_menuOptionLabel(&row, view->node->label.utf8, 0);
#ifdef FM_XPP_NATIVE_FOCAL_MENU
    /* The body's own row carries the held function's icon (the X-T20's stock
     * button list names it in the row's record). */
    if (view->node->value_icon.kind != FM_IconKind_NONE) {
        if (view->node->value_icon.kind == FM_IconKind_ARTWORK) {
            row.value_vector = view->node->value_icon.value;
            read = 1;
        } else if (view->node->value_icon.kind == FM_IconKind_GLYPH) {
            shown.icon_glyph = (unsigned short)view->node->value_icon.value;
            read = 1;
        }
    }
#endif
    if (!read && FM_Action_get(view->node->action, &action) == FM_Result_DONE) {
        for (index = 0; index < action.count; ++index)
            if (FM_Action_getOption(view->node->action, index, &option) == FM_Result_DONE &&
                option.key == action.current) {
                fn_option_label(&shown, &option);
                break;
            }
        row.value_icon_role = shown.icon_role;
        row.value_vector = shown.icon_vector;
    }
    if (shown.icon_glyph) {
        /* An unmapped stock glyph draws as its own character. */
        row.value.utf8[0] = (char)(0xe0u | (shown.icon_glyph >> 12));
        row.value.utf8[1] = (char)(0x80u | ((shown.icon_glyph >> 6) & 0x3fu));
        row.value.utf8[2] = (char)(0x80u | (shown.icon_glyph & 0x3fu));
        row.value.utf8[3] = 0;
    }
    struct Focal_GroupStyle style = Focal_theme()->group;
    style.row_height = (unsigned short)fn_row_pitch();
    row.opens = 1;
    FOCAL_GROUP_ROW("fn-button-row", .style = &style, .menu_row = &row,
                    .page_row = 1, .focused = view->focused, .unstriped = !view->stripe);
}
FM_MENU_VIEW(MenuFnButtonRow);

/* ---- FUNCTION (Fn) SETTING's assignment sheet -------------------------- */

/* The functions a button can hold, drawn as stock's sheet over the button's
 * row: the button's own title, the functions with their stock artwork, and
 * stock's SET and CANCEL hints. OK assigns the focused function. */
struct fn_assignment {
    struct MenuOverlay overlay;
    struct Focal_OptionListSource source;
    struct Focal_OptionListDelegate delegate;
    struct Focal_FocusRequest focus;
    struct Focal_Row title;
    FM_MenuId node;
    FM_ActionId action;
    int count, focused;
    uint32_t focused_key;
    unsigned int slot;
    unsigned char tabs;
};

/* Stock's SET and CANCEL words: a body with stock's hint caption names its
 * resource, every other body shows the words. */
static const struct Focal_FooterHint fn_default_hints[] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, 0, "SET"},
    {FOCAL_FOOTER_GLYPH_CANCEL, 0, "CANCEL"},
};

static int fn_option(const struct fn_assignment *sheet, unsigned int index,
                     struct FM_ActionOption *out)
{
    return FM_Action_getOption(sheet->action, (int)index, out) == FM_Result_DONE;
}

static int fn_count(const struct fn_assignment *sheet)
{
    struct FM_Action action;
    return FM_Action_get(sheet->action, &action) == FM_Result_DONE ? action.count : 0;
}

/* The place of the function the button holds, or -1. */
static int fn_current(const void *context)
{
    const struct fn_assignment *sheet = context;
    struct FM_Action action;
    struct FM_ActionOption option;
    int index;
    if (FM_Action_get(sheet->action, &action) != FM_Result_DONE) return -1;
    for (index = 0; index < action.count; ++index)
        if (fn_option(sheet, (unsigned int)index, &option) &&
            option.key == action.current) return index;
    return -1;
}

static int fn_row(const void *context, unsigned int index, struct Focal_Row *out)
{
    const struct fn_assignment *sheet = context;
    struct FM_ActionOption option;
    if (!fn_option(sheet, index, &option)) return 0;
    memset(out, 0, sizeof *out);
    fn_option_label(out, &option);
    out->disabled = !option.allowed;
    return 1;
}

static int fn_allowed(const void *context, uint32_t index)
{
    struct FM_ActionOption option;
    return fn_option(context, index, &option) && option.allowed;
}

/* The rows change with the menu's revision (every apply raises it), as the
 * picker's do (MenuPicker.c): each row reads the stock row's whole body, so
 * reading them to compare would cost what the measurement saves. */
static uint32_t fn_revision(const void *context)
{
    const struct fn_assignment *sheet = context;
    return (FM_Menu_revision() * 16777619u) ^ (uint32_t)sheet->action;
}

static void fn_observe(const struct fn_assignment *sheet)
{
    const uint32_t revision = FM_Menu_revision();
    struct FM_Action action;
    struct FM_ActionOption option;
    int index;
    if (Focalized_MenuObservation_optionsKept(FOCALIZED_MENU_OPTIONS_LIST, sheet->node, revision)) {
        Focalized_MenuObservation_pickerAction(sheet->action);
        Focalized_MenuObservation_optionFocus(sheet->focused_key, sheet->focused);
        return;
    }
    Focalized_MenuObservation_beginOptions(FOCALIZED_MENU_OPTIONS_LIST, sheet->node, sheet->action,
        FM_Action_get(sheet->action, &action) == FM_Result_DONE ?
            action.current : FM_ACTION_NONE);
    Focalized_MenuObservation_pickerAction(sheet->action);
    for (index = 0; index < sheet->count; ++index) {
        const int read = fn_option(sheet, (unsigned int)index, &option);
        Focalized_MenuObservation_option(read ? option.key : FM_ACTION_NONE,
                                         read && option.allowed);
    }
    Focalized_MenuObservation_endOptions(sheet->focused_key, sheet->count, sheet->focused);
    Focalized_MenuObservation_keepOptions(revision);
}

/* Focus is on option `index`: tools are told its key and its label as the
 * row shows it, from this one read. */
static void fn_focus(struct fn_assignment *sheet, unsigned int index)
{
    struct FM_ActionOption option;
    struct Focal_Text label;
    const int read = fn_option(sheet, index, &option);
    sheet->focused = (int)index;
    sheet->focused_key = read ? option.key : FM_ACTION_NONE;
    Focal_textSet(&label, read ? option.caption.utf8 : "");
    Focalized_MenuObservation_optionText(label.utf8);
    fn_observe(sheet);
}

static void fn_focused(void *context, unsigned int index)
{
    fn_focus(context, index);
}

static void fn_chosen(void *context, unsigned int index)
{
    struct fn_assignment *sheet = context;
    struct FM_ActionOption option;
    if (!fn_option(sheet, index, &option) || !option.allowed ||
        FM_Action_apply(sheet->action, option.key) != FM_Result_DONE) return;
    Focalized_MenuObservation_applied(sheet->node, sheet->action, option.key);
    sheet->overlay.dismiss(sheet->overlay.context);
}

static void fn_dismissed(void *context)
{
    struct fn_assignment *sheet = context;
    sheet->overlay.dismiss(sheet->overlay.context);
}

static void fn_movedOut(void *context)
{
    struct fn_assignment *sheet = context;
    sheet->overlay.dismissed(sheet->overlay.context);
}

/* ---- The same sheet with tabs (assignment_tabs.h) ----------------------- */

static uint32_t fn_tab_key(const void *context, unsigned int choice)
{
    struct FM_ActionOption option;
    return fn_option(context, choice, &option) ? option.key : FM_ACTION_NONE;
}
static int fn_tab_allowed(const void *context, unsigned int choice) { return fn_allowed(context, choice); }
static void fn_tab_name(const void *context, unsigned int slot, struct Focal_Text *out)
{
    (void)context;
    Focalized_fnSlotName(slot, out);
}

static int fn_open_slot(const struct Focalized_AssignmentSource *source, unsigned int count, unsigned int slot)
{
    uint32_t held[FOCALIZED_ASSIGNMENT_SLOTS];
    const unsigned int slots = Focalized_fnSlots();
    if (slots > FOCALIZED_ASSIGNMENT_SLOTS) return 0;
    for (unsigned int i = 0; i < slots; ++i) held[i] = Focalized_fnHeld(i);
    return Focalized_assignmentOpen(0, source, count, held, slots, slot);
}

static int fn_open_tabs(struct fn_assignment *sheet)
{
    const struct Focalized_AssignmentSource source = {
        .key = fn_tab_key, .row = fn_row, .allowed = fn_tab_allowed, .slot_name = fn_tab_name,
        .revision = fn_revision,
        .context = sheet, .swaps = 1,
    };
    if (!Focalized_fnSlot || !Focalized_fnSlots || !Focalized_fnHeld || !Focalized_fnSlotName ||
        !Focalized_fnAssign) return 0;
    const int slot = Focalized_fnSlot(sheet->node);
    if (slot < 0) return 0;
    sheet->slot = (unsigned int)slot;
    return fn_open_slot(&source, (unsigned int)sheet->count, sheet->slot);
}

/* Tools follow the function in focus in the body's own list. */
static void fn_tabs_observe(struct fn_assignment *sheet)
{
    const int choice = Focalized_assignmentShown(Focalized_assignmentFocus());
    if (choice >= 0) fn_focus(sheet, (unsigned int)choice);
}
static void fn_tabs_focused(void *context, unsigned int index)
{
    const int swapping = Focalized_assignmentSwapping();
    Focalized_assignmentFocused(index);
    fn_tabs_observe(context);
    if (Focalized_assignmentSwapping() != swapping) Focal_relayout(context);
}
static void fn_tabs_chosen(void *context, unsigned int row)
{
    struct fn_assignment *sheet = context;
    unsigned int index;
    const unsigned int kind = Focalized_assignmentPick(row, &index);
    if (kind == FOCALIZED_ASSIGNMENT_CHOICE) {
        if (!fn_allowed(sheet, index)) return;
        Focalized_assignmentTook(index);
        fn_chosen(sheet, index);
    } else if (kind == FOCALIZED_ASSIGNMENT_SWAP) {
        const uint32_t own = Focalized_fnHeld(sheet->slot), other = Focalized_fnHeld(index);
        if (!Focalized_fnAssign(sheet->slot, other)) return;
        if (!Focalized_fnAssign(index, own)) {
            (void)Focalized_fnAssign(sheet->slot, own);
            return;
        }
        Focalized_MenuObservation_applied(sheet->node, sheet->action, other);
        sheet->overlay.dismiss(sheet->overlay.context);
    }
}
static int fn_tabs_input(void *context, unsigned int index, const struct Focal_Event *event)
{
    int turn = 0, step = 0;
    (void)index;
    /* As in the menu: the front dial changes the tab, the rear dial steps the
     * rows. */
    if (event->kind == FOCAL_MOVE && (event->direction == FOCAL_LEFT || event->direction == FOCAL_RIGHT))
        turn = event->direction == FOCAL_LEFT ? -1 : 1;
    else if (event->kind == FOCAL_MOVE && event->dial == FOCAL_DIAL_FRONT)
        turn = event->direction == FOCAL_UP ? -1 : 1;
    else if (event->kind == FOCAL_ADJUST)
        step = event->amount < 0 ? -1 : 1;
    if (turn) Focalized_assignmentTurn(turn);
    else if (step) Focalized_assignmentStep(step);
    else return 0;
    fn_tabs_observe(context);
    Focal_relayout(context);
    return 1;
}
static void fn_tabs_movedOut(void *context)
{
    struct fn_assignment *sheet = context;
    Focalized_assignmentClose();
    /* The state outlives the sheet: opened again on the same button, it sorts its list anew. */
    sheet->focus.serial = 0;
    fn_movedOut(context);
}

static void fn_tabs_sheet(struct fn_assignment *sheet)
{
    static const struct Focal_OptionListDelegate delegate = {
        .focused = fn_tabs_focused, .chosen = fn_tabs_chosen, .input = fn_tabs_input,
        .dismissed = fn_dismissed, .moved_out = fn_tabs_movedOut,
    };
    Focalized_assignmentSheet(&(struct Focalized_AssignmentSheet){
        .id = FOCAL_ID("fn-options").id, .underneath = sheet->overlay.underneath,
        .name = &sheet->title.label, .delegate = &delegate, .context = sheet,
        .presented = (unsigned char)sheet->overlay.presented,
    });
}

/* ---- A held button's list ----------------------------------------------- */

int Focalized_fnHeldOpen(const struct Focalized_AssignmentSource *choices, unsigned int count, unsigned int slot)
{
    static struct Focalized_AssignmentSource source;
    source = *choices;
    source.slot_name = fn_tab_name;
    source.swaps = 0;     /* stock applies the one slot whose list is open */
    return count && fn_open_slot(&source, count, slot);
}

static void fn_held_focused(void *context, unsigned int index)
{
    (void)context;
    Focalized_assignmentFocused(index);
}

void Focalized_fnHeldScreen(unsigned int slot, void (*chosen)(void *, unsigned int),
                            void (*dismissed)(void *), int presented)
{
    static struct Focal_OptionListDelegate delegate = {.focused = fn_held_focused};
    const Clay_ElementId page = FOCAL_ID("fn-list-page");
    struct Focal_Text name;
    delegate.chosen = chosen;
    delegate.dismissed = dismissed;
    Focalized_fnSlotName(slot, &name);
    FOCAL_LAYER(page, .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}) {}
    Focalized_assignmentSheet(&(struct Focalized_AssignmentSheet){
        .id = FOCAL_ID("fn-list").id, .underneath = page.id, .name = &name,
        .delegate = &delegate, .presented = (unsigned char)presented,
    });
}

static unsigned int fn_slot_title(FM_MenuId id)
{
    return Focalized_fnSlotTitle ? Focalized_fnSlotTitle(id) : 0u;
}

void MenuFnAssignment(const struct FM_MenuView *view)
{
    FOCAL_COMPONENT(MenuFnAssignment) {
        struct fn_assignment *sheet = FOCAL_STATE(struct fn_assignment);
        const struct MenuOverlay *overlay = Focalized_MenuStack_overlay();
        struct FM_MenuNode node = {0};
        if (!sheet || !view || !overlay || !Focalized_resolveNode(view->id, &node)) return;
        sheet->overlay = *overlay;
        sheet->node = node.id;
        sheet->action = node.action;
        sheet->count = fn_count(sheet);
        Focalized_MenuObservation_pickerList(FOCAL_ID("fn-options").id);
        if (!sheet->focus.serial) {
            const int opening = fn_current(sheet);
            sheet->focus.index = opening < 0 ? 0u : (uint32_t)opening;
            sheet->focus.serial = 1;
            fn_focus(sheet, sheet->focus.index);
            sheet->tabs = (unsigned char)fn_open_tabs(sheet);
        }
        sheet->source = (struct Focal_OptionListSource){
            .row = fn_row, .allowed = fn_allowed, .current = fn_current,
            .revision = fn_revision,
        };
        sheet->delegate = (struct Focal_OptionListDelegate){
            .focused = fn_focused, .chosen = fn_chosen,
            .dismissed = fn_dismissed, .moved_out = fn_movedOut,
        };
        memset(&sheet->title, 0, sizeof sheet->title);
        {
            /* Stock's chooser title ("Fn1 BUTTON SETTING") is not one resource:
             * its suffix is not in the image's text pool (searched: no
             * "BUTTON SETTING" in any encoding) and the button's record keeps
             * only the page title. The sheet is titled with the button's own
             * stock caption, as the X70's sheet is titled with its slot label. */
            const unsigned int title = fn_slot_title(view->id);
            Focal_textSet(&sheet->title.label,
                title ? x70_action_resource_caption(title, 0) : node.label.utf8);
        }
        if (sheet->tabs) fn_tabs_sheet(sheet);
        else FOCAL_OPTION_LIST(
            .id = FOCAL_ID("fn-options").id,
            .source = &sheet->source,
            .delegate = &sheet->delegate,
            .context = sheet,
            .count = (unsigned int)sheet->count,
            .current = fn_current(sheet),
            .focus = sheet->focus,
            .title = &sheet->title,
            .hints = Focalized_fnHints ? Focalized_fnHints() : fn_default_hints,
            .hint_count = 2,
            .anchor = 0,
            .underneath = overlay->underneath,
            .presented = overlay->presented,
            .accent = FOCAL_ACCENT_BLUE,
        );
    }
}
FM_MENU_VIEW(MenuFnAssignment);
