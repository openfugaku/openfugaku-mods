/* Bottom sheet. */
#include "focal_sheet.h"
#include "focal_scroll_view.h"
#include "focal_transition.h"
#include "ui_internal.h"
#include "sheet_internal.h"

#define SHEET_DEPTH 4u
#define SHEET_PROJECTION_SECONDS 0.11f
#define SHEET_OVERSCROLL_SLOPE 0.20f
/* UISheetPresentationController's grabber, 36 by 5 points 5 below the top, at
 * the camera's scale. */
#define SHEET_GRABBER_WIDTH 48
#define SHEET_GRABBER_HEIGHT 6
#define SHEET_GRABBER_TOP 8
/* How long a rising sheet waits below the screen for its text's glyph
 * metrics before it rises with estimates. */
#define SHEET_ESTIMATE_WAIT_MS 1000.0

struct Focal_Sheet {
    struct Focal_Transition motion;
    struct Focal_SheetProps props;
    struct Focal_UI *ui;
    double rise_ms;
    uint32_t id, old_focus_layer, old_focus_element;
    float drag_start, drag_slop;
    uint8_t declared, target, active, tracking, in_scroll, scroll_at_top;
    uint8_t focus_owned, dismissed;
    /* Rising from hidden; held below the screen while its layout used
     * estimated text widths, which would reflow once the glyphs arrive. */
    uint8_t rising, held;
};
static struct Focal_Sheet *open_sheets[SHEET_DEPTH];
static unsigned int open_depth;

static float offset_for(const struct Focal_Sheet *sheet, unsigned int detent)
{
    return detent == FOCAL_SHEET_FULL ? 0.0f :
        detent == FOCAL_SHEET_MINIMIZED ? sheet->props.height - sheet->props.minimized_height :
        sheet->props.height;
}

/* Keep the transition's coordinate positive even above FULL. Its existing
 * navigation spring can then aim at each of the three sheet positions. */
static float position(const struct Focal_Sheet *sheet)
{
    return sheet->motion.offset - sheet->props.height;
}

static uint16_t layer_for(const struct Focal_Sheet *sheet)
{
    return Focal_Layer_find(sheet->ui->tree, sheet->id);
}

static int is_descendant(const struct Focal_LayerTree *tree, uint16_t child, uint16_t parent)
{
    while (child != FOCAL_LAYER_NONE && child < tree->count) {
        if (child == parent) return 1;
        child = tree->layers[child].model.parent;
    }
    return 0;
}

static void release_focus(struct Focal_Sheet *sheet)
{
    struct Focal_UI *ui = sheet->ui;
    if (!sheet->focus_owned) return;
    uint16_t focus = Focal_Layer_find(ui->tree, ui->focus_layer_id);
    if (ui->focus_layer_id == sheet->props.focus_id ||
        is_descendant(ui->tree, focus, layer_for(sheet)))
        Focal_focus(sheet->old_focus_layer, sheet->old_focus_element);
    sheet->focus_owned = 0;
}

static void take_focus(struct Focal_Sheet *sheet)
{
    if (!sheet->focus_owned && sheet->props.focus_id) {
        sheet->old_focus_layer = sheet->ui->focus_layer_id;
        sheet->old_focus_element = sheet->ui->focus_element;
        sheet->focus_owned = 1;
        Focal_focus(sheet->props.focus_id, sheet->props.focus_id);
    }
}

static void aim(struct Focal_Sheet *sheet, enum Focal_SheetDetent detent, int wait, double now_ms)
{
    float target = sheet->props.height + offset_for(sheet, detent);
    int changed = Focal_Transition_setNavigationTarget(&sheet->motion, 0, target);
    /* Moved by a finger's release or a tap: it starts at once. */
    if (changed && sheet->motion.moving && !wait) sheet->motion.begin_ms = now_ms;
    sheet->target = (uint8_t)detent;
    sheet->tracking = 0;
    if (detent == FOCAL_SHEET_HIDDEN) sheet->rising = sheet->held = 0;
    if (detent == FOCAL_SHEET_FULL) take_focus(sheet);
    else release_focus(sheet);
}

