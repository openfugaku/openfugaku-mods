/* The toolkit's animation table; the contract is in include/focal_ui.h,
 * "Animations", and ../MOTION.md, "What the toolkit does with it". */
#include "focal_ui.h"
#include "ui_internal.h"

#include <string.h>

/* Both tables and who asked for each slot. The first flight allocates it,
 * and the commit that finds every slot free releases it. Each table keeps its
 * records, then its bindings, in a block of its own; the model's block ends
 * with the owners.
 *
 * A request may come from code that does not hold the tree claim (a root's
 * key or step), while a draw steps the presented table. So a request that
 * needs more room moves the model at once and leaves `next` for the
 * presented table, which the commit moves under the claim. */
struct Focal_Animations {
    struct Focal_AnimationTable model, presented;
    struct Focal_AnimationRecord *next; /* the presented table's next block, or 0 */
    uint32_t *owner;       /* per slot: the owner layer's element id */
    uint16_t *owner_index; /* where it was, checked by id */
    uint32_t requests;     /* the model changed since the commit */
};

/* The storage doubles from these: a push with its scrim, or a scroll with
 * its indicator. */
#define FIRST_RECORDS 4u
#define FIRST_BINDINGS 8u

/* Record ids are the owner's children under the tag "An". */
#define RECORD_TAG ((uint32_t)'A' << 24 | (uint32_t)'n' << 16)

static uint32_t record_id(uint32_t owner, unsigned int channel)
{
    const uint32_t id = Focal_childID(owner, RECORD_TAG + channel);
    return id ? id : 1u;
}

/* The calling owner's record id; 0 when the call names no owner. */
static uint32_t id_of(const struct Focal_UI *ui, uint16_t layer, unsigned int channel,
                      uint32_t *owner)
{
    if (layer >= ui->tree->count || channel >= FOCAL_ANIMATION_CHANNELS) return 0;
    *owner = ui->tree->layers[layer].model.id;
    return *owner ? record_id(*owner, channel) : 0;
}

static void give_back(const struct Focal_UI *ui, void *block)
{
    if (block && ui->release) ui->release(block);
}

/* Room for more records or bindings than the model holds, or 0. */
static struct Focal_Animations *grow(struct Focal_UI *ui, int more_records, int more_bindings)
{
    struct Focal_Animations *a = ui->animations;
    struct Focal_AnimationRecord *model = 0, *next = 0, *old;
    unsigned int records = a ? a->model.capacity : FIRST_RECORDS;
    unsigned int bindings = a ? a->model.binding_capacity : FIRST_BINDINGS;
    if (a && more_records) records *= 2u;
    if (a && more_bindings) bindings *= 2u;
    if (records > FOCAL_ANIMATION_RECORDS_MAX) records = FOCAL_ANIMATION_RECORDS_MAX;
    const unsigned int table_bytes = records * sizeof(struct Focal_AnimationRecord) +
        bindings * sizeof(struct Focal_AnimationBinding);
    if (ui->allocate && (!a || records > a->model.capacity ||
                         bindings > a->model.binding_capacity)) {
        model = ui->allocate(table_bytes + records * (sizeof a->owner[0] +
                                                      sizeof a->owner_index[0]));
        next = ui->allocate(table_bytes);
        if (!a && model && next && (a = ui->allocate(sizeof *a))) memset(a, 0, sizeof *a);
    }
    if (!model || !next || !a) {
        /* What flies already goes on; the owner that asked for more stays at
         * its model values. */
        give_back(ui, model);
        give_back(ui, next);
        if (!ui->animations) {
            ui->error = 1;
            ui->error_name = "Focal_animate.allocate";
        }
        return 0;
    }
    old = a->model.records;
    const unsigned int held = a->model.capacity;
    struct Focal_AnimationBinding *const bound = (void *)(model + records);
    uint32_t *const owner = (void *)(bound + bindings);
    uint16_t *const owner_index = (void *)(owner + records);
    memset(owner, 0, records * (sizeof *owner + sizeof *owner_index));
    if (held) {
        memcpy(owner, a->owner, held * sizeof *owner);
        memcpy(owner_index, a->owner_index, held * sizeof *owner_index);
    }
    (void)Focal_AnimationTable_move(&a->model, model, records, bound, bindings);
    a->owner = owner;
    a->owner_index = owner_index;
    give_back(ui, old);
    give_back(ui, a->next);
    a->next = next;
    if (!ui->animations) {
        __sync_synchronize();
        ui->animations = a;
    }
    return a;
}

