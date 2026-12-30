/* Focus groups; the contract is in include/focal_focus.h. */
#include "focal_focus.h"
#include "ui_internal.h"

#include <string.h>

struct box {
    float x0, y0, x1, y1; /* screen pixels */
};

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

static int respond(void *state, uint16_t layer,
                   const struct Focal_Event *event);

/* The group owning layer `index`, or 0. */
static struct Focal_FocusGroup *group_at(const struct Focal_UI *ui, uint16_t index)
{
    const struct Focal_Owner *owner;
    if (index == FOCAL_LAYER_NONE || index >= ui->tree->count) return 0;
    owner = &ui->owners[index];
    return owner->id == ui->tree->layers[index].model.id && owner->respond == respond ?
        owner->state : 0;
}

/* ---- Members ----------------------------------------------------------- */

struct visit {
    uint32_t element;      /* the member wanted, or 0 for every member */
    uint32_t first;        /* the first member seen */
    uint8_t found;
    struct box box;
    /* For a search: the box moved from, the direction, the best so far. */
    const struct box *from;
    uint32_t from_element;
    int direction, wrap, best_tier;
    float best_score;
    uint32_t best;
    /* For an order step: the member stepped from, and the members declared
     * just before and after it, and last. */
    uint32_t order_from, previous, next, last;
    uint8_t passed;
    /* For a touch: the point, and the member under it. */
    const float *point;
    uint32_t at;
    struct box at_box;
    /* For a span: the focused member's box, the axis, and the nearest edges
     * of the members before and after it along the axis. */
    const struct box *span;
    int horizontal;
    float before, after;
};

static float center(const struct box *box, int vertical)
{
    return vertical ? (box->y0 + box->y1) * 0.5f : (box->x0 + box->x1) * 0.5f;
}

/* Score a candidate for a move: nearest along the direction, then nearest
 * across it; a wrap prefers the farthest back along it. Members in line
 * with the one moved from (overlapping it across the move) come before
 * those beside that line, as on tvOS: LEFT and RIGHT stay in a row while it
 * has members that way. Ties go to the member declared first. */
static void consider(struct visit *visit, uint32_t element, const struct box *box)
{
    const int vertical = visit->direction == FOCAL_UP || visit->direction == FOCAL_DOWN;
    const float sign = visit->direction == FOCAL_DOWN || visit->direction == FOCAL_RIGHT ?
        1.0f : -1.0f;
    const float overlap = vertical ?
        (box->x1 < visit->from->x1 ? box->x1 : visit->from->x1) -
            (box->x0 > visit->from->x0 ? box->x0 : visit->from->x0) :
        (box->y1 < visit->from->y1 ? box->y1 : visit->from->y1) -
            (box->y0 > visit->from->y0 ? box->y0 : visit->from->y0);
    const int tier = overlap > 0.5f ? 0 : 1;
    float along, across, score;
    if (element == visit->from_element) return;
    along = sign * (center(box, vertical) - center(visit->from, vertical));
    across = center(box, !vertical) - center(visit->from, !vertical);
    if (across < 0.0f) across = -across;
    /* A wrap goes back along the move's axis, never sideways. */
    if (visit->wrap) {
        if (along >= -0.5f) return;
        score = sign * center(box, vertical) + 2.0f * across;
    }
    else if (along > 0.5f) {
        score = along + 2.0f * across;
    }
    else return;
    if (!visit->best || tier < visit->best_tier ||
        (tier == visit->best_tier && score < visit->best_score)) {
        visit->best = element;
        visit->best_tier = tier;
        visit->best_score = score;
    }
}

/* Take a member's box into a span's nearest edges before and after it. */
static void bound(struct visit *visit, const struct box *box)
{
    const float start = visit->horizontal ? box->x0 : box->y0;
    const float end = visit->horizontal ? box->x1 : box->y1;
    const float from = visit->horizontal ? visit->span->x0 : visit->span->y0;
    const float to = visit->horizontal ? visit->span->x1 : visit->span->y1;
    if (end <= from + 0.5f && end > visit->before) visit->before = end;
    if (start >= to - 0.5f && start < visit->after) visit->after = start;
}