static void apply(struct Focal_Sheet *sheet)
{
    uint16_t layer = layer_for(sheet);
    if (layer != FOCAL_LAYER_NONE)
        Focal_Layer_setPosition(sheet->ui->tree, layer, 0.0f, position(sheet));
    if (sheet->props.on_position)
        sheet->props.on_position(sheet->props.context, sheet->ui->tree, position(sheet), sheet->props.height);
}

/* The owner's step: request a new detent's flight with the sheet bound to
 * it, follow a finger, or finish what the flight finished. Return nonzero
 * while a finger drags. */
static int step(struct Focal_Sheet *sheet, uint16_t owner, double now_ms)
{
    struct Focal_AnimationValue value;
    if (sheet->held) {
        /* Held below the screen until its glyphs arrive (a relayout places
         * it again) or the wait ends. */
        if (now_ms - sheet->rise_ms < SHEET_ESTIMATE_WAIT_MS) {
            Focal_startMotionAt(owner, sheet->rise_ms + SHEET_ESTIMATE_WAIT_MS);
            apply(sheet);
            return 0;
        }
        sheet->rising = sheet->held = 0;
    }
    sheet->motion.followed = sheet->props.on_position != 0;
    const int starts = sheet->motion.flight && sheet->motion.moving;
    const int dragging = Focal_Transition_step(&sheet->motion, owner, 0, now_ms);
    double due_ms;
    if (Focal_Transition_due(&sheet->motion, &due_ms)) Focal_startMotionAt(owner, due_ms);
    apply(sheet);
    if (starts && sheet->motion.flying)
        (void)Focal_animationBind(owner, 0, sheet->id, FOCAL_ANIMATE_POSITION_Y,
                                  -sheet->props.height, 1.0f, 1.0f, 0.0f);
    if (sheet->props.on_position && sheet->motion.flying &&
        Focal_animationValue(owner, 0, &value))
        sheet->props.on_position(sheet->props.context, sheet->ui->tree,
                                 value.value - sheet->props.height, sheet->props.height);
    if (!sheet->motion.moving && !dragging && sheet->target == FOCAL_SHEET_HIDDEN &&
        sheet->active) {
        sheet->active = 0;
        if (!sheet->dismissed) {
            sheet->dismissed = 1;
            Focal_relayout(sheet);
            if (sheet->props.on_dismissed) sheet->props.on_dismissed(sheet->props.context);
        }
    }
    return dragging;
}

static int move(void *state, uint16_t layer, double now_ms)
{
    (void)step(state, layer, now_ms);
    return 0;
}
static int place(void *state, uint16_t layer, double now_ms)
{
    struct Focal_Sheet *sheet = state;
    (void)step(sheet, layer, now_ms);
    return 0;
}
static void cleanup(void *state)
{
    release_focus(state);
}

static void request(struct Focal_Sheet *sheet, enum Focal_SheetDetent detent, double now_ms)
{
    if (detent != sheet->declared) {
        if (sheet->props.on_detent) sheet->props.on_detent(sheet->props.context, detent);
        Focal_relayout(sheet);
    }
    aim(sheet, detent, 0, now_ms);
}

static int touch_in_scroll(const struct Focal_Sheet *sheet, float x, float y,
                           struct Focal_ScrollMetrics *metrics)
{
    return sheet->props.scroll_id && Focal_ScrollView_metrics(sheet->props.scroll_id, metrics) &&
        x >= metrics->viewport.x && y >= metrics->viewport.y &&
        x < metrics->viewport.x + metrics->viewport.width &&
        y < metrics->viewport.y + metrics->viewport.height;
}

