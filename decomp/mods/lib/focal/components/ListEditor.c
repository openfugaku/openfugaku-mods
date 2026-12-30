#include "ListEditor.h"
#include "ValueEditor.h"

#include "components_internal.h"
#include "focal_control.h"

#include <string.h>

static const struct Focal_ValueEditorDelegate value_editor_delegate;

static int open_page(struct Focal_ListEditor *view,
                     const struct Focal_Editor *editor)
{
    unsigned int auxiliary_row_count = 0;
    if (!view || !editor || !editor->field_count ||
        editor->field_count > FOCAL_EDITOR_FIELDS || !editor->read ||
        !editor->range || !editor->format || !editor->apply)
        return 0;
    view->definition = editor;
    memset(view->values, 0, sizeof view->values);
    view->field_cursor = 0;
    view->accepted = 0;
    editor->read(view->values);
    memset(view->auxiliary_rows, 0, sizeof view->auxiliary_rows);
    if (editor->read_auxiliary_rows)
        auxiliary_row_count =
            editor->read_auxiliary_rows(view->auxiliary_rows);
    if (auxiliary_row_count > FOCAL_EDITOR_AUXILIARY_ROWS) return 0;
    view->auxiliary_row_count = (unsigned char)auxiliary_row_count;
    view->open = 1;
    return 1;
}

int Focal_ListEditor_open(struct Focal_ListEditor *view,
                           const struct Focal_Editor *editor)
{
    if (view) view->earlier_count = 0;
    return open_page(view, editor);
}

static int move_field(struct Focal_ListEditor *view, int direction)
{
    unsigned int count = view->definition->field_count;
    if (direction < 0)
        view->field_cursor = view->field_cursor ?
            (unsigned char)(view->field_cursor - 1u) : (unsigned char)(count - 1u);
    else
        view->field_cursor = (unsigned char)(view->field_cursor + 1u == count ?
            0u : view->field_cursor + 1u);
    return 1;
}

static int step_field(struct Focal_ListEditor *view, int direction)
{
    int minimum, maximum, value;
    unsigned int field = view->field_cursor;
    view->definition->range(field, view->values, &minimum, &maximum);
    if (minimum > maximum) return 0;
    value = view->values[field];
    if (direction > 0) {
        view->values[field] = value < minimum ? minimum :
            value >= maximum ? minimum : value + 1;
    } else {
        view->values[field] = value > maximum ? maximum :
            value <= minimum ? maximum : value - 1;
    }
    if (view->definition->stepped) view->definition->stepped(field, view->values);
    /* A field can narrow another field's range (24 hours has no minutes,
     * a shorter month has fewer days). Keep the whole staged value valid. */
    for (field = 0; field < view->definition->field_count; ++field) {
        view->definition->range(field, view->values, &minimum, &maximum);
        if (view->values[field] < minimum) view->values[field] = minimum;
        if (view->values[field] > maximum) view->values[field] = maximum;
    }
    return 1;
}

int Focal_ListEditor_accept(struct Focal_ListEditor *view)
{
    const struct Focal_Editor *editor;
    if (!view || !view->open) return 0;
    editor = view->definition;
    editor->apply(view->values);
    if (editor->next) {
        if (view->earlier_count >= FOCAL_EDITOR_PAGES - 1u) return 0;
        view->earlier[view->earlier_count++] = editor;
        return open_page(view, editor->next);
    }
    if (editor->accepted && !editor->accepted(view->values)) return 0;
    view->earlier_count = 0;
    view->accepted = 1;
    view->open = 0;
    return 1;
}

int Focal_ListEditor_cancel(struct Focal_ListEditor *view)
{
    if (!view || !view->open) return 0;
    if (view->earlier_count)
        return open_page(view, view->earlier[--view->earlier_count]);
    if (view->definition->cancel) view->definition->cancel();
    view->open = 0;
    return 1;
}

int Focal_ListEditor_selectField(struct Focal_ListEditor *view, unsigned int field)
{
    if (!view || !view->open || field >= view->definition->field_count ||
        view->field_cursor == field) return 0;
    view->field_cursor = (unsigned char)field;
    return 1;
}

int Focal_ListEditor_move(struct Focal_ListEditor *view, int delta)
{
    if (!view || !view->open || !delta) return 0;
    return move_field(view, delta);
}

int Focal_ListEditor_step(struct Focal_ListEditor *view, int steps, int dial)
{
    if (!view || !view->open || !steps) return 0;
    while (steps) {
        if (!step_field(view, steps > 0 ? 1 : -1)) return 0;
        steps += steps > 0 ? -1 : 1;
    }
    if (dial && view->definition->adjusted)
        view->definition->adjusted(view->values);
    return 1;
}

int Focal_ListEditor_playback(struct Focal_ListEditor *view)
{
    if (!view || !view->open || !view->definition->accept_on_playback) return 0;
    view->definition->apply(view->values);
    return 1; /* The session retires the whole view after this command. */
}

