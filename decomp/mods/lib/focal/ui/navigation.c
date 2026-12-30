/* The navigation stack; the contract is in include/focal_navigation.h. */
#include "focal_navigation.h"
#include "ui_internal.h"
#include "navigation_internal.h"

#include <string.h>

static uint32_t page_id(const struct Focal_NavigationState *navigation)
{
    return Focal_childID(navigation->id, 1);
}

static uint32_t scrim_id(const struct Focal_NavigationState *navigation)
{
    return Focal_childID(navigation->id, 2);
}

static uint32_t shadow_id(const struct Focal_NavigationState *navigation)
{
    return Focal_childID(navigation->id, 3);
}

static int popping(const struct Focal_NavigationState *navigation)
{
    return navigation->phase == FOCAL_NAVIGATION_POPPING ||
        navigation->phase == FOCAL_NAVIGATION_BACKING;
}

/* Z order inside the container: pages underneath below the scrim, the front
 * page's shadow and the live page; a leaving page and its scrim and shadow
 * above the live page's own floating content. */
#define Z_UNDERNEATH (-8)
#define Z_REPLACED (-3)
#define Z_SCRIM (-2)
#define Z_SHADOW (-1)
#define Z_LEAVING 102

/* The state record under the container's id: the push state tools read and
 * who to clean up. */
struct Focal_NavigationRecord {
    struct Focal_PushRecord push;
    struct Focal_NavigationState navigation;
};

static struct Focal_NavigationState *navigation_at(struct Focal_UI *ui, uint32_t id)
{
    if (!ui || !id) return 0;
    for (struct Focal_NavigationState *state = ui->navigation; state; state = state->next)
        if (state->id == id) return state;
    return 0;
}

const struct Focal_PushState *Focal__Navigation_pushStateAt(uint32_t id)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_NavigationState *navigation = navigation_at(ui, id);
    struct Focal_NavigationRecord *record = navigation ? navigation->record : 0;
    return record && Focal__recordOf(ui, record) &&
        record->push.magic == FOCAL_PUSH_RECORD_MAGIC ? &record->push.state : 0;
}

/* Navigation declarations whose content is open, innermost last. */
#define OPEN_DEPTH 2
static struct Focal_NavigationState *open_stacks[OPEN_DEPTH];
static unsigned int open_depth;

static uint16_t find(const struct Focal_UI *ui, uint32_t id)
{
    return id ? Focal_Layer_find(ui->tree, id) : FOCAL_LAYER_NONE;
}

static int in_subtree(const struct Focal_LayerTree *tree, uint16_t index, uint16_t root)
{
    while (index < tree->count) {
        if (index == root) return 1;
        index = tree->layers[index].model.parent;
    }
    return 0;
}

static unsigned int subtree_layers(const struct Focal_LayerTree *tree, uint16_t root)
{
    unsigned int count = 0;
    for (uint16_t index = 0; index < tree->count; ++index)
        count += tree->layers[index].model.id && in_subtree(tree, index, root);
    return count;
}

static void set_hidden(struct Focal_LayerTree *tree, uint16_t index, int hidden)
{
    if (index == FOCAL_LAYER_NONE) return;
    uint16_t flags = tree->layers[index].model.flags;
    uint16_t wanted = hidden ? (uint16_t)(flags | FOCAL_LAYER_HIDDEN) :
        (uint16_t)(flags & ~FOCAL_LAYER_HIDDEN);
    if (wanted != flags) Focal_Layer_setFlags(tree, index, wanted);
}

static struct Focal_NavigationPage *page_for(struct Focal_NavigationState *navigation,
                                               uint32_t depth)
{
    return &navigation->pages[(depth - 1u) % FOCAL_NAVIGATION_RETAINED];
}

/* The page kept for `depth`, or 0. */
static struct Focal_NavigationPage *kept(struct Focal_NavigationState *navigation,
                                           uint32_t depth)
{
    struct Focal_NavigationPage *page;
    if (!depth) return 0;
    page = page_for(navigation, depth);
    return Focal_Retained_held(&page->retained) && page->depth == depth ? page : 0;
}