static void release_all(struct Focal_UI *ui)
{
    struct Focal_Animations *a = ui->animations;
    if (!a) return;
    ui->animations = 0;
    give_back(ui, a->model.records);
    give_back(ui, a->presented.records);
    give_back(ui, a->next);
    give_back(ui, a);
}

int Focal_animate(uint16_t layer, unsigned int channel, const struct Focal_Flight *flight)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_Animations *a;
    uint32_t owner, id;
    int slot;
    if (!ui) { Focal_contextError(); return -1; }
    id = id_of(ui, layer, channel, &owner);
    if (!id || !flight || (!(a = ui->animations) && !(a = grow(ui, 0, 0)))) return -1;
    slot = Focal_AnimationTable_fly(&a->model, id, flight);
    if (slot == FOCAL_ANIMATION_FULL && (a = grow(ui, 1, 0)))
        slot = Focal_AnimationTable_fly(&a->model, id, flight);
    if (slot < 0) return -1;
    a->owner[slot] = owner;
    a->owner_index[slot] = layer;
    a->requests = 1;
    if (flight->flags & FOCAL_FLIGHT_AT_PRESENTATION) {
        /* The pass that shows its first frame is acknowledged when
         * presented (Focal_Presentation_waiting): a declaration waits for
         * this pass, input before layout for the next one. */
        uint32_t sequence = ui->frame_sequence;
        if (ui->layout.running == FOCAL_LAYER_NONE && !++sequence) ++sequence;
        ui->presentation_requested = sequence;
        ui->presentation_waiting = 1;
    }
    return 0;
}

int Focal_animationBind(uint16_t layer, unsigned int channel, uint32_t target,
                        enum Focal_AnimatedProperty property, float offset, float scale,
                        float minimum, float maximum)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_Animations *a;
    uint32_t owner, id;
    if (!ui) { Focal_contextError(); return -1; }
    id = id_of(ui, layer, channel, &owner);
    if (!id || !target || !(a = ui->animations)) return -1;
    const struct Focal_AnimationBinding binding = {
        target, offset, scale, minimum, maximum, 0, (uint8_t)property, 0};
    int bound = Focal_AnimationTable_bind(&a->model, id, &binding);
    if (bound == FOCAL_ANIMATION_FULL && (a = grow(ui, 0, 1)))
        bound = Focal_AnimationTable_bind(&a->model, id, &binding);
    if (bound < 0) return -1;
    a->requests = 1;
    return 0;
}

int Focal_animationWatch(uint16_t layer, unsigned int channel, float below, float above)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_Animations *a;
    struct Focal_AnimationValue value;
    uint32_t owner, id;
    if (!ui) { Focal_contextError(); return -1; }
    id = id_of(ui, layer, channel, &owner);
    if (!id || !(a = ui->animations) || !Focal_AnimationTable_value(&a->model, id, &value))
        return -1;
    Focal_AnimationTable_watch(&a->model, id, below, above);
    a->requests = 1;
    return 0;
}

void Focal_animationUnbind(uint16_t layer, unsigned int channel)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_Animations *a;
    struct Focal_AnimationValue value;
    uint32_t owner, id;
    if (!ui) { Focal_contextError(); return; }
    id = id_of(ui, layer, channel, &owner);
    if (!id || !(a = ui->animations) || !Focal_AnimationTable_value(&a->model, id, &value))
        return;
    Focal_AnimationTable_unbind(&a->model, id);
    a->requests = 1;
}

