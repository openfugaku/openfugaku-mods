/* Presentations; the contract is in include/focal_presentation.h. */
#include "focal_presentation.h"
#include "ui_internal.h"

#include <string.h>

/* The toolkit's state for one presentation, keyed by its scrim's element id.
 * Its fields are private to this file. */
struct Focal_PresentationState {
    struct Focal_PresentationRecord *record;
    struct Focal_UI *ui;
    uint32_t id;  /* the scrim's element id; the others derive from it */
    uint8_t phase; /* enum Focal_PresentationPhase */
    struct Focal_Transition transition;
    /* The focus to give back when dismissed. */
    uint32_t focus_layer_id, focus_element;
    /* Presenting cancels the gesture in progress, after the pass. */
    uint8_t cancel_gesture;
    /* The dismiss pan's BACK is in flight: a dismissal keeps its release. */
    uint8_t releasing;
    /* The small pass values needed by motion, input, cleanup, and queries. */
    struct Focal_PushStyle push;
    uint32_t underneath_id, dismiss_focus_id;
    uint8_t cubic_bezier;
    float bezier[4];
    struct Focal_PresentationFade underneath_fade;
    float closed_offset;
    uint16_t duration_ms;
    uint8_t dismiss_direction, observation_kind;
    void (*on_dismiss)(void *context);
    void (*on_dismissed)(void *context);
    void *context;
    Clay_Vector2 panel_offset;
    Clay_Dimensions panel_size;
};

/* The state record under the scrim's id: the push state tools read and the
 * presentation it belongs to. */
struct Focal_PresentationRecord {
    struct Focal_PushRecord push;
    struct Focal_PresentationState *presentation;
    uint32_t id;
};

/* Presentations alive at once; running out is an error, never a shared
 * record. */
#define PRESENTATION_POOL 4u
static struct Focal_PresentationState presentations[PRESENTATION_POOL] FOCAL_BULK_TABLE(presentations);

static void cleanup(void *state);
static struct Focal_PresentationState *presentation_at(uint32_t id, int create);

const struct Focal_PushState *Focal__Presentation_pushStateAt(uint32_t id)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) return 0;
    struct Focal_PresentationState *p = presentation_at(id, 0);
    if (!p || !p->record || !Focal__recordOf(ui, p->record)) return 0;
    return p->record->push.magic == FOCAL_PUSH_RECORD_MAGIC ?
        &p->record->push.state : 0;
}

#define OPEN_DEPTH 2
struct declaration {
    struct Focal_PresentationState *presentation;
    const struct Focal_PresentationStyle *style;
    const struct Focal_PresentationProps *props;
    int anchored;
};
static struct declaration open_presentations[OPEN_DEPTH];
static unsigned int open_depth;

static uint16_t find(const struct Focal_UI *ui, uint32_t id)
{
    return id ? Focal_Layer_find(ui->tree, id) : FOCAL_LAYER_NONE;
}

static int in_subtree(const struct Focal_LayerTree *tree, uint16_t index, uint16_t root)
{
    while (index < tree->count && root != FOCAL_LAYER_NONE) {
        if (index == root) return 1;
        index = tree->layers[index].model.parent;
    }
    return 0;
}

static int showing(const struct Focal_PresentationState *p)
{
    return p->phase == FOCAL_PRESENTATION_PRESENTING ||
        p->phase == FOCAL_PRESENTATION_TRACKING;
}

/* Aim the panel at open or dismissed. A flight that starts begins at the
 * frame showing it (Focal_Transition_flight). */
static void aim(struct Focal_UI *ui, struct Focal_PresentationState *p,
                uint16_t duration_ms, float closed_offset, int open)
{
    if (ui->reduced_motion) p->transition.initialized = 0;
    (void)(duration_ms ? (p->cubic_bezier ?
        Focal_Transition_setBezierTarget(&p->transition, open, closed_offset,
            duration_ms, p->bezier[0], p->bezier[1], p->bezier[2], p->bezier[3]) :
        Focal_Transition_setTarget(&p->transition, open, closed_offset, duration_ms)) :
        Focal_Transition_setNavigationTarget(&p->transition, open,
                                                closed_offset));
}