/* The deepest page kept under the live one, or 0. */
static struct Focal_NavigationPage *top_kept(struct Focal_NavigationState *navigation)
{
    struct Focal_NavigationPage *top = 0;
    for (unsigned int i = 0; i < FOCAL_NAVIGATION_RETAINED; ++i) {
        struct Focal_NavigationPage *page = &navigation->pages[i];
        if (Focal_Retained_held(&page->retained) && page->depth < navigation->depth &&
            (!top || page->depth > top->depth))
            top = page;
    }
    return top;
}

static void dispose_page(struct Focal_NavigationState *navigation,
                         struct Focal_NavigationPage *page)
{
    Focal_Retained_dispose(&page->retained, navigation->saved);
    page->depth = page->focus_layer_id = page->focus_element = 0;
}

static void dispose_leaving(struct Focal_NavigationState *navigation)
{
    Focal_Retained_dispose(&navigation->leaving, navigation->saved);
    navigation->replacing = navigation->retire_replaced = 0;
}

/* The width the pages slide across. */
static float slide_width(const struct Focal_UI *ui, uint16_t page)
{
    return page != FOCAL_LAYER_NONE && ui->tree->layers[page].model.width > 0.0f ?
        ui->tree->layers[page].model.width : ui->tree->layers[0].model.width;
}

/* Whether the focused layer lies in the subtree at `root`. */
static int focus_inside(const struct Focal_UI *ui, uint16_t root)
{
    uint16_t focused = find(ui, ui->focus_layer_id);
    return focused != FOCAL_LAYER_NONE && in_subtree(ui->tree, focused, root);
}

/* Keep the pages underneath within the style's layer limit once `adding`
 * more join them: the shallowest go first. */
static void keep_budget(struct Focal_NavigationState *navigation,
                        unsigned int adding)
{
    if (!navigation->style.retained_layers) return;
    for (;;) {
        unsigned int held = adding;
        struct Focal_NavigationPage *shallowest = 0;
        for (unsigned int i = 0; i < FOCAL_NAVIGATION_RETAINED; ++i) {
            struct Focal_NavigationPage *page = &navigation->pages[i];
            if (!Focal_Retained_held(&page->retained)) continue;
            held += page->retained.count;
            if (!shallowest || page->depth < shallowest->depth) shallowest = page;
        }
        if (held <= navigation->style.retained_layers || !shallowest) return;
        dispose_page(navigation, shallowest);
    }
}

static void start_slide(struct Focal_UI *ui, struct Focal_NavigationState *navigation,
                        int open, float width, int from_closed)
{
    (void)ui;
    /* From the other end; a stack first declared deep starts open. */
    if (from_closed || !navigation->transition.initialized) {
        navigation->transition.initialized = 0;
        (void)Focal_Transition_setNavigationTarget(&navigation->transition, !open, width);
    }
    (void)Focal_Transition_setNavigationTarget(&navigation->transition, open, width);
}

/* A deeper declaration, or the same depth with another key: the live page
 * goes underneath (or, replaced, is kept until the push ends) and the new
 * page slides in. */