/* Visit the focus regions of layer `index` and its inline sublayers. */
static void visit_layer(const struct Focal_UI *ui, uint16_t index, struct visit *visit,
                        unsigned int depth)
{
    const struct Focal_LayerTree *tree = ui->tree;
    const struct Focal_DLArena *arena = tree->arena;
    const struct Focal_Layer *layer = &tree->layers[index];
    struct Focal_LayerMap map;
    Focal_Layer_contentMap(tree, index, &map);
    for (uint32_t i = 0; arena && i < layer->model.content.count; ++i) {
        const struct Focal_DLItem *item = &arena->items[layer->model.content.first + i];
        struct box box;
        if (FOCAL_DL_OP(item) != FOCAL_DL_FOCUS || !item->arg) continue;
        box.x0 = map.x + map.scale_x * ((float)item->x / FOCAL_DL_SUBPIXEL);
        box.y0 = map.y + map.scale_y * ((float)item->y / FOCAL_DL_SUBPIXEL);
        box.x1 = map.x + map.scale_x * ((float)(item->x + item->w) / FOCAL_DL_SUBPIXEL);
        box.y1 = map.y + map.scale_y * ((float)(item->y + item->h) / FOCAL_DL_SUBPIXEL);
        if (!visit->first) visit->first = item->arg;
        if (visit->order_from) {
            if (item->arg == visit->order_from) visit->passed = 1;
            else if (!visit->passed) visit->previous = item->arg;
            else if (!visit->next) visit->next = item->arg;
            visit->last = item->arg;
        }
        if (visit->element && item->arg == visit->element && !visit->found) {
            visit->found = 1;
            visit->box = box;
        }
        if (visit->from) consider(visit, item->arg, &box);
        if (visit->span) bound(visit, &box);
        if (visit->point && !visit->at &&
            visit->point[0] >= box.x0 && visit->point[0] < box.x1 &&
            visit->point[1] >= box.y0 && visit->point[1] < box.y1) {
            visit->at = item->arg;
            visit->at_box = box;
        }
    }
    if (depth >= 8) return;
    /* A nested group's members are its own. */
    for (uint16_t child = layer->model.first_child; child < tree->count;
         child = tree->layers[child].model.next_sibling)
        if ((tree->layers[child].model.flags & FOCAL_LAYER_INLINE) &&
            !(tree->layers[child].model.flags & FOCAL_LAYER_HIDDEN) && !group_at(ui, child))
            visit_layer(ui, child, visit, depth + 1);
}

/* The screen box of member `element` of the group at `index`. */
static int member_box(const struct Focal_UI *ui, uint16_t index, uint32_t element,
                      struct box *box)
{
    struct visit visit;
    memset(&visit, 0, sizeof visit);
    visit.element = element;
    visit_layer(ui, index, &visit, 0);
    if (visit.found) *box = visit.box;
    return visit.found;
}

int Focal_FocusGroup_memberBounds(uint32_t group, uint32_t member, Clay_BoundingBox *out)
{
    struct Focal_UI *ui = Focal_current();
    struct box box;
    uint16_t index;
    if (!ui) { Focal_contextError(); return 0; }
    index = find(ui, group);
    if (!out || !member || index == FOCAL_LAYER_NONE || !member_box(ui, index, member, &box))
        return 0;
    *out = (Clay_BoundingBox){box.x0, box.y0, box.x1 - box.x0, box.y1 - box.y0};
    return 1;
}

int Focal_focusedBounds(Clay_BoundingBox *out)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    return Focal_FocusGroup_memberBounds(ui->focus_layer_id, ui->focus_element, out);
}

int Focal__focusedSpan(struct Focal_UI *ui, int horizontal, float *start, float *end,
                       float *before, float *after)
{
    uint16_t index = find(ui, ui->focus_layer_id);
    struct visit visit;
    struct box box;
    if (index == FOCAL_LAYER_NONE || ui->focus_element == ui->focus_layer_id ||
        !member_box(ui, index, ui->focus_element, &box))
        return 0;
    memset(&visit, 0, sizeof visit);
    visit.span = &box;
    visit.horizontal = horizontal;
    visit.before = -FOCAL_SPAN_NONE;
    visit.after = FOCAL_SPAN_NONE;
    visit_layer(ui, index, &visit, 0);
    *start = horizontal ? box.x0 : box.y0;
    *end = horizontal ? box.x1 : box.y1;
    *before = visit.before;
    *after = visit.after;
    return 1;
}