static int tap(void *context, const struct Focal_Gesture *gesture)
{
    struct Focal_Sheet *sheet = context;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) {
        struct Focal_ScrollMetrics metrics;
        return sheet->declared == FOCAL_SHEET_MINIMIZED &&
            gesture->local_y >= 0.0f && gesture->local_y < sheet->props.minimized_height &&
            !touch_in_scroll(sheet, gesture->start_x, gesture->start_y, &metrics);
    }
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) request(sheet, FOCAL_SHEET_FULL, gesture->time_ms);
    return 1;
}

static float dragged(const struct Focal_Sheet *sheet, float translation)
{
    float result = sheet->drag_start + translation;
    if (result < 0.0f) result *= SHEET_OVERSCROLL_SLOPE;
    return result;
}

enum Focal_SheetDetent Focal__Sheet_decision(float height, float minimized_height,
                                              float offset, float velocity)
{
    float projected = offset + velocity * SHEET_PROJECTION_SECONDS;
    float small = height - minimized_height;
    if (projected > small + minimized_height * 0.5f) return FOCAL_SHEET_HIDDEN;
    return projected > small * 0.5f ? FOCAL_SHEET_MINIMIZED : FOCAL_SHEET_FULL;
}

static int pan(void *context, const struct Focal_Gesture *gesture)
{
    struct Focal_Sheet *sheet = context;
    uint16_t layer = layer_for(sheet);
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE: {
        struct Focal_ScrollMetrics metrics;
        sheet->in_scroll = touch_in_scroll(sheet, gesture->start_x, gesture->start_y, &metrics);
        sheet->scroll_at_top = sheet->in_scroll && metrics.offset <= 0.0f;
        return sheet->active && (!sheet->in_scroll || sheet->scroll_at_top);
    }
    case FOCAL_GESTURE_SHOULD_BEGIN: {
        float x = gesture->translation_x, y = gesture->translation_y;
        if (x < 0) x = -x;
        if (y < 0) y = -y;
        if (y + 0.001f < x) return 0;
        if (sheet->in_scroll && gesture->translation_y < 0.0f &&
            sheet->declared == FOCAL_SHEET_FULL) return 0;
        return 1;
    }
    case FOCAL_GESTURE_BEGAN:
        sheet->drag_start = position(sheet);
        if (sheet->drag_start < 0.0f) sheet->drag_start /= SHEET_OVERSCROLL_SLOPE;
        sheet->drag_slop = (gesture->translation_y < 0.0f ? -1.0f : 1.0f) *
            sheet->ui->gestures.params->pan_threshold;
        sheet->tracking = 1;
        /* The recognizer has already removed touch slop. */
        /* Fall through. */
    case FOCAL_GESTURE_CHANGED:
        if (!sheet->tracking) return 0;
        Focal_Transition_drag(&sheet->motion,
            sheet->props.height + dragged(sheet, gesture->presented_y - sheet->drag_slop),
            gesture->velocity_y, gesture->time, gesture->time_ms);
        if (layer != FOCAL_LAYER_NONE) Focal_startMotion(layer);
        return 1;
    case FOCAL_GESTURE_ENDED:
    case FOCAL_GESTURE_CANCELED: {
        if (!sheet->tracking) return 1;
        Focal_Transition_finishTracking(&sheet->motion, gesture->time_ms);
        float offset = position(sheet);
        float velocity = gesture->phase == FOCAL_GESTURE_ENDED ? gesture->velocity_y : 0.0f;
        enum Focal_SheetDetent target = gesture->phase == FOCAL_GESTURE_CANCELED ?
            (enum Focal_SheetDetent)sheet->declared : Focal__Sheet_decision(sheet->props.height, sheet->props.minimized_height, offset, velocity);
        request(sheet, target, gesture->time_ms);
        if (layer != FOCAL_LAYER_NONE) Focal_startMotion(layer);
        return 1;
    }
    default: return 0;
    }
}