static void take_focus(struct Focal_UI *ui, uint32_t focus_id)
{
    (void)ui;
    if (focus_id) Focal_focus(focus_id, focus_id);
}

static void present(struct Focal_UI *ui, struct Focal_PresentationState *p,
                    const struct Focal_PresentationStyle *style,
                    const struct Focal_PresentationProps *props)
{
    p->cubic_bezier = style->cubic_bezier;
    for (unsigned int i = 0; i < 4u; ++i) p->bezier[i] = style->bezier[i];
    p->underneath_fade = style->underneath_fade;
    if (p->phase == FOCAL_PRESENTATION_HIDDEN) {
        /* Begin fully dismissed. */
        p->transition.initialized = 0;
        aim(ui, p, style->duration_ms, props->closed_offset, 0);
    }
    /* A dismissal in motion gave focus back already; take it again. */
    p->focus_layer_id = ui->focus_layer_id;
    p->focus_element = ui->focus_element;
    aim(ui, p, style->duration_ms, props->closed_offset, 1);
    p->phase = FOCAL_PRESENTATION_PRESENTING;
    take_focus(ui, props->focus_id);
    p->cancel_gesture = 1;
}

/* Give focus back, when it is still the presentation's. */
static void return_focus(struct Focal_UI *ui, struct Focal_PresentationState *p)
{
    uint16_t focused = find(ui, ui->focus_layer_id);
    if (ui->focus_layer_id != p->dismiss_focus_id &&
        !in_subtree(ui->tree, focused, find(ui, Focal_Presentation_panelID(p->id))))
        return;
    Focal_focus(p->focus_layer_id, p->focus_element);
}

/* Begin moving out; a released dismiss pan keeps its release spring. */
static void dismiss(struct Focal_UI *ui, struct Focal_PresentationState *p, int released)
{
    if (!showing(p)) return;
    return_focus(ui, p);
    if (!released) aim(ui, p, p->duration_ms, p->closed_offset, 0);
    p->phase = FOCAL_PRESENTATION_DISMISSING;
}

/* The app is asked to dismiss, and the dismissal starts at once, so that
 * keys before the next layout no longer reach the content. A declaration
 * that still presents presents again. */
static void request_dismiss(struct Focal_UI *ui, struct Focal_PresentationState *p, int released)
{
    if (!p->on_dismiss) return;
    p->on_dismiss(p->context);
    dismiss(ui, p, released);
}

static void declare_change(struct Focal_UI *ui, struct Focal_PresentationState *p,
                           const struct Focal_PresentationStyle *style,
                           const struct Focal_PresentationProps *props)
{
    if (props->presented) {
        if (!showing(p)) {
            present(ui, p, style, props);
        } else if (p->transition.moving && p->transition.flight &&
                   props->closed_offset != p->transition.closed &&
                   p->phase == FOCAL_PRESENTATION_PRESENTING) {
            /* Measured again before it was seen: start from the new edge. */
            p->transition.initialized = 0;
            aim(ui, p, style->duration_ms, props->closed_offset, 0);
            aim(ui, p, style->duration_ms, props->closed_offset, 1);
        }
    } else if (showing(p)) {
        dismiss(ui, p, 0);
    }
}

/* ---- Motion ------------------------------------------------------------ */

static struct Focal_PushLayers layers_of(struct Focal_UI *ui,
                                         const struct Focal_PresentationState *p)
{
    return (struct Focal_PushLayers){
        find(ui, p->underneath_id), find(ui, Focal_Presentation_panelID(p->id)),
        find(ui, Focal_Presentation_shadowID(p->id)), find(ui, Focal_Presentation_scrimID(p->id))};
}

static int fades(const struct Focal_PresentationState *p)
{
    return p->underneath_fade.open_ms || p->underneath_fade.close_ms;
}