void Focal_animationRemove(uint16_t layer, unsigned int channel)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_Animations *a;
    struct Focal_AnimationValue value;
    uint32_t owner, id;
    if (!ui) { Focal_contextError(); return; }
    id = id_of(ui, layer, channel, &owner);
    if (!id || !(a = ui->animations) || !Focal_AnimationTable_value(&a->model, id, &value))
        return;
    Focal_AnimationTable_remove(&a->model, id);
    a->requests = 1;
}

int Focal_animationValue(uint16_t layer, unsigned int channel, struct Focal_AnimationValue *out)
{
    struct Focal_UI *ui = Focal_current();
    uint32_t owner, id;
    if (!ui) { Focal_contextError(); return 0; }
    id = id_of(ui, layer, channel, &owner);
    if (!id || !ui->animations || !Focal_AnimationTable_value(&ui->animations->model, id, out))
        return 0;
    /* A flight asked for since the commit is on its way. */
    for (unsigned int slot = 0; slot < ui->animations->model.capacity; ++slot) {
        const struct Focal_AnimationRecord *record = &ui->animations->model.records[slot];
        if (record->id == id && record->request == FOCAL_REQUEST_FLY)
            out->phase = FOCAL_ANIMATION_WAITING;
    }
    return 1;
}

int Focal_animationValueAt(uint16_t layer, unsigned int channel, double at_ms,
                           struct Focal_AnimationValue *out)
{
    struct Focal_UI *ui = Focal_current();
    uint32_t owner, id;
    if (!ui) { Focal_contextError(); return 0; }
    id = id_of(ui, layer, channel, &owner);
    return id && ui->animations &&
        Focal_AnimationTable_valueAt(&ui->animations->model, id, at_ms, out);
}

uint8_t Focal_animationGroup(void)
{
    const struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    return ui->animations ? Focal_AnimationTable_group(&ui->animations->model) : 1u;
}

int Focal_animationStop(uint16_t layer, unsigned int channel, float *value, float *velocity)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_Animations *a;
    struct Focal_AnimationValue seen;
    uint32_t owner, id;
    if (!ui) { Focal_contextError(); return 0; }
    id = id_of(ui, layer, channel, &owner);
    if (!id || !(a = ui->animations) || !Focal_AnimationTable_value(&a->model, id, &seen))
        return 0;
    /* Toolkit code runs under the tree claim, which no draw holds then. */
    return Focal_AnimationTable_stop(&a->presented, &a->model, id, ui->now_ms, value, velocity);
}

int Focal_animationRequests(const struct Focal_UI *ui)
{
    return ui->animations && ui->animations->requests;
}

int Focal_animationCommit(struct Focal_UI *ui, int *moving)
{
    struct Focal_Animations *a = ui->animations;
    int queued = 0, held = 0;
    *moving = 0;
    if (!a) return 0;
    if (a->next) {
        struct Focal_AnimationRecord *old = a->presented.records;
        (void)Focal_AnimationTable_move(&a->presented, a->next, a->model.capacity,
                                        (void *)(a->next + a->model.capacity),
                                        a->model.binding_capacity);
        a->next = 0;
        give_back(ui, old);
    }
    Focal_AnimationTable_commit(&a->presented, &a->model, 0, 0);
    a->requests = 0;
    for (unsigned int slot = 0; slot < a->model.capacity; ++slot) {
        const struct Focal_AnimationRecord *record = &a->model.records[slot];
        uint16_t index;
        if (a->presented.records[slot].phase != FOCAL_ANIMATION_REST) *moving = 1;
        if (!record->id) {
            a->owner[slot] = 0;
            continue;
        }
        held = 1;
        index = a->owner_index[slot];
        if (index >= ui->tree->count || ui->tree->layers[index].model.id != a->owner[slot])
            a->owner_index[slot] = index = Focal_Layer_find(ui->tree, a->owner[slot]);
        /* An owner that left its layer keeps no record. */
        if (index == FOCAL_LAYER_NONE) {
            Focal_AnimationTable_remove(&a->model, record->id);
            a->requests = 1;
            continue;
        }
        if (record->marks ||
            (record->phase == FOCAL_ANIMATION_MOVING &&
             (record->flight.flags & FOCAL_FLIGHT_FOLLOWED)))
            queued |= Focal__queueMotion(ui, index);
    }
    if (!held) release_all(ui);
    return queued;
}

