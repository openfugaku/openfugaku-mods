/* Controls; the contract is in include/focal_control.h. */
#include "focal_control.h"
#include "ui_internal.h"

/* The control's component state is FOCAL_STATE. The toolkit's list of them
 * lets the mechanism's focus calls find a declared control by element id. */
struct Focal_Control {
    struct Focal_ControlProps props;
    uint32_t id;
    uint32_t return_layer, return_element;
    uint8_t focus_taken;
    struct Focal_Control *next; /* in Focal_UI.controls */
};

struct control_request {
    uint32_t id, return_layer, return_element;
    uint8_t used, focus_taken;
};

static struct control_request requests[FOCAL_WAITING_EVENTS];

static struct Focal_Control *control_find(uint32_t id)
{
    const struct Focal_UI *ui = Focal_current();
    struct Focal_Control *control = ui ? ui->controls : 0;
    while (control && control->id != id) control = control->next;
    return control;
}

static void control_unregister(struct Focal_Control *control)
{
    struct Focal_Control **link = &Focal_current()->controls;
    while (*link && *link != control) link = &(*link)->next;
    if (*link) *link = control->next;
}

/* The control declared last is first: an id finds that one. */
static void control_register(struct Focal_Control *control)
{
    struct Focal_UI *ui = Focal_current();
    control_unregister(control);
    control->next = ui->controls;
    ui->controls = control;
}

static struct control_request *request_for(uint32_t id, int create)
{
    struct control_request *free_request = 0;
    for (unsigned int i = 0; i < FOCAL_WAITING_EVENTS; ++i) {
        struct control_request *request = &requests[i];
        if (request->used && request->id == id) return request;
        if (!request->used && !free_request) free_request = request;
    }
    if (!create || !free_request) return 0;
    *free_request = (struct control_request){.id = id, .used = 1};
    return free_request;
}

static void control_cleanup(void *state)
{
    control_unregister(state);
}

/* Every key is the control's: it is modal. */
static int respond(void *state, uint16_t layer,
                   const struct Focal_Event *event)
{
    struct Focal_UI *ui = Focal_current();

    const struct Focal_ControlProps *p = &((struct Focal_Control *)state)->props;
    (void)ui;
    (void)layer;
    switch (event->kind) {
    case FOCAL_MOVE:
        if (event->direction == FOCAL_LEFT || event->direction == FOCAL_RIGHT) {
            if (p->on_move) p->on_move(p->context, event->direction == FOCAL_LEFT ? -1 : 1);
        } else if (p->on_step) {
            p->on_step(p->context, event->direction == FOCAL_UP ? 1 : -1, 0);
        }
        return 1;
    case FOCAL_ADJUST:
        if (p->on_step && p->dial_steps && event->amount)
            p->on_step(p->context, event->amount * p->dial_steps, 1);
        return 1;
    case FOCAL_ACTIVATE:
        if (p->on_accept) p->on_accept(p->context);
        return 1;
    case FOCAL_BACK:
        if (p->on_cancel) p->on_cancel(p->context);
        return 1;
    case FOCAL_KEY:
        return p->on_key ? p->on_key(p->context, event->key) : 0;
    default:
        return 0;
    }
}

static int tap(void *state, const struct Focal_Gesture *gesture) {
    struct Focal_UI *ui = Focal_current();
    const struct Focal_ControlProps *p = &((struct Focal_Control *)state)->props;
    (void)ui;
    if (!gesture->element || !p->on_tap) return 0;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) p->on_tap(p->context, gesture->element);
    return 1;
}

struct Focal_Control *Focal_Control_open(Clay_ElementId id,
                                           const struct Focal_ControlProps *props,
                                           Clay_LayoutConfig layout)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_Control *control = 0;
    if (ui) {
        FOCAL_COMPONENT(Control) {
            FOCAL_KEYED(id.id) {
                control = FOCAL_STATE(struct Focal_Control);
                if (control) {
                    const struct Focal_Control *previous = control_find(id.id);
                    if (previous && previous != control && !control->focus_taken &&
                        (!ui->focus_layer_id || ui->focus_layer_id == id.id) &&
                        Focal__recordOf(ui, previous)) {
                        control->return_layer = previous->return_layer;
                        control->return_element = previous->return_element;
                        control->focus_taken = previous->focus_taken;
                    }
                    control->props = *props;
                    control->id = id.id;
                    control_register(control);
                    Focal_onCleanup(control, control_cleanup);
                    struct control_request *request = request_for(id.id, 0);
                    if (request) {
                        if (request->focus_taken &&
                            (!control->focus_taken || ui->focus_layer_id != id.id)) {
                            control->return_layer = request->return_layer;
                            control->return_element = request->return_element;
                            control->focus_taken = 1;
                        }
                        *request = (struct control_request){0};
                    }
                }
            }
        }
    }
    Focal_LayerLayout_openInline(id);
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){.layer = true, .layout = layout});
    if (ui && control) {
        Focal_own(id.id, respond, 0, 0, control);
        if (props->on_tap)
            (void)Focal_Gesture_attach(id.id, FOCAL_GESTURE_TAP, 0, tap, control);
        if (!ui->focus_element) Focal_focus(id.id, id.id);
    }
    return control;
}

void Focal_Control_close(void)
{
    Clay__CloseElement();
    Focal_LayerLayout_closeInline();
}

void Focal_Control_prepare(uint32_t id)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    struct control_request *request = request_for(id, 1);
    if (!request) { ui->error = 1; ui->error_name = "Focal_Control.full"; return; }
    struct Focal_Control *control = control_find(id);
    if (control && control->focus_taken) {
        request->return_layer = control->return_layer;
        request->return_element = control->return_element;
        request->focus_taken = 1;
    }
    if (control) control_unregister(control);
}

int Focal_Control_prepared(uint32_t id)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    const struct control_request *request = request_for(id, 0);
    return control_find(id) != 0 || request != 0;
}

void Focal_Control_takeFocus(uint32_t id)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    struct Focal_Control *control = control_find(id);
    struct control_request *request = request_for(id, !control);
    if (!control && !request) { ui->error = 1; ui->error_name = "Focal_Control.full"; return; }
    if (control && (!control->focus_taken || ui->focus_layer_id != id)) {
        control->return_layer = ui->focus_layer_id;
        control->return_element = ui->focus_element;
        control->focus_taken = 1;
    }
    if (request && (!request->focus_taken || ui->focus_layer_id != id)) {
        request->return_layer = ui->focus_layer_id;
        request->return_element = ui->focus_element;
        request->focus_taken = 1;
    }
    /* A control shown again before it went keeps the focus it returns to. */
    Focal_focus(id, id);
}

void Focal_Control_returnFocus(uint32_t id)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    struct Focal_Control *control = control_find(id);
    struct control_request *request = request_for(id, 0);
    if (!control && !request) return;
    if (!control && request) {
        if (request->focus_taken && (ui->focus_layer_id == id || !ui->focus_layer_id))
            Focal_restoreFocus(request->return_layer, request->return_element);
        *request = (struct control_request){0};
        return;
    }
    if (control->focus_taken && (ui->focus_layer_id == id || !ui->focus_layer_id))
        Focal_restoreFocus(control->return_layer, control->return_element);
    control->focus_taken = 0;
    control->return_layer = control->return_element = 0;
}