static void push(struct Focal_UI *ui, struct Focal_NavigationState *navigation, uint16_t live,
                 int replace, int instant)
{
    struct Focal_Retained *target;
    uint32_t retained_id;
    uint32_t focus_layer_id = ui->focus_layer_id, focus_element = ui->focus_element;
    int had_focus;
    dispose_leaving(navigation);
    if (live == FOCAL_LAYER_NONE) return;
    Focal__trimLazyLists(ui, live);
    had_focus = focus_inside(ui, live);
    if (replace) {
        target = &navigation->leaving;
        retained_id = Focal_childID(navigation->id, 4);
    } else {
        struct Focal_NavigationPage *page = page_for(navigation, navigation->depth);
        if (Focal_Retained_held(&page->retained)) dispose_page(navigation, page);
        keep_budget(navigation, subtree_layers(ui->tree, live));
        target = &page->retained;
        retained_id = Focal_childID(navigation->id, 16u + navigation->depth);
        page->depth = navigation->depth;
        page->focus_layer_id = had_focus ? focus_layer_id : 0;
        page->focus_element = had_focus ? focus_element : 0;
    }
    if (!Focal_retain(target, navigation->saved, live, retained_id)) {
        if (!replace) page_for(navigation, navigation->depth)->depth = 0;
        ui->error = 1;
        ui->error_name = "Focal_retain";
        navigation->phase = FOCAL_NAVIGATION_REST;
        return;
    }
    navigation->replacing = navigation->retire_replaced = (uint8_t)replace;
    /* The new page's first focusable component takes focus. */
    if (had_focus) Focal_restoreFocus(0, 0);
    if (instant) {
        if (replace) dispose_leaving(navigation);
        navigation->phase = FOCAL_NAVIGATION_REST;
        return;
    }
    start_slide(ui, navigation, 1, slide_width(ui, live), 1);
    navigation->phase = FOCAL_NAVIGATION_PUSHING;
}

/* A shallower declaration: the live page leaves above the page kept for
 * `depth`, which is live again. */
static void pop(struct Focal_UI *ui, struct Focal_NavigationState *navigation, uint16_t live,
                uint32_t depth, int instant)
{
    const int released = navigation->phase == FOCAL_NAVIGATION_BACKING;
    float width = slide_width(ui, live);
    int had_focus = live != FOCAL_LAYER_NONE && focus_inside(ui, live);
    struct Focal_NavigationPage *page;
    dispose_leaving(navigation);
    if (live != FOCAL_LAYER_NONE) {
        uint32_t retained_id = Focal_childID(navigation->id, 4);
        Focal__trimLazyLists(ui, live);
        if (Focal_retain(&navigation->leaving, navigation->saved, live, retained_id))
            Focal__retireSubtreeRecords(ui, retained_id);
        else {
            ui->error = 1;
            ui->error_name = "Focal_Navigation.leaving";
        }
    }
    page = kept(navigation, depth);
    if (page) {
        uint32_t focus_layer_id = page->focus_layer_id, focus_element = page->focus_element;
        page->depth = 0;
        if (Focal_Retained_restore(&page->retained, navigation->saved) &&
            had_focus && focus_layer_id)
            Focal_restoreFocus(focus_layer_id, focus_element);
        else if (had_focus)
            Focal_restoreFocus(0, 0);
    } else if (had_focus) {
        Focal_restoreFocus(0, 0);
    }
    /* Pages between the two depths were never shown again. */
    for (unsigned int i = 0; i < FOCAL_NAVIGATION_RETAINED; ++i)
        if (Focal_Retained_held(&navigation->pages[i].retained) &&
            navigation->pages[i].depth >= depth)
            dispose_page(navigation, &navigation->pages[i]);
    if (instant) dispose_leaving(navigation);
    if (!Focal_Retained_held(&navigation->leaving)) {
        navigation->phase = FOCAL_NAVIGATION_REST;
        return;
    }
    /* A released back pan keeps its release spring. */
    if (!released) start_slide(ui, navigation, 0, width, 0);
    navigation->phase = FOCAL_NAVIGATION_POPPING;
}

/* Compare the declaration with the last one before declaring content. */
static void declare_change(struct Focal_UI *ui, struct Focal_NavigationState *navigation,
                           enum Focal_NavigationKind previous)
{
    const int instant = ui->reduced_motion || previous == FOCAL_NAVIGATION_COVER ||
                        navigation->style.kind == FOCAL_NAVIGATION_COVER;
    uint32_t depth = navigation->props.depth ? navigation->props.depth : 1u;
    uint32_t key = navigation->props.page_key;
    if (navigation->depth && navigation->saved) {
        const int replace = depth == navigation->depth && key != navigation->page_key;
        const int pushes = depth > navigation->depth || replace;
        /* A touch on the page ends with it. Its recognizers go when the page
         * is renamed below, so what they move hears of it now. */
        if (pushes) Focal_Gesture_cancel();
        const uint16_t live = find(ui, page_id(navigation));
        if (pushes) push(ui, navigation, live, replace, instant);
        else if (depth < navigation->depth) pop(ui, navigation, live, depth, instant);
    }
    navigation->depth = depth;
    navigation->page_key = key;
}