static struct Focal_PushLayers apply(struct Focal_UI *ui, struct Focal_PresentationState *p,
                                     int moving)
{
    struct Focal_LayerTree *tree = ui->tree;
    struct Focal_PushLayers layers = layers_of(ui, p);
    const float progress = Focal_Transition_progress(&p->transition);
    struct Focal_PushValues values = Focal_PushValues(&p->push, progress,
        p->transition.closed, tree->layers[0].model.height);
    Focal_pushApply(tree, &layers, &values);
    if (fades(p) && layers.underneath != FOCAL_LAYER_NONE && !p->transition.dragging)
        Focal_Layer_setOpacity(tree, layers.underneath, p->transition.target_open ? 0.0f : 1.0f);
    if (p->record)
        Focal_pushObserve(&p->record->push.state, tree, &layers, p->observation_kind,
                            moving || p->transition.dragging, progress, &values);
    return layers;
}

/* Out: the next layout no longer declares it. */
static void dismissed(struct Focal_UI *ui, struct Focal_PresentationState *p)
{
    const uint16_t underneath = find(ui, p->underneath_id);
    if (fades(p) && underneath != FOCAL_LAYER_NONE)
        Focal_Layer_setOpacity(ui->tree, underneath, 1.0f);
    p->phase = FOCAL_PRESENTATION_HIDDEN;
    if (p->record) Focal_relayout(p->record);
    if (p->on_dismissed) p->on_dismissed(p->context);
}

/* The page underneath fades out as it opens and back as it closes, on the
 * owner's second channel: on from where a fade under way has it, else from
 * `shown`. */
static void fade_underneath(struct Focal_PresentationState *p, uint16_t owner,
                            const struct Focal_PushLayers *layers, float shown)
{
    struct Focal_AnimationValue under_way;
    const struct Focal_PresentationFade *fade = &p->underneath_fade;
    const int open = p->transition.target_open;
    struct Focal_Flight flight;
    memset(&flight, 0, sizeof flight);
    if (layers->underneath == FOCAL_LAYER_NONE) return;
    flight.curve = Focal_Curve_timed(open ? fade->open_ms : fade->close_ms, FOCAL_EASE_LINEAR);
    flight.target = open ? 0.0f : 1.0f;
    flight.flags = FOCAL_FLIGHT_AT_PRESENTATION;
    if (!Focal_animationValue(owner, 1, &under_way)) {
        flight.value = shown;
        flight.flags |= FOCAL_FLIGHT_SET_VALUE;
    }
    flight.delay_ms = open ? 0.0f : fade->close_delay_ms;
    if (Focal_animate(owner, 1, &flight)) return;
    (void)Focal_animationBind(owner, 1, p->ui->tree->layers[layers->underneath].model.id,
                              FOCAL_ANIMATE_OPACITY, 0.0f, 1.0f, 0.0f, 1.0f);
}

/* The owner's step: request a new target's flight with its layers bound,
 * follow a finger, or finish what its flight finished. The draw moves the
 * panel in between. Return nonzero while a finger drags. */
static int step(struct Focal_UI *ui, struct Focal_PresentationState *p, uint16_t owner,
                double now_ms)
{
    struct Focal_Transition *transition = &p->transition;
    int dragging = 0;
    const int starts = transition->flight && transition->moving;
    if (ui->reduced_motion && !transition->dragging) {
        if (transition->flying) Focal_animationRemove(owner, 0);
        transition->moving = transition->flying = transition->flight = 0;
    } else {
        double due_ms;
        dragging = Focal_Transition_step(transition, owner, 0, now_ms);
        if (Focal_Transition_due(transition, &due_ms)) Focal_startMotionAt(owner, due_ms);
    }
    /* At rest exactly where it was headed: a sheet's page underneath gets
     * back its full scale and place. */
    if (!transition->moving && !dragging) transition->offset = transition->target;
    const uint16_t underneath = find(ui, p->underneath_id);
    const float underneath_shown = underneath != FOCAL_LAYER_NONE ?
        ui->tree->layers[underneath].model.opacity : 1.0f;
    const struct Focal_PushLayers layers = apply(ui, p, transition->moving);
    if (starts && transition->flying) {
        Focal_pushBind(owner, 0, ui->tree, &layers, &p->push, transition->closed,
                       ui->tree->layers[0].model.height);
        if (fades(p)) fade_underneath(p, owner, &layers, underneath_shown);
    }
    if (!transition->moving && !dragging) {
        if (fades(p)) Focal_animationRemove(owner, 1);
        if (p->phase == FOCAL_PRESENTATION_DISMISSING) dismissed(ui, p);
    }
    return dragging;
}

