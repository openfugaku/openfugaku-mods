/* A row's value editor: its fields on a page of the menu tree, applied
 * together when the page is accepted. */
#include "MenuStack.h"

#include "fm_menu_declare.h"
#include "focal_components.h"
#include "focal_ui.h"
#include "input_profile.h"
#include "menu_editor.h"
#include "menu_observation.h"
#include "x70_action_resources.h"
#include <stdint.h>

struct menu_editor {
    const struct Focal_Editor *editor;
    FM_MenuId row;
    unsigned char started;
};

/* The back marker asks for BACK as the key does: the editor cancels its
 * page, or returns to the field page it came from. */
static void Focalized_MenuEditor_back(void *context)
{
    struct Focal_Event event = {.kind = FOCAL_BACK, .time_ms = Focal_nowMs()};
    (void)context;
    (void)Focal_dispatchCurrent(&event);
}

/* The page stock draws around an editor: its title and back marker above
 * the fields. An editor without a page layout draws its own. */
static void Focalized_MenuEditor_page(unsigned int title_resource,
                                     void (*body)(const void *body_props),
                                     const void *body_props)
{
    const struct Focal_Theme *theme = Focal_theme();
    struct Focal_Row title = {0};
    Focal_textSet(&title.label, x70_action_resource_caption(title_resource, 0));
    CLAY(FOCAL_ID("page"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .backgroundColor = theme->background,
    }) {
        CLAY(FOCAL_ID("title"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                  CLAY_SIZING_FIXED(theme->title_height)},
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = theme->background,
        }) {
            FOCAL_FULL_PAGE_TITLE(.title = &title,
                                  .appearance = FOCAL_TITLE_APPEARANCE_FULL_PAGE);
        }
        FOCAL_BACK_BUTTON(.on_back = Focalized_MenuEditor_back);
        body(body_props);
    }
}

/* Accept writes every field once and returns to the row; an accept stock
 * took closes the menu as its own screen does. BACK cancels and returns. */
static void Focalized_MenuEditor_closed(void *context, const struct Focal_Editor *editor,
                                       int accepted)
{
    struct menu_editor *state = context;
    if (accepted) Focalized_menuEditorApplied(state->row);
    if (accepted && editor && editor->accepted)
        Focalized_MenuStack_requestClose();
    else
        Focalized_MenuStack_requestBack();
}

static int Focalized_MenuEditor_leaves(void *context, unsigned int key)
{
    (void)context;
    return key == FOCALIZED_KEY_PLAYBACK;
}

/* The open page for tools: its definition, focused field and staged values. */
static void Focalized_MenuEditor_observed(void *context, const struct Focal_Editor *editor,
                                          const int *values, unsigned int field)
{
    (void)context;
    if (!editor) return;
    Focalized_MenuObservation_editor((uint32_t)(uintptr_t)editor, (int)field,
                                     (int)editor->field_count, values);
}

static const struct Focal_ListEditorDelegate Focalized_MenuEditor_delegate = {
    .leaves = Focalized_MenuEditor_leaves,
    .closed = Focalized_MenuEditor_closed,
    .observed = Focalized_MenuEditor_observed,
};

void MenuEditor(const struct FM_MenuView *view)
{
    FOCAL_COMPONENT(MenuEditor) {
        struct menu_editor *state = FOCAL_STATE(struct menu_editor);
        if (!state || !view) return;
        if (!state->started) {
            state->editor = Focalized_menuEditor(view->id);
            if (!state->editor) {
                Focalized_MenuStack_requestBack();
                return;
            }
            state->started = 1;
            state->row = view->id;
        }
        FOCAL_LIST_EDITOR(
            .id = FOCAL_ID("editor").id,
            .editor = state->editor,
            .page = Focalized_MenuEditor_page,
            .delegate = &Focalized_MenuEditor_delegate,
            .context = state,
        );
    }
}
FM_MENU_VIEW(MenuEditor);