/* The layers values apply to. */
static struct Focal_PushLayers layers_of(const struct Focal_UI *ui,
                                          const struct Focal_NavigationState *navigation)
{
    struct Focal_NavigationState *n = (struct Focal_NavigationState *)navigation;
    struct Focal_PushLayers layers = {FOCAL_LAYER_NONE, FOCAL_LAYER_NONE, FOCAL_LAYER_NONE,
                                        FOCAL_LAYER_NONE, 0};
    uint16_t live = find(ui, page_id(navigation));
    layers.scrim = find(ui, scrim_id(navigation));
    layers.shadow = find(ui, shadow_id(navigation));
    if (Focal_Retained_held(&navigation->leaving) && !navigation->replacing) {
        layers.front = find(ui, navigation->leaving.id);
        layers.underneath = live;
    } else {
        const struct Focal_NavigationPage *page = top_kept(n);
        layers.front = live;
        layers.underneath = Focal_Retained_held(&navigation->leaving) ?
            find(ui, navigation->leaving.id) : page ? find(ui, page->retained.id) : FOCAL_LAYER_NONE;
    }
    /* Black over an opaque page is that page with its colors darkened: the
     * page carries the scrim, and no full-screen layer blends over it. A page
     * holding something that cannot be darkened so keeps the black layer. */
    const volatile uint32_t *undimmed = ui->layout.hooks.undimmed_drawers;
    if (navigation->phase != FOCAL_NAVIGATION_REST && layers.underneath != FOCAL_LAYER_NONE &&
        Focal_Layer_canDim(ui->tree, layers.underneath, undimmed ? *undimmed : UINT32_MAX)) {
        layers.scrim = layers.underneath;
        layers.scrim_dims = 1;
    }
    return layers;
}

/* The page keeps its own colors unless it is the one the push darkens. */
static void undim(struct Focal_LayerTree *tree, uint16_t index, const struct Focal_PushLayers *layers)
{
    if (index != FOCAL_LAYER_NONE && (!layers->scrim_dims || index != layers->scrim))
        Focal_Layer_setDim(tree, index, 0.0f);
}

/* Set the layers for the transition's offset: what moves is shown, the rest
 * of the stack is hidden. */
static struct Focal_PushLayers apply(struct Focal_UI *ui, struct Focal_NavigationState *navigation,
                                     int moving, int observe)
{
    struct Focal_LayerTree *tree = ui->tree;
    struct Focal_PushLayers layers = layers_of(ui, navigation);
    const int active = navigation->phase != FOCAL_NAVIGATION_REST;
    const float progress = Focal_Transition_progress(&navigation->transition);
    struct Focal_PushValues values = Focal_PushValues(&navigation->style.push,
        active ? progress : 1.0f, navigation->transition.closed, tree->layers[0].model.height);
    for (unsigned int i = 0; i < FOCAL_NAVIGATION_RETAINED; ++i) {
        const struct Focal_Retained *page = &navigation->pages[i].retained;
        uint16_t index = Focal_Retained_held(page) ? find(ui, page->id) : FOCAL_LAYER_NONE;
        set_hidden(tree, index, !active || index != layers.underneath);
        undim(tree, index, &layers);
    }
    undim(tree, find(ui, page_id(navigation)), &layers);
    if (Focal_Retained_held(&navigation->leaving)) {
        set_hidden(tree, find(ui, navigation->leaving.id), 0);
        undim(tree, find(ui, navigation->leaving.id), &layers);
    }
    set_hidden(tree, find(ui, scrim_id(navigation)), !active || layers.scrim_dims);
    set_hidden(tree, layers.shadow, !active);
    Focal_pushApply(tree, &layers, &values);
    struct Focal_NavigationRecord *record = navigation->record;
    if (observe && record)
        Focal_pushObserve(&record->push.state, tree, &layers,
                            FOCAL_PUSH_PAGE, moving,
                            active ? progress : 1.0f, &values);
    return layers;
}

