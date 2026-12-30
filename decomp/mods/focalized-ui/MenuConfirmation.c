/* A row's direct operation: its question, presented over the row's page. */
#include "MenuStack.h"

#include "Confirmation.h"
#include "fm_menu_declare.h"
#include "focal_components.h"
#include "focal_ui.h"
#include "fm_log.h"
#include "menu_observation.h"
#include "menu_question.h"

struct menu_confirmation {
    struct Focal_Confirmation dialog;
    struct MenuOverlay overlay;
    FM_MenuId row;
    unsigned int focused;
    unsigned char started, asking, answered, accepted;
};

static void Focalized_MenuConfirmation_focused(void *context, unsigned int index)
{
    struct menu_confirmation *state = context;
    state->focused = index;
    Focalized_MenuObservation_question((int)state->overlay.presented, (int)index);
    Focalized_MenuObservation_optionText(index == 0 ? state->dialog.accept.utf8 :
                                                      state->dialog.cancel.utf8);
}

static void Focalized_MenuConfirmation_answered(void *context, int accepted, int dismissed)
{
    struct menu_confirmation *state = context;
    (void)dismissed;
    if (state->answered) return;
    state->answered = 1;
    state->accepted = (unsigned char)(accepted != 0);
    /* The question leaves the screen before its operation runs: stock's own
     * routines own the display the question was drawn on. */
    state->overlay.dismiss(state->overlay.context);
}

static void Focalized_MenuConfirmation_movedOut(void *context)
{
    struct menu_confirmation *state = context;
    if (state->accepted) {
        if (Focalized_menuQuestionAccepted(state->row)) {
            /* The operation ran: the menu closes with the question gone. */
            Focalized_MenuStack_requestClose();
            return;
        }
        /* Stock refused the accepted question: the list returns, and the
         * refusal is recorded rather than lost. */
        (void)FM_Log_write(Focalized_Confirmation_Refused, state->row, 0, 0, 0, 0);
    }
    state->overlay.dismissed(state->overlay.context);
}

static const struct Focal_ConfirmationDelegate Focalized_menuConfirmationDelegate = {
    .focused = Focalized_MenuConfirmation_focused,
    .answered = Focalized_MenuConfirmation_answered,
    .moved_out = Focalized_MenuConfirmation_movedOut,
};

void MenuConfirmation(const struct FM_MenuView *view)
{
    FOCAL_COMPONENT(MenuConfirmation) {
        struct menu_confirmation *state = FOCAL_STATE(struct menu_confirmation);
        const struct MenuOverlay *overlay = Focalized_MenuStack_overlay();
        if (!state || !view || !overlay) return;
        state->overlay = *overlay;
        if (!state->started) {
            state->started = 1;
            state->row = view->id;
            state->focused = 1;
            state->asking = Focalized_menuQuestion(view->id, &state->dialog);
            if (!state->asking) {
                /* Nothing presented yet to move out. */
                state->overlay.dismiss(state->overlay.context);
                state->overlay.dismissed(state->overlay.context);
                return;
            }
        }
        if (!state->asking) return;
        FOCAL_CONFIRMATION(
            .id = FOCAL_ID("confirmation").id,
            .dialog = &state->dialog,
            .delegate = &Focalized_menuConfirmationDelegate,
            .context = state,
            .focus = {.index = 1, .serial = 1},
            .anchor = state->overlay.anchor,
            .underneath = state->overlay.underneath,
            .presented = state->overlay.presented,
            .accent = FOCAL_ACCENT_BLUE,
        );
        Focalized_MenuObservation_question((int)state->overlay.presented, (int)state->focused);
        Focalized_MenuObservation_optionText(state->focused == 0 ? state->dialog.accept.utf8 :
                                                                   state->dialog.cancel.utf8);
    }
}
FM_MENU_VIEW(MenuConfirmation);