void Focal_Presentation_settle(uint32_t id)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return; }
    struct Focal_PresentationState *p = presentation_at(id, 0);
    if (!p) return;
    if (p->phase != FOCAL_PRESENTATION_DISMISSING) return;
    const uint16_t panel = find(ui, Focal_Presentation_panelID(p->id));
    (void)Focal_Transition_setTarget(&p->transition, 0, p->transition.closed, 0);
    p->transition.offset = p->transition.closed;
    p->transition.moving = p->transition.flight = p->transition.flying = 0;
    if (panel != FOCAL_LAYER_NONE) {
        Focal_animationRemove(panel, 0);
        Focal_animationRemove(panel, 1);
    }
    apply(ui, p, 0);
    dismissed(ui, p);
}

int Focal_Presentation_declaredAt(uint32_t id)
{
    return presentation_at(id, 0) != 0;
}

const struct Focal_Transition *Focal_Presentation_motion(uint32_t id)
{
    const struct Focal_PresentationState *p = presentation_at(id, 0);
    return p ? &p->transition : 0;
}

static int move(void *state, uint16_t layer, double now_ms)
{
    struct Focal_UI *ui = Focal_current();

    (void)step(ui, state, layer, now_ms);
    return 0;
}

static int place(void *state, uint16_t panel, double now_ms)
{
    struct Focal_UI *ui = Focal_current();

    struct Focal_PresentationState *p = state;
    /* Outside the pass: canceled recognizers' actions may lay out. */
    if (p->cancel_gesture) {
        p->cancel_gesture = 0;
        Focal_Gesture_cancel();
    }
    (void)step(ui, p, panel, now_ms);
    return 0;
}

/* ---- Input ------------------------------------------------------------- */

/* Modal: every key reaching the presentation stops here, except the app's
 * own keys (FOCAL_KEY), which its root decides. */
static int respond(void *state, uint16_t layer,
                   const struct Focal_Event *event)
{
    struct Focal_UI *ui = Focal_current();

    struct Focal_PresentationState *p = state;
    (void)layer;
    if (event->kind == FOCAL_KEY) return 0;
    if (!showing(p)) return 1;
    if (event->kind == FOCAL_BACK ||
        (event->kind == FOCAL_MOVE && event->direction == p->dismiss_direction))
        request_dismiss(ui, p, p->releasing);
    return 1;
}

/* Taps on the scrim, the panel and the anchor dismiss. */
static int tap(void *context, const struct Focal_Gesture *gesture) {
    struct Focal_UI *ui = Focal_current();
    struct Focal_PresentationState *p = context;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return showing(p);
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) request_dismiss(ui, p, 0);
    return 1;
}