static uint32_t first_member(const struct Focal_UI *ui, uint16_t index)
{
    struct visit visit;
    memset(&visit, 0, sizeof visit);
    visit_layer(ui, index, &visit, 0);
    return visit.first;
}

static void layer_box(const struct Focal_UI *ui, uint16_t index, struct box *box)
{
    struct Focal_LayerMap map;
    Focal_Layer_frameMap(ui->tree, index, &map);
    box->x0 = map.x;
    box->y0 = map.y;
    box->x1 = map.x + ui->tree->layers[index].model.width * map.scale_x;
    box->y1 = map.y + ui->tree->layers[index].model.height * map.scale_y;
}

/* ---- Moving focus ------------------------------------------------------ */

/* Place the groups that contain layer `index` again, so they report focus
 * arriving or leaving. */
static void place_groups(struct Focal_UI *ui, uint16_t index)
{
    while (index != FOCAL_LAYER_NONE && index < ui->tree->count) {
        if (group_at(ui, index)) Focal_setNeedsPlace(index);
        index = ui->tree->layers[index].model.parent;
    }
}

static void report(struct Focal_FocusGroup *group, uint32_t member)
{
    if (group->focused == member) return;
    group->focused = member;
    if (member) group->remembered = member;
    if (group->props.on_focus) group->props.on_focus(group->props.context, member);
}

/* Whether `layer`, inside the group at `index`, is an owned layer that takes
 * focus as itself (a nested group, a list). */
static int owned_inside(const struct Focal_UI *ui, uint16_t layer, uint16_t index)
{
    return layer != FOCAL_LAYER_NONE && layer != index && in_subtree(ui->tree, layer, index) &&
        ui->owners[layer].id == ui->tree->layers[layer].model.id && ui->owners[layer].respond;
}

static void focus_member(struct Focal_UI *ui, struct Focal_FocusGroup *group,
                         uint16_t index, uint32_t member, int reveal)
{
    if (owned_inside(ui, find(ui, member), index)) {
        (void)Focal_focusEnter(member);
        return;
    }
    Focal__focus(ui, group->id, member, reveal);
    report(group, member);
}

/* The member focus enters at: the remembered one, else the preferred one,
 * else the first, each only while it is laid out; 0 for none. */
static uint32_t entry_member(const struct Focal_UI *ui, const struct Focal_FocusGroup *group,
                             uint16_t index)
{
    struct box box;
    const uint32_t choices[2] = {group->remembered, group->props.preferred};
    for (unsigned int i = 0; i < 2; ++i)
        if (choices[i] && (owned_inside(ui, find(ui, choices[i]), index) ||
                           member_box(ui, index, choices[i], &box)))
            return choices[i];
    return first_member(ui, index);
}

int Focal_focusEnter(uint32_t target)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    uint16_t index = find(ui, target);
    uint16_t before = find(ui, ui->focus_layer_id);
    struct Focal_FocusGroup *group;
    if (index == FOCAL_LAYER_NONE) return 0;
    place_groups(ui, before);
    group = group_at(ui, index);
    if (group) {
        const uint32_t member = entry_member(ui, group, index);
        if (member) {
            focus_member(ui, group, index, member, 1);
            return 1;
        }
    }
    Focal_focus(target, target);
    place_groups(ui, index);
    return 1;
}

/* The box focus moves from: the focused member, or the focused layer
 * inside the group. */
static int focus_box(const struct Focal_UI *ui, const struct Focal_FocusGroup *group,
                     uint16_t index, struct box *box, uint32_t *element)
{
    uint16_t focused = find(ui, ui->focus_layer_id);
    *element = 0;
    if (ui->focus_layer_id == group->id && ui->focus_element != group->id &&
        member_box(ui, index, ui->focus_element, box)) {
        *element = ui->focus_element;
        return 1;
    }
    if (focused == FOCAL_LAYER_NONE || !in_subtree(ui->tree, focused, index)) return 0;
    layer_box(ui, focused, box);
    *element = ui->tree->layers[focused].model.id;
    return 1;
}