struct Focal_AnimationStep Focal_animationStep(struct Focal_UI *ui, double now_ms,
                                               Focal_AnimationApply apply, void *context)
{
    struct Focal_AnimationStep none = {0, 0, 0, 0.0};
    if (!ui->animations) return none;
    return Focal_AnimationTable_step(&ui->animations->presented, now_ms, apply, context);
}

void Focal_animationRelease(struct Focal_UI *ui) { release_all(ui); }

/* The draw writes the same few layers every frame: where each was found,
 * by id, checked before use. */
#define APPLIED_LAYERS 8u
static uint16_t applied_index[APPLIED_LAYERS];

void Focal_animationApplyLayer(void *tree_context, uint32_t layer_id, uint8_t property,
                               float value)
{
    struct Focal_LayerTree *tree = tree_context;
    uint16_t *cached = &applied_index[layer_id % APPLIED_LAYERS];
    uint16_t index = *cached;
    const struct Focal_LayerModel *model;
    if (index >= tree->count || tree->layers[index].model.id != layer_id) {
        index = Focal_Layer_find(tree, layer_id);
        if (index == FOCAL_LAYER_NONE) return;
        *cached = index;
    }
    model = &tree->layers[index].model;
    /* A linear binding reaches its ends only to float rounding; an
     * opacity or scale there is the end itself, so a scrim at rest is not
     * drawn and a page at rest has no transform. */
    if (property >= FOCAL_ANIMATE_SCALE_X) {
        if (value > -1e-6f && value < 1e-6f) value = 0.0f;
        else if (value > 1.0f - 1e-6f && value < 1.0f + 1e-6f) value = 1.0f;
    }
    /* A flying scroll offset is presented on whole pixels, rounded as the
     * batch rounds coordinates: every item of the content then moves by the
     * same pixel, and a layer's quads built at one offset are its quads at
     * the next (gl-renderer retained geometry). The flight keeps the float. */
    if (property == FOCAL_ANIMATE_BOUNDS_ORIGIN_X || property == FOCAL_ANIMATE_BOUNDS_ORIGIN_Y)
        value = (float)(int)(value >= 0.0f ? value + 0.5f : value - 0.5f);
    switch (property) {
    case FOCAL_ANIMATE_POSITION_X:
        Focal_Layer_setPosition(tree, index, value, model->position_y); break;
    case FOCAL_ANIMATE_POSITION_Y:
        Focal_Layer_setPosition(tree, index, model->position_x, value); break;
    case FOCAL_ANIMATE_BOUNDS_ORIGIN_X:
        Focal_Layer_setBoundsOrigin(tree, index, value, model->bounds_origin_y); break;
    case FOCAL_ANIMATE_BOUNDS_ORIGIN_Y:
        Focal_Layer_setBoundsOrigin(tree, index, model->bounds_origin_x, value); break;
    case FOCAL_ANIMATE_SCALE_X:
        Focal_Layer_setScale(tree, index, value, model->scale_y, model->anchor_x, model->anchor_y);
        break;
    case FOCAL_ANIMATE_SCALE_Y:
        Focal_Layer_setScale(tree, index, model->scale_x, value, model->anchor_x, model->anchor_y);
        break;
    case FOCAL_ANIMATE_OPACITY:
        Focal_Layer_setOpacity(tree, index, value); break;
    case FOCAL_ANIMATE_DIM:
        Focal_Layer_setDim(tree, index, value); break;
    default: break;
    }
}
