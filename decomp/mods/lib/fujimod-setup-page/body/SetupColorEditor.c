/* A color setting's editor (setup_page_parts.h): the setting's options in the
 * window the menu presents over the row. The arrows and the dial move a cursor
 * over them, MENU/OK or a tap on an option applies it and leaves the window,
 * and BACK is the menu's. While the cursor moves the action previews the
 * option, so the menu draws itself in the color it would take. */
#include "setup_page_parts.h"

#include "fm_action.h"
#include "focal_gesture.h"

struct SetupColorEditor_State {
    struct SetupColorEditorProps props;
    uint32_t scope;  /* where the options' cells are declared */
    uint32_t cursor; /* the option the keys are on */
    unsigned char opened;
};

static void SetupColorEditor_moveTo(struct SetupColorEditor_State *state, uint32_t key)
{
    if (key == state->cursor) return;
    state->cursor = key;
    /* The menu follows the cursor: an action that can show its effect does,
     * and one that cannot refuses and keeps what it holds. */
    (void)FM_Action_preview(state->props.action, key);
    Focal_relayout(state);
    /* A key arrives on stock's menu task, outside the frame that drew the
     * editor: ask the runtime for the frame that draws the moved cursor. */
    FM_FocalHost_redraw();
}

static void SetupColorEditor_apply(struct SetupColorEditor_State *state, uint32_t key)
{
    state->cursor = key;
    /* The theme follows the colors: every layer draws with them. An apply
     * keeps the previewed value, so there is nothing to take back. */
    if (FM_Action_apply(state->props.action, key) == FM_Result_DONE) Focal_invalidateCurrent();
    FM_Menu_back();
}

/* The window is gone: the color goes back to what the setting holds. */
static void SetupColorEditor_cleanup(void *context)
{
    struct SetupColorEditor_State *state = context;
    (void)FM_Action_preview(state->props.action, FM_ACTION_NONE);
}

static int SetupColorEditor_respond(void *context, uint16_t layer, const struct Focal_Event *event)
{
    struct SetupColorEditor_State *state = context;
    const struct SetupColorEditorProps *props = &state->props;
    (void)layer;
    switch (event->kind) {
    case FOCAL_MOVE:
        SetupColorEditor_moveTo(state, props->move(state->cursor,
            event->direction == FOCAL_LEFT ? -1 : event->direction == FOCAL_RIGHT ? 1 : 0,
            event->direction == FOCAL_UP ? -1 : event->direction == FOCAL_DOWN ? 1 : 0));
        return 1;
    case FOCAL_ADJUST:
        if (event->amount)
            SetupColorEditor_moveTo(state,
                                    props->move(state->cursor, event->amount > 0 ? 1 : -1, 0));
        return 1;
    case FOCAL_ACTIVATE:
        SetupColorEditor_apply(state, state->cursor);
        return 1;
    default:
        return 0;
    }
}

/* A tap applies the option it lands on; beside the options it leaves. */
static int SetupColorEditor_tap(void *context, const struct Focal_Gesture *gesture)
{
    struct SetupColorEditor_State *state = context;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return 1;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED) return 1;
    for (uint32_t key = 0; key < state->props.count; ++key) {
        if (FM_SetupPage_choiceID(state->scope, key).id != gesture->element) continue;
        SetupColorEditor_apply(state, key);
        return 1;
    }
    FM_Menu_back();
    return 1;
}

void SetupColorEditor(struct SetupColorEditorProps props)
{
    FOCAL_COMPONENT(SetupColorEditor) {
        struct SetupColorEditor_State *state = FOCAL_STATE(struct SetupColorEditor_State);
        struct FM_Action action;
        if (!state || FM_Action_get(props.action, &action) != FM_Result_DONE) return;
        if (!state->opened) {
            state->opened = 1;
            state->cursor = action.current;
        }
        state->props = props;
        state->scope = Focal_scopeID();
        const Clay_ElementId screen = FOCAL_ID("screen");
        FOCAL_LAYER(screen,
            .layout = {.sizing = {CLAY_SIZING_GROW(0), props.size.height > 0.0f ?
                CLAY_SIZING_FIXED(props.size.height) : CLAY_SIZING_FIT(0)}},
            .interactive = true) {
            props.draw(props.action, state->scope, state->cursor, action.current);
        }
        Focal_own(screen.id, SetupColorEditor_respond, 0, 0, state);
        (void)Focal_Gesture_attach(screen.id, FOCAL_GESTURE_TAP, 0, SetupColorEditor_tap, state);
        Focal_focus(screen.id, screen.id);
        Focal_onCleanup(state, SetupColorEditor_cleanup);
    }
}