/* The member declared after (`forward`) or before focused member `from`:
 * past the last or first, the first or last when the group wraps; 0 for
 * none. */
static uint32_t ordered_member(const struct Focal_UI *ui, const struct Focal_FocusGroup *group,
                               uint16_t index, uint32_t from, int forward)
{
    struct visit visit;
    uint32_t member;
    memset(&visit, 0, sizeof visit);
    visit.order_from = from;
    visit_layer(ui, index, &visit, 0);
    if (!visit.passed) return 0;
    member = forward ? visit.next : visit.previous;
    if (!member && group->props.wraps) member = forward ? visit.first : visit.last;
    return member != from ? member : 0;
}

/* The focused member of the group at `index`, or 0 when focus is elsewhere
 * (on a layer inside it). */
static uint32_t focused_member(const struct Focal_UI *ui, const struct Focal_FocusGroup *group)
{
    return ui->focus_layer_id == group->id && ui->focus_element != group->id ?
        ui->focus_element : 0;
}

/* Move focus toward `direction`; at the edge, `edges` lets it leave. */
static int move_focus(struct Focal_UI *ui, struct Focal_FocusGroup *group, uint16_t index,
                      uint8_t direction, int edges)
{
    struct visit visit;
    struct box from;
    uint32_t element;
    const int across_rows = direction == FOCAL_LEFT || direction == FOCAL_RIGHT;
    if (direction > FOCAL_RIGHT || !focus_box(ui, group, index, &from, &element)) return 0;
    memset(&visit, 0, sizeof visit);
    visit.from = &from;
    visit.from_element = element;
    visit.direction = direction;
    visit_layer(ui, index, &visit, 0);
    if (group->props.flows && across_rows && focused_member(ui, group)) {
        /* A flowing row ends where its members do; the move goes on in
         * declaration order. */
        if (visit.best && visit.best_tier) visit.best = 0;
        if (!visit.best)
            visit.best = ordered_member(ui, group, index, element, direction == FOCAL_RIGHT);
    } else if (!visit.best && group->props.wraps) {
        visit.wrap = 1;
        visit_layer(ui, index, &visit, 0);
    }
    if (visit.best) {
        focus_member(ui, group, index, visit.best, 1);
        /* Members without a decoration draw their own focus. */
        if (group->props.focus_decoration) ui->event_placed = 1;
        return 1;
    }
    if (!edges) return 0;
    if (group->props.leave && group->props.leave(group->props.context, direction)) return 1;
    return group->props.neighbors[direction] &&
        Focal_focusEnter(group->props.neighbors[direction]);
}

static int respond(void *state, uint16_t layer,
                   const struct Focal_Event *event)
{
    struct Focal_UI *ui = Focal_current();

    struct Focal_FocusGroup *group = state;
    const uint32_t member = focused_member(ui, group);
    if (group->props.on_event && group->props.on_event(group->props.context, member, event))
        return 1;
    switch (event->kind) {
    case FOCAL_MOVE:
        return move_focus(ui, group, layer, event->direction, 1);
    case FOCAL_ADJUST: {
        const int steps = event->amount < 0 ? -event->amount : event->amount;
        uint8_t direction;
        if (!group->props.dial || !event->amount) return 0;
        if (group->props.dial == FOCAL_FOCUS_DIAL_ORDER) {
            uint32_t at = member, next = 0;
            for (int i = 0; at && i < steps; ++i) {
                const uint32_t step = ordered_member(ui, group, layer, at, event->amount > 0);
                if (!step) break;
                next = at = step;
            }
            if (next) focus_member(ui, group, layer, next, 1);
            return 1;
        }
        direction = group->props.dial == FOCAL_FOCUS_DIAL_ROWS ?
            (event->amount > 0 ? FOCAL_DOWN : FOCAL_UP) :
            (event->amount > 0 ? FOCAL_RIGHT : FOCAL_LEFT);
        for (int i = 0; i < steps && move_focus(ui, group, layer, direction, 0); ++i) {}
        return 1;
    }
    case FOCAL_ACTIVATE:
        if (ui->focus_layer_id != group->id || ui->focus_element == group->id ||
            !group->props.on_select)
            return 0;
        group->props.on_select(group->props.context, ui->focus_element);
        return 1;
    default:
        return 0;
    }
}