/* The dismiss pan on the panel. */
static int dismiss_pan(void *context, const struct Focal_Gesture *gesture) {
    struct Focal_UI *ui = Focal_current();
    struct Focal_PresentationState *p = context;
    uint16_t panel = find(ui, Focal_Presentation_panelID(p->id));
    int result;
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE:
        return p->phase == FOCAL_PRESENTATION_PRESENTING &&
            Focal_TransitionPan_receives(gesture);
    case FOCAL_GESTURE_SHOULD_BEGIN:
        return Focal_TransitionPan_begins(gesture);
    case FOCAL_GESTURE_BEGAN:
    case FOCAL_GESTURE_CHANGED:
        if (!gesture->sample_count) return 1;
        if (p->phase == FOCAL_PRESENTATION_PRESENTING) {
            p->phase = FOCAL_PRESENTATION_TRACKING;
            Focal_Transition_catch(&p->transition, panel, 0);
        }
        if (p->phase != FOCAL_PRESENTATION_TRACKING) return 0;
        (void)Focal_TransitionPan(&p->transition, gesture);
        if (panel != FOCAL_LAYER_NONE) Focal_startMotion(panel);
        return 1;
    case FOCAL_GESTURE_ENDED:
    case FOCAL_GESTURE_CANCELED:
        if (p->phase != FOCAL_PRESENTATION_TRACKING) return 1;
        result = Focal_TransitionPan(&p->transition, gesture);
        p->phase = FOCAL_PRESENTATION_PRESENTING;
        if (result == FOCAL_TRANSITION_CLOSING) {
            /* Completing the pan is BACK, through the focused chain: the
             * app's BACK policy decides. Kept presented, it springs back. */
            struct Focal_Event back = {.kind = FOCAL_BACK, .time_ms = gesture->time_ms};
            p->releasing = 1;
            (void)Focal_dispatch(ui, &back);
            p->releasing = 0;
            if (showing(p))
                Focal_Transition_release(&p->transition, 1, gesture->velocity_x,
                                         gesture->time_ms);
        }
        if (panel != FOCAL_LAYER_NONE) (void)step(ui, p, panel, gesture->time_ms);
        if (panel != FOCAL_LAYER_NONE) Focal_startMotion(panel);
        return 1;
    default:
        return 0;
    }
}

/* ---- Declaration ------------------------------------------------------- */

/* Release a presentation the declaring pass no longer declares. Gone
 * mid-motion, the page underneath gets back its place and scale. */
static void cleanup(void *state)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_PresentationRecord *record = state;
    struct Focal_PresentationState *p = record->presentation;
    if (ui && p && showing(p)) {
        uint16_t underneath = find(ui, p->underneath_id);
        if (underneath != FOCAL_LAYER_NONE) {
            const struct Focal_PushLayers layers = {underneath, FOCAL_LAYER_NONE,
                FOCAL_LAYER_NONE, FOCAL_LAYER_NONE};
            const struct Focal_PushValues values = Focal_PushValues(&p->push, 0.0f,
                p->transition.closed, ui->tree->layers[0].model.height);
            Focal_pushApply(ui->tree, &layers, &values);
            if (fades(p)) Focal_Layer_setOpacity(ui->tree, underneath, 1.0f);
        }
        return_focus(ui, p);
    }
    if (p) {
        p->phase = FOCAL_PRESENTATION_HIDDEN;
        *p = (struct Focal_PresentationState){0};
    }
    record->presentation = 0;
    record->id = 0;
}

static struct Focal_PresentationState *presentation_at(uint32_t id, int create)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    for (unsigned int i = 0; i < PRESENTATION_POOL; ++i)
        if (presentations[i].ui == ui && presentations[i].id == id)
            return &presentations[i];
    if (!create) return 0;
    struct Focal_PresentationState *free_slot = 0;
    for (unsigned int i = 0; i < PRESENTATION_POOL; ++i) {
        struct Focal_PresentationState *p = &presentations[i];
        if (!free_slot && !p->id) free_slot = p;
    }
    if (!free_slot) { ui->error = 1; ui->error_name = "Focal_Presentation.full"; return 0; }
    *free_slot = (struct Focal_PresentationState){0};
    free_slot->id = id;
    free_slot->ui = ui;
    struct Focal_PresentationRecord *record = 0;
    FOCAL_COMPONENT(PresentationRecord) {
        FOCAL_KEYED(id) {
            record = FOCAL_STATE(struct Focal_PresentationRecord);
        }
    }
    if (!record) {
        *free_slot = (struct Focal_PresentationState){0};
        return 0;
    }
    free_slot->record = record;
    record->presentation = free_slot;
    record->id = id;
    record->push.magic = FOCAL_PUSH_RECORD_MAGIC;
    Focal_onCleanup(record, cleanup);
    return free_slot;
}

/* Whether the element the panel attaches to is laid out. A row that left
 * the screen, or a page that was popped beneath the panel, leaves the
 * panel centered on the screen instead of failing the layout. */
static int anchor_shown(const struct Focal_PresentationProps *props)
{
    return props->attach_to &&
        Clay_GetElementData((Clay_ElementId){.id = props->attach_to}).found;
}