static void layout(const struct Focal_ListEditor *view, Focal_PageFrameFn page,
                   const struct Focal_KeyActionRowDelegate *footer, void *context)
{
    const struct Focal_Theme *theme = Focal_theme();
    const char *title;
    if (!view || !view->open || !theme) return;
    title = Focal__caption(theme, view->definition->title);
    Focal_ValueEditor_screen(title, view->definition, view->values,
                              view->field_cursor, view->auxiliary_rows,
                              view->auxiliary_row_count, page,
                              &value_editor_delegate, footer, context);
}

void Focal_ListEditor_layout(const struct Focal_ListEditor *view, Focal_PageFrameFn page)
{
    layout(view, page, 0, 0);
}

/* ---- The component ------------------------------------------------------ */

struct Focal_ListEditorState {
    struct Focal_ListEditorProps props;
    struct Focal_ListEditor view;
    unsigned char initialized;
};

static void changed(struct Focal_ListEditorState *state, int result)
{
    if (!result) return;
    if (state->view.open)
        Focal_relayout(state);
    else if (state->props.delegate && state->props.delegate->closed)
        state->props.delegate->closed(state->props.context, state->view.definition,
                                      state->view.accepted);
}

static void on_move(void *context, int delta)
{
    struct Focal_ListEditorState *state = context;
    changed(state, Focal_ListEditor_move(&state->view, delta));
}

static void on_step(void *context, int steps, uint8_t dial)
{
    struct Focal_ListEditorState *state = context;
    changed(state, Focal_ListEditor_step(&state->view, steps, dial));
}

static void on_accept(void *context)
{
    struct Focal_ListEditorState *state = context;
    changed(state, Focal_ListEditor_accept(&state->view));
}

static void on_cancel(void *context)
{
    struct Focal_ListEditorState *state = context;
    changed(state, Focal_ListEditor_cancel(&state->view));
}

static int on_key(void *context, unsigned int key)
{
    struct Focal_ListEditorState *state = context;
    const struct Focal_ListEditorDelegate *delegate = state->props.delegate;
    if (delegate && delegate->leaves && delegate->leaves(state->props.context, key))
        (void)Focal_ListEditor_playback(&state->view);
    return 0;
}

static void observe(void *context)
{
    const struct Focal_ListEditorState *state = context;
    if (state->view.open && state->props.delegate && state->props.delegate->observed)
        state->props.delegate->observed(state->props.context, state->view.definition,
                                       state->view.values, state->view.field_cursor);
}

static void on_footer(void *context, unsigned int index)
{
    const struct Focal_ListEditorState *state = context;
    const struct Focal_Editor *editor = state->view.definition;
    if (index >= editor->footer_hint_count) return;
    if (editor->footer_hints[index].glyph_role == FOCAL_FOOTER_GLYPH_CONFIRM)
        on_accept(context);
    else if (editor->footer_hints[index].glyph_role == FOCAL_FOOTER_GLYPH_CANCEL)
        on_cancel(context);
}

static const struct Focal_KeyActionRowDelegate footer_delegate = {.selected = on_footer};

static void on_field_selected(void *context, unsigned int field)
{
    struct Focal_ListEditorState *state = context;
    changed(state, Focal_ListEditor_selectField(&state->view, field));
}

static void on_field_step(void *context, unsigned int field, int delta)
{
    struct Focal_ListEditorState *state = context;
    struct Focal_ListEditor *view = &state->view;
    int moved = Focal_ListEditor_selectField(view, field);
    changed(state, Focal_ListEditor_step(view, delta, 0) || moved);
}

static void on_disclosure(void *context)
{
    on_accept(context);
}

static const struct Focal_ValueEditorDelegate value_editor_delegate = {
    .field_selected = on_field_selected,
    .field_step = on_field_step,
    .accepted = on_disclosure,
};

void Focal_ListEditor(struct Focal_ListEditorProps props)
{
    FOCAL_COMPONENT(ListEditor) {
        struct Focal_ListEditorState *state = FOCAL_STATE(struct Focal_ListEditorState);
        if (state) {
            if (!state->initialized) {
                if (!Focal_ListEditor_open(&state->view, props.editor)) return;
                state->initialized = 1;
                if (props.delegate && props.delegate->observed)
                    Focal_observe(state, FOCAL_OBSERVE_CONTENT, observe);
            }
            state->props = props;
            /* Turning the dial toward the smaller number raises a field, as stock. */
            const struct Focal_ControlProps control = {
                .on_move = on_move, .on_step = on_step, .on_accept = on_accept,
                .on_cancel = on_cancel, .on_key = on_key,
                .context = state, .dial_steps = -1,
            };
            Clay_ElementId id = props.id ? (Clay_ElementId){.id = props.id} :
                FOCAL_ID("control");
            FOCAL_CONTROL(id, &control,
                           .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
                layout(&state->view, state->props.page, &footer_delegate, state);
            }
        }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

#include "preview/sdk_clock.h"

FOCAL_PREVIEW("Set the camera clock",
              .description = "Arrow keys change and move between the staged hour and minute fields.", .height = 345) {
    (void)props;
    SDK_PREVIEW_PAGE() {
        FOCAL_LIST_EDITOR(.editor = &preview_clock);
    }
}
#endif