/* The member under the screen point (x, y) of the group at `index`, or 0. */
static uint32_t member_at(const struct Focal_UI *ui, uint16_t index, float x, float y)
{
    const float point[2] = {x, y};
    struct visit visit;
    memset(&visit, 0, sizeof visit);
    visit.point = point;
    visit_layer(ui, index, &visit, 0);
    return visit.at;
}

/* A tap on a member, or on something inside it (its tile), selects it;
 * winning the touch focused it (Focal__touchFocus). */
static int tap(void *context, const struct Focal_Gesture *gesture) {
    struct Focal_UI *ui = Focal_current();
    struct Focal_FocusGroup *group = context;
    uint16_t index = find(ui, group->id);
    struct box box;
    uint32_t member;
    if (index == FOCAL_LAYER_NONE || !gesture->element) return 0;
    member = member_box(ui, index, gesture->element, &box) ? gesture->element :
        member_at(ui, index, gesture->start_x, gesture->start_y);
    if (!member) return 0;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED && group->props.on_select &&
        (!group->props.tap_focuses_first || group->touched_focused))
        group->props.on_select(group->props.context, member);
    return 1;
}

/* The screen box of hit region `element` in layer `index`'s content. */
static int region_box(const struct Focal_UI *ui, uint16_t index, uint32_t element,
                      struct box *box)
{
    const struct Focal_LayerTree *tree = ui->tree;
    const struct Focal_Layer *layer = &tree->layers[index];
    struct Focal_LayerMap map;
    if (!tree->arena) return 0;
    Focal_Layer_contentMap(tree, index, &map);
    for (uint32_t i = 0; i < layer->model.content.count; ++i) {
        const struct Focal_DLItem *item = &tree->arena->items[layer->model.content.first + i];
        if (FOCAL_DL_OP(item) != FOCAL_DL_HIT || item->arg != element) continue;
        box->x0 = map.x + map.scale_x * ((float)item->x / FOCAL_DL_SUBPIXEL);
        box->y0 = map.y + map.scale_y * ((float)item->y / FOCAL_DL_SUBPIXEL);
        box->x1 = map.x + map.scale_x * ((float)(item->x + item->w) / FOCAL_DL_SUBPIXEL);
        box->y1 = map.y + map.scale_y * ((float)(item->y + item->h) / FOCAL_DL_SUBPIXEL);
        return 1;
    }
    return 0;
}

static int within(const struct box *inner, const struct box *outer)
{
    return inner->x0 >= outer->x0 - 0.5f && inner->y0 >= outer->y0 - 0.5f &&
        inner->x1 <= outer->x1 + 0.5f && inner->y1 <= outer->y1 + 0.5f;
}

void Focal__touchFocus(struct Focal_UI *ui, uint16_t hit_layer, uint32_t hit_element,
                       uint32_t attached, float x, float y)
{
    const float point[2] = {x, y};
    for (uint16_t index = hit_layer; index != FOCAL_LAYER_NONE && index < ui->tree->count;
         index = ui->tree->layers[index].model.parent) {
        struct Focal_FocusGroup *group = group_at(ui, index);
        struct visit visit;
        struct box box;
        uint16_t layer;
        if (!group) continue;
        memset(&visit, 0, sizeof visit);
        visit.point = point;
        visit_layer(ui, index, &visit, 0);
        /* A gap between members: an enclosing group may hold the point. */
        if (!visit.at) continue;
        /* A recognizer around the member (a scroll view's pan) leaves focus
         * where it is; the group's own, or one on or inside the member,
         * moves it there. */
        if (attached != group->id) {
            layer = find(ui, attached);
            if (layer != FOCAL_LAYER_NONE) layer_box(ui, layer, &box);
            else if (attached != hit_element || hit_layer == FOCAL_LAYER_NONE ||
                     !region_box(ui, hit_layer, hit_element, &box)) return;
            if (!within(&box, &visit.at_box)) return;
        }
        group->touched_focused = focused_member(ui, group) == visit.at;
        focus_member(ui, group, index, visit.at, 0);
        return;
    }
}