/* The motion ended. */
static void settle(struct Focal_NavigationState *navigation)
{
    switch (navigation->phase) {
    case FOCAL_NAVIGATION_BACKING:
        if (!Focal_Retained_held(&navigation->leaving) || navigation->replacing) {
            /* The app did not pop: the page comes back. */
            (void)Focal_Transition_setNavigationTarget(&navigation->transition, 1,
                                                          navigation->transition.closed);
            navigation->phase = FOCAL_NAVIGATION_RETURNING;
            return;
        }
        /* fall through */
    case FOCAL_NAVIGATION_PUSHING:
    case FOCAL_NAVIGATION_POPPING:
        dispose_leaving(navigation);
        /* fall through */
    default:
        navigation->phase = FOCAL_NAVIGATION_REST;
        /* What the pages declare at rest (geometry tools read, decorations
         * a moving page leaves out) is laid out again. */
        if (navigation->record) Focal_relayout(navigation->record);
    }
}

/* The owner's step: request a new target's flight with its layers bound,
 * follow a finger, or end the motion its flight finished. The draw moves
 * the pages in between. Return nonzero while a finger drags. */
static int step(struct Focal_UI *ui, struct Focal_NavigationState *navigation, uint16_t owner,
                double now_ms)
{
    struct Focal_Transition *transition = &navigation->transition;
    if (ui->reduced_motion && !transition->dragging) {
        if (transition->flying) Focal_animationRemove(owner, 0);
        transition->offset = transition->target;
        transition->moving = transition->flying = transition->flight = 0;
        settle(navigation);
        apply(ui, navigation, 0, 0);
        return transition->moving;
    }
    const int starts = transition->flight && transition->moving;
    const int dragging = Focal_Transition_step(transition, owner, 0, now_ms);
    double due_ms;
    if (Focal_Transition_due(transition, &due_ms)) Focal_startMotionAt(owner, due_ms);
    const struct Focal_PushLayers layers = apply(ui, navigation, transition->moving || dragging, 1);
    /* A flight drives the pages it started with, and the leaving page a pop
     * renames. */
    if (transition->flying &&
        (starts || memcmp(&layers, &navigation->bound, sizeof layers) != 0)) {
        Focal_pushBind(owner, 0, ui->tree, &layers, &navigation->style.push, transition->closed,
                       ui->tree->layers[0].model.height);
        navigation->bound = layers;
    }
    if (!dragging && !transition->moving && navigation->phase != FOCAL_NAVIGATION_REST) {
        /* The draw showed the last frame before its flight was reported
         * finished: the underlay and scrim go now. */
        settle(navigation);
        if (transition->flight) return step(ui, navigation, owner, now_ms);
        apply(ui, navigation, 0, 0);
    }
    return dragging;
}

static int move(void *state, uint16_t layer, double now_ms)
{
    struct Focal_UI *ui = Focal_current();

    (void)step(ui, state, layer, now_ms);
    return 0;
}

static int place(void *state, uint16_t layer, double now_ms)
{
    struct Focal_UI *ui = Focal_current();

    struct Focal_NavigationState *navigation = state;
    if (navigation->phase == FOCAL_NAVIGATION_REST) {
        apply(ui, navigation, 0, 0);
        return 0;
    }
    (void)step(ui, navigation, layer, now_ms);
    return 0;
}

/* ---- The back pan ------------------------------------------------------ */