int Focal_Sheet_open(Clay_ElementId id, const struct Focal_SheetStyle *style,
                     const struct Focal_SheetProps *props)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_Sheet *sheet = 0;
    if (!ui) { Focal_contextError(); return 0; }
    if (!style || !props || props->height <= 0.0f || props->minimized_height < 0.0f ||
        props->minimized_height > props->height || props->detent > FOCAL_SHEET_FULL || open_depth == SHEET_DEPTH) {
        ui->error = 1; ui->error_name = "Focal_Sheet.props"; return 0;
    }
    FOCAL_COMPONENT(Sheet) { FOCAL_KEYED(id.id) { sheet = FOCAL_STATE(struct Focal_Sheet); } }
    if (!sheet) return 0;
    Focal_onCleanup(sheet, cleanup);
    sheet->ui = ui;
    sheet->id = id.id;
    sheet->props = *props;
    if (!sheet->motion.initialized) {
        (void)Focal_Transition_setNavigationTarget(&sheet->motion, 0, props->height * 2.0f);
        sheet->target = FOCAL_SHEET_HIDDEN;
        sheet->declared = FOCAL_SHEET_HIDDEN;
    }
    if (props->detent != sheet->declared || (!sheet->tracking && props->detent != sheet->target)) {
        if (sheet->declared == FOCAL_SHEET_HIDDEN && props->detent != FOCAL_SHEET_HIDDEN &&
            position(sheet) >= props->height) {
            sheet->rising = 1;
            sheet->rise_ms = Focal_nowMs();
        }
        sheet->declared = props->detent;
        if (props->detent != FOCAL_SHEET_HIDDEN) { sheet->active = 1; sheet->dismissed = 0; }
        aim(sheet, (enum Focal_SheetDetent)props->detent, 1, 0);
    }
    if (!sheet->active) return 0;
    Clay_Dimensions size = Focal_screenSize();
    Focal_LayerLayout_openInline(id);
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layer = true, .interactive = true,
        .layout = {.sizing = {CLAY_SIZING_FIXED(size.width - 2.0f * style->inset),
                              CLAY_SIZING_FIXED(props->height)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM, .padding = style->padding},
        .backgroundColor = style->background, .cornerRadius = style->corner_radius,
        .border = style->border,
        .floating = {.zIndex = style->z, .offset = {style->inset, 0},
                     .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_BOTTOM,
                                      .parent = CLAY_ATTACH_POINT_LEFT_BOTTOM},
                     .attachTo = CLAY_ATTACH_TO_ROOT}});
    open_sheets[open_depth++] = sheet;
    if (style->grabber.a > 0.0f) {
        CLAY(FOCAL_ID("grabber-band"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
            .padding = {.top = SHEET_GRABBER_TOP}, .childAlignment = {.x = CLAY_ALIGN_X_CENTER}}}) {
            CLAY(FOCAL_ID("grabber"), {.layout = {.sizing = {CLAY_SIZING_FIXED(SHEET_GRABBER_WIDTH),
                                                             CLAY_SIZING_FIXED(SHEET_GRABBER_HEIGHT)}},
                .backgroundColor = style->grabber,
                .cornerRadius = CLAY_CORNER_RADIUS(SHEET_GRABBER_HEIGHT / 2)}) {}
        }
    }
    return 1;
}

void Focal_Sheet_close(void)
{
    if (!open_depth) return;
    struct Focal_Sheet *sheet = open_sheets[--open_depth];
    Clay__CloseElement();
    Focal_LayerLayout_closeInline();
    if (sheet->rising) {
        sheet->held = Focal_measureEstimated() &&
            Focal_nowMs() - sheet->rise_ms < SHEET_ESTIMATE_WAIT_MS;
        if (!sheet->held) sheet->rising = 0;
    }
    /* Motion lays out again only as it ends hidden (step). */
    /* NOLINTNEXTLINE(custom-focal-motion-relayout) */
    Focal_own(sheet->id, 0, move, place, sheet);
    (void)Focal_Gesture_attach(sheet->id, FOCAL_GESTURE_TAP, 0, tap, sheet);
    (void)Focal_Gesture_attach(sheet->id, FOCAL_GESTURE_PAN,
                               FOCAL_GESTURE_ANCESTOR_PAN_FIRST, pan, sheet);
}