static void decoration(const void *props)
{
    const struct Focal_FocusDecoration *d = props;
    d->group->focus_decoration(d);
}

static int place(void *state, uint16_t index, double now_ms)
{
    struct Focal_UI *ui = Focal_current();

    struct Focal_FocusGroup *group = state;
    uint16_t focused = find(ui, ui->focus_layer_id);
    uint16_t bar;
    uint32_t member = 0;
    struct box box;
    (void)now_ms;
    /* Focus given to the group itself, or left on a member that is gone,
     * enters it again. */
    if (ui->focus_layer_id == group->id && !ui->waiting_for_layout &&
        (ui->focus_element == group->id || !member_box(ui, index, ui->focus_element, &box))) {
        const uint32_t entry = entry_member(ui, group, index);
        if (entry && entry != ui->focus_element) {
            focus_member(ui, group, index, entry, 1);
            focused = find(ui, ui->focus_layer_id);
        }
    }
    bar = find(ui, Focal_FocusDecoration_id(group));
    if (ui->focus_layer_id == group->id)
        member = ui->focus_element;
    else if (focused != FOCAL_LAYER_NONE && in_subtree(ui->tree, focused, index))
        member = ui->tree->layers[focused].model.id;
    report(group, member);
    if (group->props.focus_decoration && ui->focus_layer_id == group->id &&
        member_box(ui, index, member, &box)) {
        struct Focal_LayerMap map;
        Focal_Layer_contentMap(ui->tree, index, &map);
        float x = (box.x0 - map.x) / map.scale_x, y = (box.y0 - map.y) / map.scale_y;
        float width = (box.x1 - box.x0) / map.scale_x, height = (box.y1 - box.y0) / map.scale_y;
        group->decoration = (struct Focal_FocusDecoration){&group->props, member};
        const void *environment = ui->layout.environment;
        ui->layout.environment = group->theme;
        bar = Focal_LayerLayout_host(&ui->layout, index, Focal_FocusDecoration_id(group),
                                    group->props.focus_decoration_revision, width, height,
                                    decoration, &group->decoration);
        ui->layout.environment = environment;
        if (bar == FOCAL_LAYER_NONE) { ui->error = 1; ui->error_name = "Focal_FocusBar"; }
        else Focal_Layer_setFrame(ui->tree, bar, x, y, width, height);
    } else if (bar != FOCAL_LAYER_NONE && ui->tree->layers[bar].model.parent == index) {
        Focal_Layer_remove(ui->tree, bar);
    }
    return 0;
}

/* ---- Declaration ------------------------------------------------------- */

struct Focal_FocusGroup *Focal_FocusGroup_open(
    Clay_ElementId id, const struct Focal_FocusGroupProps *props,
    Clay_LayoutConfig layout)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_FocusGroup *group = 0;
    if (ui) {
        FOCAL_COMPONENT(FocusGroup) {
            FOCAL_KEYED(id.id) {
                group = FOCAL_STATE(struct Focal_FocusGroup);
                if (group) {
                    group->props = *props;
                    group->id = id.id;
                    group->theme = Focal_theme();
                }
            }
        }
    }
    Focal_LayerLayout_openInline(id);
    Clay__ConfigureOpenElement((Clay_ElementDeclaration){
        .layer = true, .layout = layout, .interactive = true});
    if (ui && group) {
        Focal_own(id.id, respond, 0, place, group);
        (void)Focal_Gesture_attach(id.id, FOCAL_GESTURE_TAP, 0, tap, group);
        if (props->takes_focus && !ui->focus_element) Focal_focus(id.id, id.id);
    }
    return group;
}

void Focal_FocusGroup_close(void)
{
    Clay__CloseElement();
    Focal_LayerLayout_closeInline();
}