static int can_go_back(struct Focal_NavigationState *navigation)
{
    return navigation->props.on_back &&
        navigation->style.kind == FOCAL_NAVIGATION_STACK &&
        navigation->depth > 1u &&
        kept(navigation, navigation->depth - 1u) &&
        !popping(navigation) &&
        !(Focal_Retained_held(&navigation->leaving) && navigation->replacing);
}

/* Native navigation's BEGAN updates kinetic history before the page moves;
 * CHANGED publishes positions (nav_edge_100_0_1000_0_stats). Presentations
 * publish their first drag sample through the shared transition tracker. */
static void track_back_pan(struct Focal_Transition *transition,
                            const struct Focal_Gesture *gesture)
{
    if (gesture->phase != FOCAL_GESTURE_BEGAN) {
        (void)Focal_TransitionPan(transition, gesture);
        return;
    }
    const float origin = gesture->x - gesture->translation_x;
    for (unsigned int i = 0; i < gesture->sample_count; ++i) {
        const struct Focal_TouchSample *sample = &gesture->samples[i];
        Focal_Transition_drag(transition, sample->x - origin, sample->velocity_x,
                               sample->time, 0.0);
    }
}

static int back_pan(void *context, const struct Focal_Gesture *gesture) {
    struct Focal_UI *ui = Focal_current();
    struct Focal_NavigationState *navigation = context;
    uint16_t container = find(ui, navigation->id);
    int result;
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE:
        return can_go_back(navigation) && Focal_TransitionPan_receives(gesture);
    case FOCAL_GESTURE_SHOULD_BEGIN:
        return Focal_TransitionPan_begins(gesture);
    case FOCAL_GESTURE_BEGAN:
    case FOCAL_GESTURE_CHANGED:
        if (!gesture->sample_count) return 1;
        if (navigation->phase == FOCAL_NAVIGATION_TRACKING) {
            track_back_pan(&navigation->transition, gesture);
            if (container != FOCAL_LAYER_NONE) Focal_startMotion(container);
            return 1;
        }
        if (!can_go_back(navigation)) return 0;
        if (!(navigation->transition.closed > 0.0f)) {
            /* A stack declared deep from the start has no slide yet. */
            navigation->transition.initialized = 0;
            (void)Focal_Transition_setNavigationTarget(
                &navigation->transition, 1, slide_width(ui, find(ui, page_id(navigation))));
        }
        navigation->phase = FOCAL_NAVIGATION_TRACKING;
        Focal_Transition_catch(&navigation->transition, container, 0);
        track_back_pan(&navigation->transition, gesture);
        if (container != FOCAL_LAYER_NONE) Focal_startMotion(container);
        return 1;
    case FOCAL_GESTURE_ENDED:
    case FOCAL_GESTURE_CANCELED:
        if (navigation->phase != FOCAL_NAVIGATION_TRACKING) return 1;
        result = Focal_TransitionPan(&navigation->transition, gesture);
        navigation->phase = result == FOCAL_TRANSITION_CLOSING ?
            FOCAL_NAVIGATION_BACKING : FOCAL_NAVIGATION_RETURNING;
        if (container != FOCAL_LAYER_NONE) (void)step(ui, navigation, container, gesture->time_ms);
        if (container != FOCAL_LAYER_NONE) Focal_startMotion(container);
        if (result == FOCAL_TRANSITION_CLOSING && navigation->props.on_back)
            navigation->props.on_back(navigation->props.context);
        return 1;
    default:
        return 0;
    }
}

/* ---- Declaration ------------------------------------------------------- */

static void cleanup(void *state)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_NavigationRecord *record = state;
    struct Focal_NavigationState *navigation = &record->navigation;
    struct Focal_NavigationState **link = &ui->navigation;
    while (*link && *link != navigation) link = &(*link)->next;
    if (*link) *link = navigation->next;
    for (unsigned int i = 0; i < FOCAL_NAVIGATION_RETAINED; ++i)
        dispose_page(navigation, &navigation->pages[i]);
    dispose_leaving(navigation);
    ui->release(navigation->saved);
}