static Clay_FloatingElementConfig floating(const struct Focal_PresentationProps *props,
                                           int anchored, Clay_Vector2 offset, int16_t z)
{
    if (props->attach_to && !anchored && !props->attach_to_root)
        return (Clay_FloatingElementConfig){
            .zIndex = z,
            .attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_CENTER,
                             .parent = CLAY_ATTACH_POINT_CENTER_CENTER},
            .attachTo = CLAY_ATTACH_TO_ROOT,
        };
    return (Clay_FloatingElementConfig){
        .parentId = props->attach_to,
        .offset = offset,
        .zIndex = z,
        .attachPoints = props->attach,
        .attachTo = props->attach_to_root ? CLAY_ATTACH_TO_ROOT :
            props->attach_to ? CLAY_ATTACH_TO_ELEMENT_WITH_ID : CLAY_ATTACH_TO_PARENT,
    };
}

int Focal_Presentation_open(Clay_ElementId id,
                             const struct Focal_PresentationStyle *style,
                             const struct Focal_PresentationProps *props)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    if (open_depth >= OPEN_DEPTH) {
        ui->error = 1;
        ui->error_name = "Focal_Presentation.nesting";
        return 0;
    }
    struct Focal_PresentationState *p = presentation_at(id.id, 1);
    if (!p) return 0;
    const int16_t z = style->z;
    p->push = style->push;
    p->underneath_id = props->underneath_id;
    p->dismiss_focus_id = props->focus_id;
    p->closed_offset = props->closed_offset;
    p->duration_ms = style->duration_ms;
    p->dismiss_direction = props->dismiss_direction;
    p->observation_kind = props->observation_kind;
    p->on_dismiss = props->on_dismiss;
    p->on_dismissed = props->on_dismissed;
    p->context = props->context;
    p->panel_offset = props->panel_offset;
    p->panel_size = props->panel_size;
    declare_change(ui, p, style, props);
    if (p->phase == FOCAL_PRESENTATION_HIDDEN) return 0;

    /* The scrim's layer opacity follows the panel. */
    FOCAL_LAYER(id,
        .backgroundColor = style->scrim_color,
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .interactive = true,
        .floating = {.zIndex = z,
                     .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_TOP,
                                      .parent = CLAY_ATTACH_POINT_LEFT_TOP},
                     .attachTo = props->attach_to_root ? CLAY_ATTACH_TO_ROOT :
                         CLAY_ATTACH_TO_PARENT}) {}
    /* The shadow has the panel's box, beneath it, and slides with it. A
     * panel that fits its content draws its shadow itself, from the bounds
     * this layout gives it. */
    const int fits = props->panel_size.height <= 0.0f;
    const int anchored = anchor_shown(props);
    if (style->shadow && !fits)
        FOCAL_LAYER((Clay_ElementId){.id = Focal_Presentation_shadowID(p->id)},
            .layout = {.sizing = {CLAY_SIZING_FIXED(props->panel_size.width),
                                  CLAY_SIZING_FIXED(props->panel_size.height)}},
            .custom = {.customData = (void *)style->shadow},
            .floating = floating(props, anchored, props->panel_offset, (int16_t)(z + 1))) {}
    Focal_LayerLayout_openInline((Clay_ElementId){.id = Focal_Presentation_panelID(p->id)});
    /* Attached to the root, the panel leaves the layer that declares it as
     * its scrim and shadow do, and stays above them. */
    Focal_LayerLayout_configureInline((Clay_ElementDeclaration){
        .layer = true,
        .interactive = true,
        .layout = {.sizing = {CLAY_SIZING_FIXED(props->panel_size.width),
                              fits ? CLAY_SIZING_FIT(0) :
                                  CLAY_SIZING_FIXED(props->panel_size.height)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM,
                   .padding = props->panel_padding},
        .custom = {.customData = fits ? (void *)style->shadow : 0},
        .backgroundColor = props->panel_background,
        .border = props->panel_border,
        .floating = floating(props, anchored, props->panel_offset, (int16_t)(z + 2))});
    if (open_depth < OPEN_DEPTH)
        open_presentations[open_depth] = (struct declaration){p, style, props,
            anchored || !props->attach_to || props->attach_to_root};
    ++open_depth;
    return 1;
}