static void declare_scrim_and_shadow(const struct Focal_NavigationState *navigation, int16_t z)
{
    FOCAL_LAYER((Clay_ElementId){.id = scrim_id(navigation)},
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .backgroundColor = {0, 0, 0, 255},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = z}) {}
    if (navigation->style.shadow)
        FOCAL_LAYER((Clay_ElementId){.id = shadow_id(navigation)},
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = (int16_t)(z + 1)},
            .custom = {.customData = (void *)navigation->style.shadow}) {}
}

static int leaving_above(const struct Focal_NavigationState *navigation)
{
    return Focal_Retained_held(&navigation->leaving) && !navigation->replacing;
}

static struct Focal_NavigationState *current_navigation(uint32_t id)
{
    return navigation_at(Focal_current(), id);
}

uint32_t Focal_Navigation_pageID(uint32_t id)
{
    const struct Focal_NavigationState *navigation = current_navigation(id);
    return navigation ? page_id(navigation) : 0;
}

uint32_t Focal_Navigation_scrimID(uint32_t id)
{
    const struct Focal_NavigationState *navigation = current_navigation(id);
    return navigation ? scrim_id(navigation) : 0;
}

uint32_t Focal_Navigation_shadowID(uint32_t id)
{
    const struct Focal_NavigationState *navigation = current_navigation(id);
    return navigation ? shadow_id(navigation) : 0;
}

uint32_t Focal_Navigation_depth(uint32_t id)
{
    const struct Focal_NavigationState *navigation = current_navigation(id);
    return navigation ? navigation->depth : 0;
}

uint32_t Focal_Navigation_containerID(uint32_t id)
{
    const struct Focal_NavigationState *navigation = current_navigation(id);
    return navigation ? navigation->id : 0;
}

enum Focal_NavigationPhase Focal_Navigation_phase(uint32_t id)
{
    const struct Focal_NavigationState *navigation = current_navigation(id);
    return navigation ? (enum Focal_NavigationPhase)navigation->phase : FOCAL_NAVIGATION_REST;
}

const struct Focal_Transition *Focal_Navigation_motion(uint32_t id)
{
    const struct Focal_NavigationState *navigation = current_navigation(id);
    return navigation ? &navigation->transition : 0;
}

uint32_t Focal_Navigation_leavingID(uint32_t id)
{
    const struct Focal_NavigationState *navigation = current_navigation(id);
    return navigation ? navigation->leaving.id : 0;
}

uint32_t Focal_Navigation_retainedID(uint32_t id, unsigned int slot)
{
    const struct Focal_NavigationState *navigation = current_navigation(id);
    return navigation && slot < FOCAL_NAVIGATION_RETAINED ?
        navigation->pages[slot].retained.id : 0;
}

unsigned int Focal_Navigation_retainedLayers(uint32_t id, unsigned int slot)
{
    const struct Focal_NavigationState *navigation = current_navigation(id);
    return navigation && slot < FOCAL_NAVIGATION_RETAINED ?
        navigation->pages[slot].retained.count : 0;
}

int Focal_Navigation_popping(uint32_t id)
{
    const struct Focal_NavigationState *navigation = current_navigation(id);
    return navigation ? popping(navigation) : 0;
}