void Focal_Presentation_close(void)
{
    struct Focal_UI *ui = Focal_current();
    struct declaration declaration = open_depth && open_depth <= OPEN_DEPTH ?
        open_presentations[open_depth - 1] : (struct declaration){0};
    struct Focal_PresentationState *p = declaration.presentation;
    const struct Focal_PresentationStyle *style = declaration.style;
    const struct Focal_PresentationProps *props = declaration.props;
    /* The anchor is the panel's: it moves with the panel, and touches on it
     * reach the panel's recognizers. Its offset, given from the panel's
     * parent, becomes one from the same point of the panel. */
    if (p && props->anchor_size.width > 0.0f && declaration.anchored)
        FOCAL_LAYER((Clay_ElementId){.id = Focal_Presentation_anchorID(p->id)},
            .interactive = true,
            .layout = {.sizing = {CLAY_SIZING_FIXED(props->anchor_size.width),
                                  CLAY_SIZING_FIXED(props->anchor_size.height)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .floating = {
                .offset = {props->anchor_offset.x - props->panel_offset.x,
                           props->anchor_offset.y - props->panel_offset.y},
                .zIndex = (int16_t)(style->z + 3),
                .attachPoints = {.element = props->attach.element,
                                 .parent = props->attach.element},
                .attachTo = CLAY_ATTACH_TO_PARENT}) {
            if (props->anchor) props->anchor(props->anchor_props);
        }
    Clay__CloseElement();
    Focal_LayerLayout_closeInline();
    if (open_depth) --open_depth;
    if (!p || !ui) return;
    uint32_t panel = Focal_Presentation_panelID(p->id);
    const uint32_t anchor = Focal_Presentation_anchorID(p->id);
    const int has_anchor = props->anchor_size.width > 0.0f;
    /* Motion lays out again only as it ends dismissed (dismissed). */
    /* NOLINTNEXTLINE(custom-focal-motion-relayout) */
    Focal_own(panel, respond, move, place, p);
    Focal_own(Focal_Presentation_scrimID(p->id), respond, 0, 0, p);
    if (!props->ignore_tap_dismiss) {
        (void)Focal_Gesture_attach(Focal_Presentation_scrimID(p->id), FOCAL_GESTURE_TAP, 0, tap, p);
        (void)Focal_Gesture_attach(panel, FOCAL_GESTURE_TAP, 0, tap, p);
    }
    if (has_anchor && !props->ignore_tap_dismiss) {
        Focal_own(anchor, respond, 0, 0, p);
        (void)Focal_Gesture_attach(anchor, FOCAL_GESTURE_TAP, 0, tap, p);
    }
    uint16_t edge = Focal_Gesture_attach(panel, FOCAL_GESTURE_EDGE_PAN, 0, dismiss_pan, p);
    uint16_t pan = Focal_Gesture_attach(panel, FOCAL_GESTURE_PAN, 0, dismiss_pan, p);
    if (pan != FOCAL_GESTURE_NONE && edge != FOCAL_GESTURE_NONE)
        Focal_Gesture_requireFailure(pan, edge);
    /* A nested pass may have advanced the pass count since open; mark the
     * record again so the enclosing pass keeps it. */
    if (p->record) {
        struct Focal_Record *record = Focal__recordOf(ui, p->record);
        if (record) {
            record->seen_pass = ui->layout.passes;
            if (ui->layout.running < ui->tree->count) {
                record->layer = ui->layout.running;
                record->layer_id = ui->tree->layers[ui->layout.running].model.id;
            }
        }
    }
}

int Focal_Presentation_panelBounds(uint32_t id,
                                      Clay_BoundingBox *bounds)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    const struct Focal_PresentationState *p = presentation_at(id, 0);
    *bounds = (Clay_BoundingBox){0};
    if (!p) return 0;
    *bounds = (Clay_BoundingBox){p->panel_offset.x, p->panel_offset.y,
                               p->panel_size.width, p->panel_size.height};
    return 1;
}