int Focal_Navigation_open(Clay_ElementId element, const struct Focal_NavigationStyle *style,
                          const struct Focal_NavigationProps *props)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    const uint32_t id = element.id;
    if (open_depth >= OPEN_DEPTH) {
        ui->error = 1;
        ui->error_name = "Focal_Navigation.nesting";
        return 0;
    }
    struct Focal_NavigationRecord *record = 0;
    FOCAL_COMPONENT(NavigationRecord) {
        FOCAL_KEYED(id) {
            record = FOCAL_STATE(struct Focal_NavigationRecord);
        }
    }
    if (!record) return 0;
    struct Focal_NavigationState *navigation = &record->navigation;
    if (!navigation->saved) {
        const unsigned int capacity = ui->tree->capacity;
        const unsigned int bytes = capacity * (unsigned int)sizeof *navigation->saved;
        navigation->saved = ui->allocate(bytes);
        if (!navigation->saved) {
            ui->error = 1;
            ui->error_name = "Focal_Navigation.saved";
            return 0;
        }
        memset(navigation->saved, 0, bytes);
        navigation->saved_capacity = capacity;
        navigation->id = id;
        navigation->record = record;
        navigation->next = ui->navigation;
        ui->navigation = navigation;
        record->push.magic = FOCAL_PUSH_RECORD_MAGIC;
        Focal_onCleanup(record, cleanup);
    }
    const enum Focal_NavigationKind previous = navigation->style.kind;
    navigation->style = *style;
    navigation->props = *props;
    declare_change(ui, navigation, previous);

    Focal_LayerLayout_openInline(element);
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layer = true,
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}});
    for (unsigned int i = 0; i < FOCAL_NAVIGATION_RETAINED; ++i) {
        const struct Focal_NavigationPage *page = &navigation->pages[i];
        if (Focal_Retained_held(&page->retained))
            Focal_Retained_declare(&page->retained,
                (int16_t)(Z_UNDERNEATH - (int16_t)(navigation->depth - page->depth)));
    }
    if (Focal_Retained_held(&navigation->leaving) && navigation->replacing)
        Focal_Retained_declare(&navigation->leaving, Z_REPLACED);
    if (!leaving_above(navigation)) declare_scrim_and_shadow(navigation, Z_SCRIM);
    /* The live page. Clay sorts floating content globally: at zero, the
     * page's own floating content follows its background. */
    Focal_LayerLayout_openInline((Clay_ElementId){.id = page_id(navigation)});
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layer = true,
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .backgroundColor = navigation->style.page_background,
        .interactive = true,
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = 0}});
    if (can_go_back(navigation)) {
        uint32_t page = page_id(navigation);
        uint16_t edge = Focal_Gesture_attach(page, FOCAL_GESTURE_EDGE_PAN, 0,
                                              back_pan, navigation);
        uint16_t pan = Focal_Gesture_attach(page, FOCAL_GESTURE_PAN, 0,
                                             back_pan, navigation);
        if (pan != FOCAL_GESTURE_NONE && edge != FOCAL_GESTURE_NONE)
            Focal_Gesture_requireFailure(pan, edge);
    }
    open_stacks[open_depth] = navigation;
    ++open_depth;
    return 1;
}

void Focal_Navigation_close(void)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_NavigationState *navigation = open_depth && open_depth <= OPEN_DEPTH ?
        open_stacks[open_depth - 1] : 0;
    Clay__CloseElement();
    Focal_LayerLayout_closeInline();
    /* A replacement may transfer focus to a matching control in the new
     * declaration. Retire its predecessor as soon as that pass ends. */
    if (navigation && navigation->retire_replaced) {
        navigation->retire_replaced = 0;
        Focal__retireSubtreeRecords(ui, navigation->leaving.id);
    }
    if (navigation && leaving_above(navigation)) {
        declare_scrim_and_shadow(navigation, Z_LEAVING - 2);
        Focal_Retained_declare(&navigation->leaving, Z_LEAVING);
    }
    Clay__CloseElement();
    Focal_LayerLayout_closeInline();
    if (open_depth) --open_depth;
    /* Motion lays out again only as it comes to rest (settle). */
    /* NOLINTNEXTLINE(custom-focal-motion-relayout) */
    if (ui && navigation) Focal_own(navigation->id, 0, move, place, navigation);
    /* A nested pass may have advanced the pass count since open; declare the
     * record again so the enclosing pass keeps it. */
    if (ui && navigation && navigation->record) {
        struct Focal_Record *record = Focal__recordOf(ui, navigation->record);
        if (record) {
            record->seen_pass = ui->layout.passes;
            if (ui->layout.running < ui->tree->count) {
                record->layer = ui->layout.running;
                record->layer_id = ui->tree->layers[ui->layout.running].model.id;
            }
        }
    }
}
