/* The toolkit's core; the contract is in include/focal_ui.h. */
#include "focal_ui.h"
#include "ui_internal.h"

#include <string.h>

static struct Focal_UI *current_ui;
static int missing_context;

struct Focal_UI *Focal_current(void)
{
    return current_ui;
}

void Focal_contextError(void)
{
    missing_context = 1;
}

static void finish_context(struct Focal_UI *ui)
{
    if (missing_context) {
        ui->error = missing_context;
        missing_context = 0;
    }
}

static uint32_t live_owners(const struct Focal_UI *ui)
{
    uint32_t count = 0;
    for (uint16_t i = 0; i < ui->tree->capacity; ++i)
        count += ui->owners[i].id && ui->owners[i].id == ui->tree->layers[i].model.id;
    return count;
}

static const struct Focal_Owner *owner_of(const struct Focal_UI *ui,
                                           uint16_t index)
{
    const struct Focal_Owner *owner;
    if (index >= ui->tree->count) return 0;
    owner = &ui->owners[index];
    if (!owner->id || ui->tree->layers[index].model.id != owner->id) return 0;
    return owner;
}

/* Queue a layer unless it is already waiting. While run_queue drains this
 * queue, owners before the running entry have finished for this phase: one
 * queued again is added and runs again in the phase. The running owner queueing
 * itself is still one entry; it returns nonzero to run again next frame. */
static int enqueue(const struct Focal_UI *ui, uint16_t *queue, uint8_t *count,
                   uint16_t index)
{
    unsigned int i = queue == ui->running_queue ? ui->running_index : 0;
    for (; i < *count; ++i)
        if (queue[i] == index) return 0;
    if (*count == FOCAL_QUEUE) return 1;
    queue[(*count)++] = index;
    return 0;
}

/* Forget the time `layer`'s motion waits for. */
static void cancel_timed(struct Focal_UI *ui, uint16_t layer)
{
    for (unsigned int i = 0; i < ui->timed_count; ++i) {
        if (ui->timed[i] != layer) continue;
        --ui->timed_count;
        ui->timed[i] = ui->timed[ui->timed_count];
        ui->timed_ms[i] = ui->timed_ms[ui->timed_count];
        return;
    }
}

int Focal__queueMotion(struct Focal_UI *ui, uint16_t layer)
{
    if (!owner_of(ui, layer)) return 0;
    if (enqueue(ui, ui->moving, &ui->moving_count, layer)) {
        ui->error = 1;
        ui->error_name = "Focal_animate.queue";
        return 0;
    }
    return 1;
}

void Focal_startMotion(uint16_t layer)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    cancel_timed(ui, layer);
    if (owner_of(ui, layer) && enqueue(ui, ui->moving, &ui->moving_count, layer)) {
        ui->error = 1;
        ui->error_name = "Focal_startMotion.full";
    }
}

void Focal_startMotionAt(uint16_t layer, double at_ms)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    if (!owner_of(ui, layer)) return;
    cancel_timed(ui, layer);
    /* With every slot taken the owner runs each frame until its time, as it
     * did before it could wait: slower, never late. */
    if (ui->timed_count == FOCAL_TIMED_MOTIONS) {
        Focal_startMotion(layer);
        return;
    }
    /* A time past the 32-bit clock's end is one after its wrap. */
    if (at_ms >= 4294967296.0) at_ms -= 4294967296.0;
    /* A fractional time rounds up: the owner never runs before it. */
    uint32_t at = at_ms > 0.0 ? (uint32_t)at_ms : 0u;
    if ((double)at < at_ms) ++at;
    ui->timed[ui->timed_count] = layer;
    ui->timed_ms[ui->timed_count++] = at;
}

int Focal_motionTime(const struct Focal_UI *ui, uint32_t *at_ms)
{
    if (!ui || !ui->timed_count) return 0;
    /* The earliest by distance from the last frame's time, which orders
     * times on either side of the clock's wrap. */
    const uint32_t now = (uint32_t)ui->now_ms;
    int32_t earliest = (int32_t)(ui->timed_ms[0] - now);
    for (unsigned int i = 1; i < ui->timed_count; ++i) {
        const int32_t wait = (int32_t)(ui->timed_ms[i] - now);
        if (wait < earliest) earliest = wait;
    }
    *at_ms = now + (uint32_t)earliest;
    return 1;
}

/* Queue the motions whose time has come. An owner that left its layer since
 * it asked is dropped. */
static void start_timed(struct Focal_UI *ui, double now_ms)
{
    const uint32_t now = (uint32_t)now_ms;
    unsigned int kept = 0;
    for (unsigned int i = 0; i < ui->timed_count; ++i) {
        const uint16_t layer = ui->timed[i];
        if ((int32_t)(now - ui->timed_ms[i]) < 0) {
            ui->timed[kept] = layer;
            ui->timed_ms[kept++] = ui->timed_ms[i];
        } else if (owner_of(ui, layer) &&
                   enqueue(ui, ui->moving, &ui->moving_count, layer)) {
            ui->error = 1;
            ui->error_name = "Focal_startMotionAt.full";
        }
    }
    ui->timed_count = (uint8_t)kept;
}

void Focal_startMotionWhenPresented(uint16_t layer)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    if (!owner_of(ui, layer)) return;
    for (unsigned int i = 0; i < ui->presenting_count; ++i)
        if (ui->presenting[i] == layer) return;
    /* With every slot taken the owner runs each frame, as it did before it
     * could wait: slower, never late. */
    if (ui->presenting_count == FOCAL_PRESENTATION_WAITS) {
        Focal_startMotion(layer);
        return;
    }
    ui->presenting[ui->presenting_count] = layer;
    __sync_fetch_and_add(&ui->presenting_count, 1);
    /* The host reads the count after it publishes an acknowledgment; one
     * published before the count went up is not followed by a step, so it
     * starts the motion now. */
    __sync_synchronize();
    if (ui->drawing.presented || ui->presented_since) Focal_startMotion(layer);
}

int Focal_presentationAwaited(const struct Focal_UI *ui)
{
    __sync_synchronize();
    return ui && ui->presenting_count != 0;
}

/* Queue the owners that waited for a presentation, once one was acknowledged. */
static void start_presented(struct Focal_UI *ui)
{
    if (!ui->presented_since) return;
    ui->presented_since = 0;
    const unsigned int count = ui->presenting_count;
    for (unsigned int i = 0; i < count; ++i)
        if (owner_of(ui, ui->presenting[i]) &&
            enqueue(ui, ui->moving, &ui->moving_count, ui->presenting[i])) {
            ui->error = 1;
            ui->error_name = "Focal_startMotionWhenPresented.full";
        }
    ui->presenting_count = 0;
}

void Focal_setNeedsPlace(uint16_t layer)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    if (owner_of(ui, layer) && enqueue(ui, ui->placing, &ui->placing_count, layer)) {
        ui->error = 1;
        ui->error_name = "Focal_setNeedsPlace.full";
    }
}

void Focal_setNeedsPlaceNextFrame(uint16_t layer)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    if (owner_of(ui, layer) &&
        enqueue(ui, ui->next_placing, &ui->next_placing_count, layer)) {
        ui->error = 1;
        ui->error_name = "Focal_setNeedsPlaceNextFrame.full";
    }
}

struct Focal_FrameWork Focal_frameWork;

/* At the end of each pass: owners the pass declared take their slots and are
 * placed; records of the pass's layer it did not declare are reclaimed. */
static void pass_end(struct Focal_LayerLayout *layout, uint16_t index, void *context)
{
    struct Focal_UI *ui = context;
    unsigned int i;
    for (i = 0; i < ui->pending_count; ++i) {
        const struct Focal_Owner *owner = &ui->pending[i];
        uint16_t layer = Focal_Layer_find(ui->tree, owner->id);
        if (layer == FOCAL_LAYER_NONE) continue;
        ui->owners[layer] = *owner;
        if (owner->place) Focal_setNeedsPlace(layer);
    }
    ui->pending_count = 0;
    uint32_t owners = live_owners(ui);
    if (owners > ui->owner_peak) ui->owner_peak = owners;
    ++Focal_frameWork.layer_passes;
    Focal__reclaimRecords(ui, index, layout->passes);
    Focal_Gesture_passEnd(ui, index, layout->passes);
    if (ui->after_layout_pass)
        ui->after_layout_pass(layout, index, ui->after_layout_context);
}

int Focal_init(struct Focal_UI *ui, struct Focal_LayerTree *tree,
                struct Focal_Owner *owners, void *clay_memory,
                uint32_t max_elements, struct Focal_LayerMemo *roots,
                const struct Focal_LayerLayoutHooks *hooks)
{
    struct Focal_LayerLayoutHooks own = *hooks;
    if (!tree || !tree->count || !owners) return -1;
    memset(ui, 0, sizeof *ui);
    ui->after_layout_pass = own.pass_end;
    ui->after_layout_context = own.pass_context;
    own.pass_end = pass_end;
    own.pass_context = ui;
    if (Focal_LayerLayout_init(&ui->layout, tree, clay_memory, max_elements,
                              roots, &own))
        return -1;
    ui->tree = tree;
    tree->find_slots = &Focal_frameWork.table_slots;
    tree->map_steps = &Focal_frameWork.map_steps;
    ui->owners = owners;
    ui->gestures.hovered_slot = FOCAL_GESTURE_NONE;
    memset(owners, 0, sizeof *owners * tree->capacity);
    return 0;
}

void Focal_reset(struct Focal_UI *ui)
{
    struct Focal_UI *outer = current_ui;
    current_ui = ui;
    struct Focal_LayerTree *tree = ui->tree;
    Focal__releaseRecords(ui);
    while (tree->count && tree->layers[0].model.first_child != FOCAL_LAYER_NONE)
        Focal_Layer_remove(tree, tree->layers[0].model.first_child);
    Focal_Layer_setContent(tree, 0, (struct Focal_DLSpan){0});
    Focal_Layer_setFilter(tree, 0, 0);
    memset(ui->owners, 0, sizeof *ui->owners * tree->capacity);
    memset(ui->records, 0, sizeof ui->records);
    ui->record_count = 0;
    memset(ui->layout.roots, 0, sizeof *ui->layout.roots * tree->capacity);
    ui->root = 0;
    ui->root_props = 0;
    ui->root_revision = 0;
    ui->root_valid = 0;
    ui->focus_element = ui->focus_layer_id = ui->priority_layer_id = 0;
    ui->activation_layer_id = ui->activation_element = 0;
    ui->waiting_count = ui->waiting_for_layout = 0;
    Focal_Gesture_reset(ui);
    ui->pending_count = ui->moving_count = ui->placing_count = ui->next_placing_count = 0;
    ui->timed_count = 0;
    ui->work_due = 0;
    ui->work_wake = 0;
    ui->presentation_waiting = 0;
    ui->presenting_count = ui->presented_since = 0;
    __sync_lock_test_and_set(&ui->signals, 0);
    ui->drawing.drawn = 0;
    ui->error = 0;
    finish_context(ui);
    current_ui = outer;
}

/* Motion sets layer properties only: a motion callback that asks for layout
 * and keeps moving lays out every frame of its animation. Motion may ask once
 * as it ends (a dismissed page stops being declared). Debug builds only. */
static void note_layout_request(struct Focal_UI *ui)
{
#ifdef X70MOD_DEBUG
    if (ui->running_queue == ui->moving) ui->motion_relayout = 1;
#else
    (void)ui;
#endif
}

void Focal_invalidate(struct Focal_UI *ui)
{
    Clay_Context *previous = Clay_GetCurrentContext();
    note_layout_request(ui);
    memset(ui->layout.roots, 0, sizeof *ui->layout.roots * ui->tree->capacity);
    ui->root_valid = 0;
    Clay_SetCurrentContext(ui->layout.clay);
    Clay_ResetMeasureTextCache();
    Clay_SetCurrentContext(previous);
}

void Focal_setAccessibility(struct Focal_UI *ui, struct Focal_AccessibilityPreferences preferences)
{
    if (ui->accessibility.flags == preferences.flags &&
        ui->accessibility.canvas_rgb == preferences.canvas_rgb &&
        ui->accessibility.text_rgb == preferences.text_rgb) return;
    ui->accessibility = preferences;
    Focal_invalidate(ui);
}

unsigned int Focal_accessibility(void)
{
    return current_ui ? current_ui->accessibility.flags : 0;
}

Clay_Color Focal_accessibilityColor(enum Focal_AccessibilityColor color)
{
    const int text = color == FOCAL_ACCESSIBILITY_TEXT;
    const struct Focal_AccessibilityPreferences *preferences =
        current_ui ? &current_ui->accessibility : 0;
    const uint32_t rgb = preferences && (preferences->flags & FOCAL_FORCED_COLORS) ?
        (text ? preferences->text_rgb : preferences->canvas_rgb) : (text ? 0 : 0xffffffu);
    return (Clay_Color){(rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 255};
}

void Focal_invalidateMeasurements(struct Focal_UI *ui)
{
    struct Focal_UI *outer = current_ui;
    Clay_Context *previous = Clay_GetCurrentContext();
    if (!ui->layout.hooks.estimated) {
        ui->error = 1;
        ui->error_name = "Focal_invalidateMeasurements.estimated";
        return;
    }
    if (ui->remeasure) {
        ui->remeasure = 0;
        Focal_invalidate(ui);
        return;
    }
    Clay_SetCurrentContext(ui->layout.clay);
    Clay_ResetMeasureTextCache();
    Clay_SetCurrentContext(previous);
    current_ui = ui;
    for (uint16_t index = 0; index < ui->tree->count; ++index) {
        struct Focal_LayerMemo *memo = &ui->layout.roots[index];
        if (!ui->tree->layers[index].model.id || !(memo->flags & FOCAL_LAYER_MEMO_ESTIMATED)) continue;
        memo->flags &= ~FOCAL_LAYER_MEMO_ESTIMATED;
        memo->id = 0;
        uint16_t parent = ui->tree->layers[index].model.parent;
        const struct Focal_Owner *owner = owner_of(ui, parent);
        if ((memo->flags & FOCAL_LAYER_MEMO_HOSTED) && owner && owner->place) {
            /* Its host lays it out again, with the layer cleared above. */
            Focal_setNeedsPlace(parent);
            continue;
        }
        /* Text estimated inside a layer its host lays out alone needs only
         * that host's layer laid out again. */
        uint16_t hosted = FOCAL_LAYER_NONE;
        for (uint16_t at = parent; at != FOCAL_LAYER_NONE && at < ui->tree->count;
             at = ui->tree->layers[at].model.parent) {
            const struct Focal_LayerMemo *host_memo = &ui->layout.roots[at];
            const struct Focal_Owner *host_owner =
                owner_of(ui, ui->tree->layers[at].model.parent);
            if ((host_memo->flags & FOCAL_LAYER_MEMO_HOSTED) && host_owner &&
                host_owner->place) {
                hosted = at;
                break;
            }
        }
        if (hosted != FOCAL_LAYER_NONE) {
            ui->layout.roots[hosted].id = 0;
            Focal_setNeedsPlace(ui->tree->layers[hosted].model.parent);
            continue;
        }
        /* An inline or memo pass can affect its ancestors' geometry. */
        while (parent != FOCAL_LAYER_NONE && parent < ui->tree->count) {
            ui->layout.roots[parent].id = 0;
            parent = ui->tree->layers[parent].model.parent;
        }
        ui->root_valid = 0;
    }
    current_ui = outer;
}

void Focal__noteWork(struct Focal_UI *ui, const struct Focal_Record *record)
{
    if (!record->work.fn) return;
    ui->work_due |= record->work.due;
    ui->work_wake |= record->work.wake;
}

static void register_work(void *state, uint32_t wake, Focal_WorkFn fn, uint8_t due)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    if (!state || !fn) { ui->error = 1; ui->error_name = "Focal_work"; return; }
    struct Focal_Record *record = Focal__recordOf(ui, state);
    if (record) {
        record->work = (struct Focal_WorkRecord){fn, wake, due};
        Focal__noteWork(ui, record);
        if (Focal_theme()) record->theme = Focal_theme();
    }
    else { ui->error = 1; ui->error_name = "Focal_work.record"; }
}

void Focal_work(void *state, uint32_t wake, Focal_WorkFn fn)
{
    register_work(state, wake, fn, 1);
}

void Focal_workOnSignal(void *state, uint32_t wake, Focal_WorkFn fn)
{
    register_work(state, wake, fn, 0);
}

uint32_t Focal_Owner_peak(const struct Focal_UI *ui)
{
    return ui ? ui->owner_peak : 0;
}

uint32_t Focal_Owner_capacity(const struct Focal_UI *ui)
{
    return ui && ui->tree ? ui->tree->capacity : 0;
}

Clay_Dimensions Focal_screenSize(void)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return (Clay_Dimensions){0}; }
    return (Clay_Dimensions){ui->tree->layers[0].model.width, ui->tree->layers[0].model.height};
}

double Focal_nowMs(void)
{
    if (!current_ui) { Focal_contextError(); return 0; }
    return current_ui->now_ms;
}

size_t Focal_storageSize(void) { return sizeof(struct Focal_UI); }

struct Focal_UI *Focal_create(void *storage, size_t capacity)
{
    if (!storage || capacity < sizeof(struct Focal_UI) ||
        (uintptr_t)storage % sizeof(double)) return 0;
    struct Focal_UI *ui = storage;
    memset(ui, 0, sizeof *ui);
    ui->layout.running = FOCAL_LAYER_NONE;
    return ui;
}

void Focal_setReducedMotion(struct Focal_UI *ui, int reduced)
{
    if (ui->reduced_motion == (reduced != 0)) return;
    ui->reduced_motion = reduced != 0;
    Focal_invalidate(ui);
}

void Focal_setStillFrames(struct Focal_UI *ui, int still)
{
    ui->still_frames = still != 0;
}

int Focal_error(const struct Focal_UI *ui) { return ui ? ui->error : 1; }

void Focal_clearError(struct Focal_UI *ui)
{
    if (!ui) return;
    ui->error = 0;
    ui->error_name = 0;
}

int Focal_layoutError(const struct Focal_UI *ui)
{
    return ui ? ui->layout.error : 1;
}

int Focal_layoutLaidOut(const struct Focal_UI *ui)
{
    return ui ? ui->layout.laid_out : 0;
}

uint32_t Focal_layoutPasses(const struct Focal_UI *ui)
{
    return ui ? ui->layout.passes : 0;
}

uint32_t Focal_rootRevision(const struct Focal_UI *ui)
{
    return ui ? ui->root_revision : 0;
}

uint32_t Focal_frameSequence(const struct Focal_UI *ui)
{
    return ui ? ui->frame_sequence : 0;
}

uint32_t Focal_focusLayer(const struct Focal_UI *ui)
{
    return ui ? ui->focus_layer_id : 0;
}

uint32_t Focal_focusElement(const struct Focal_UI *ui)
{
    return ui ? ui->focus_element : 0;
}

int Focal_placementPending(const struct Focal_UI *ui)
{
    return ui ? ui->placing_count : 0;
}

int Focal_placementPendingNextFrame(const struct Focal_UI *ui)
{
    return ui ? ui->next_placing_count : 0;
}

uint32_t Focal_Gesture_hitElement(const struct Focal_UI *ui)
{
    return ui ? ui->gestures.hit_element : 0;
}

uint32_t Focal_GestureAttachment_count(const struct Focal_UI *ui)
{
    uint32_t count = 0;
    if (!ui) return 0;
    for (unsigned int i = 0; i < ui->gestures.attachment_capacity; ++i)
        count += ui->gestures.attachments[i].id != 0;
    return count;
}

uint32_t Focal_pendingOwnerCount(const struct Focal_UI *ui)
{
    return ui ? ui->pending_count : 0;
}

void Focal_layoutBeginFrame(struct Focal_UI *ui)
{
    if (!ui) return;
    Focal_LayerLayout_beginFrame(&ui->layout);
    ui->frame_stages = 0;
}

unsigned int Focal_frameStages(const struct Focal_UI *ui) { return ui->frame_stages; }

void Focal_setGestureObserver(struct Focal_UI *ui,
                                 Focal_GestureObserver observer,
                                 void *context)
{
    if (!ui) return;
    ui->gestures.observe = observer;
    ui->gestures.observe_context = context;
}

int Focal_workPending(const struct Focal_UI *ui)
{
    if (!ui) return 0;
    const uint32_t signals = __sync_fetch_and_add((volatile uint32_t *)&ui->signals, 0);
    if (!ui->work_due && !(signals & ui->work_wake)) return 0;
    Focal_frameWork.table_slots += FOCAL_RECORDS;
    for (unsigned int i = 0; i < FOCAL_RECORDS; ++i) {
        const struct Focal_Record *record = ui->records[i];
        if (!record || !record->active ||
            record->running) continue;
        const struct Focal_WorkRecord *work = &record->work;
        if (work->fn && (work->due || (work->wake & signals))) return 1;
    }
    return 0;
}

int Focal_pending(const struct Focal_UI *ui)
{
    return ui && (ui->moving_count || ui->placing_count || ui->next_placing_count ||
        (ui->root && !ui->root_valid) || Focal_workPending(ui));
}

void Focal_signal(struct Focal_UI *ui, uint32_t mask)
{
    if (ui && mask) __sync_fetch_and_or(&ui->signals, mask);
}

static struct Focal_ScopeMark enter_record_scope(struct Focal_UI *ui,
                                                const struct Focal_Record *record)
{
    struct Focal_ScopeMark mark = {{0}, Focal_scopeID(), ui->scope_pass, ui->scope_name};
    ui->scope = record->scope;
    return mark;
}

void Focal_observe(void *state, enum Focal_ObserveOrder order, Focal_ObserveFn fn)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    struct Focal_Record *record = Focal__recordOf(ui, state);
    if (!record) { ui->error = 1; ui->error_name = "Focal_observe.record"; return; }
    record->observer = fn;
    record->observer_order = (uint8_t)order;
    record->theme = Focal_theme();
}

static void run_observers(void *context)
{
    struct Focal_UI *ui = context;
    for (unsigned int order = FOCAL_OBSERVE_CONTENT; order <= FOCAL_OBSERVE_SUMMARY; ++order) {
        Focal_frameWork.table_slots += FOCAL_RECORDS;
        for (unsigned int i = 0; i < FOCAL_RECORDS; ++i) {
            struct Focal_Record *record = ui->records[i];
            if (!record || !record->active ||
                record->running || record->suspended || !record->observer ||
                record->observer_order != order) continue;
            struct Focal_ScopeMark scope = enter_record_scope(ui, record);
            struct Focal_ThemeMark theme = Focal_themeEnter(record->theme);
            record->observer(record->data);
            Focal_themeLeave(theme);
            Focal_scopeLeave(scope);
        }
    }
}

void Focal_runObservers(struct Focal_UI *ui)
{
    Focal_step(ui, run_observers, ui);
}

static void run_work(struct Focal_UI *ui)
{
    const uint32_t signals = __sync_lock_test_and_set(&ui->signals, 0);
    if (!ui->work_due && !(signals & ui->work_wake)) return;
    /* Collected again from the records this pass leaves. A callback's own
     * registrations, and a record a removal moves to a bucket already
     * visited, note themselves. */
    ui->work_due = 0;
    ui->work_wake = 0;
    Focal_frameWork.table_slots += FOCAL_RECORDS;
    for (unsigned int i = 0; i < FOCAL_RECORDS; ++i) {
        struct Focal_Record *record = ui->records[i];
        if (!record) continue;
        if (!record->active ||
            record->running || record->suspended || !record->work.fn ||
            (!record->work.due && !(record->work.wake & signals))) {
            Focal__noteWork(ui, record);
            continue;
        }
        Focal_WorkFn fn = record->work.fn;
        const uint32_t generation = record->generation;
        record->work.due = 0;
        struct Focal_ScopeMark scope = enter_record_scope(ui, record);
        struct Focal_ThemeMark theme = Focal_themeEnter(record->theme);
        int owed = fn(record->data);
        Focal_themeLeave(theme);
        Focal_scopeLeave(scope);
        if (ui->records[i] != record || record->generation != generation ||
            !record->active || record->running || record->work.fn != fn) continue;
        if (!owed) record->work = (struct Focal_WorkRecord){0};
        Focal__noteWork(ui, record);
    }
}

uint32_t Focal_focusedLayer(void)
{
    if (!current_ui) { Focal_contextError(); return 0; }
    return current_ui->focus_layer_id;
}

Clay_Dimensions Focal_measureText(Clay_StringSlice text,
                                   Clay_TextElementConfig *config)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return (Clay_Dimensions){0}; }
    if (!ui->layout.hooks.measure) return (Clay_Dimensions){0};
    return ui->layout.hooks.measure(text, config, ui->layout.hooks.measure_context);
}

int Focal_measureEstimated(void)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return 0; }
    return ui->layout.hooks.estimated ?
        ui->layout.hooks.estimated(ui->layout.hooks.measure_context) : 0;
}

void Focal_remeasureOnArrival(void)
{
    if (!current_ui) { Focal_contextError(); return; }
    current_ui->remeasure = 1;
}

int Focal_prefetchText(Clay_StringSlice text, const Clay_TextElementConfig *config)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return 0; }
    return ui->layout.hooks.prefetch &&
        ui->layout.hooks.prefetch(text, config, ui->layout.hooks.prefetch_context);
}

uint16_t Focal_Layer_index(uint32_t id)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return FOCAL_LAYER_NONE; }
    return Focal_Layer_find(ui->tree, id);
}

uint32_t Focal_Layer_contentRevision(uint32_t id)
{
    uint16_t index = Focal_Layer_index(id);
    return index == FOCAL_LAYER_NONE ? 0 : current_ui->tree->layers[index].model.content_revision;
}

float Focal_Layer_width(uint32_t id)
{
    struct Focal_UI *ui = current_ui;
    uint16_t layer;
    if (!ui) { Focal_contextError(); return 0.0f; }
    layer = Focal_Layer_find(ui->tree, id);
    return layer == FOCAL_LAYER_NONE ? 0.0f : ui->tree->layers[layer].model.width;
}

int Focal_Layer_boundsIn(uint32_t id, uint32_t space, Clay_BoundingBox *out)
{
    struct Focal_UI *ui = current_ui;
    if (out) *out = (Clay_BoundingBox){0};
    if (!ui) { Focal_contextError(); return 0; }
    uint16_t layer = Focal_Layer_find(ui->tree, id);
    if (layer == FOCAL_LAYER_NONE) return 0;
    const struct Focal_Layer *box = &ui->tree->layers[layer];
    if (box->model.width <= 0 || box->model.height <= 0) return 0;
    struct Focal_LayerMap frame;
    Focal_Layer_frameMap(ui->tree, layer, &frame);
    if (space) {
        const uint16_t reference = Focal_Layer_find(ui->tree, space);
        if (reference == FOCAL_LAYER_NONE) return 0;
        struct Focal_LayerMap origin;
        Focal_Layer_contentMap(ui->tree, reference, &origin);
        if (origin.scale_x == 0 || origin.scale_y == 0) return 0;
        frame.x = (frame.x - origin.x) / origin.scale_x;
        frame.y = (frame.y - origin.y) / origin.scale_y;
        frame.scale_x /= origin.scale_x;
        frame.scale_y /= origin.scale_y;
    }
    if (out) *out = (Clay_BoundingBox){frame.x, frame.y,
        box->model.width * frame.scale_x, box->model.height * frame.scale_y};
    return 1;
}

int Focal_Layer_bounds(uint32_t id, Clay_BoundingBox *out)
{
    return Focal_Layer_boundsIn(id, 0, out);
}

int Focal_Layer_clipBounds(uint32_t id, Clay_BoundingBox *out)
{
    struct Focal_UI *ui = current_ui;
    if (!ui || !out) return 0;
    uint16_t layer = Focal_Layer_find(ui->tree, id);
    if (layer == FOCAL_LAYER_NONE) return 0;
    float left = 0, top = 0, right = ui->tree->layers[0].model.width,
          bottom = ui->tree->layers[0].model.height;
    for (uint16_t parent = ui->tree->layers[layer].model.parent;
         parent < ui->tree->count; parent = ui->tree->layers[parent].model.parent) {
        const struct Focal_Layer *clip = &ui->tree->layers[parent];
        if (!(clip->model.flags & FOCAL_LAYER_MASKS_TO_BOUNDS)) continue;
        struct Focal_LayerMap map;
        Focal_Layer_frameMap(ui->tree, parent, &map);
        const float end_x = map.x + clip->model.width * map.scale_x;
        const float end_y = map.y + clip->model.height * map.scale_y;
        if (left < map.x) left = map.x;
        if (top < map.y) top = map.y;
        if (right > end_x) right = end_x;
        if (bottom > end_y) bottom = end_y;
    }
    *out = (Clay_BoundingBox){left, top, right - left, bottom - top};
    return right > left && bottom > top;
}

void Focal_Layer_position(uint16_t layer, float *x, float *y)
{
    struct Focal_UI *ui = current_ui;
    if (x) *x = 0.0f;
    if (y) *y = 0.0f;
    if (!ui) { Focal_contextError(); return; }
    if (layer >= ui->tree->count) { ui->error = 1; ui->error_name = "Focal_Layer_position"; return; }
    if (x) *x = ui->tree->layers[layer].model.position_x;
    if (y) *y = ui->tree->layers[layer].model.position_y;
}

void Focal_invalidateCurrent(void)
{
    if (!current_ui) { Focal_contextError(); return; }
    Focal_invalidate(current_ui);
}

void Focal_reflectLayer(uint16_t layer)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    if (layer >= ui->tree->count) { ui->error = 1; ui->error_name = "Focal_reflectLayer"; return; }
    const struct Focal_Layer *value = &ui->tree->layers[layer];
    Focal_Layer_setScale(ui->tree, layer, -1.0f, 1.0f,
                        value->model.width / 2.0f, value->model.height / 2.0f);
}

void Focal_setLayerOpacity(uint16_t layer, float opacity)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    if (layer >= ui->tree->count) { ui->error = 1; ui->error_name = "Focal_setLayerOpacity"; return; }
    Focal_Layer_setOpacity(ui->tree, layer, opacity);
}

struct Focal_LayerTree *Focal_layerTree(void)
{
    if (!current_ui) { Focal_contextError(); return 0; }
    return current_ui->tree;
}

uint32_t Focal_layerId(uint16_t index)
{
    struct Focal_LayerTree *tree = Focal_layerTree();
    if (!tree || index >= tree->count) return 0;
    return tree->layers[index].model.id;
}

void Focal_setLayerFrame(uint16_t layer, float x, float y, float width,
                         float height)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    if (layer >= ui->tree->count) { ui->error = 1; ui->error_name = "Focal_setLayerFrame"; return; }
    Focal_Layer_setFrame(ui->tree, layer, x, y, width, height);
}

void Focal_setLayerPosition(uint16_t layer, float x, float y)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    if (layer >= ui->tree->count) { ui->error = 1; ui->error_name = "Focal_setLayerPosition"; return; }
    Focal_Layer_setPosition(ui->tree, layer, x, y);
}

void Focal_setLayerScale(uint16_t layer, float scale_x, float scale_y)
{
    struct Focal_UI *ui = current_ui;
    const struct Focal_Layer *value;
    if (!ui) { Focal_contextError(); return; }
    if (layer >= ui->tree->count) { ui->error = 1; ui->error_name = "Focal_setLayerScale"; return; }
    /* Scaled about its own center, as a pressed element grows from its
     * middle rather than its corner. */
    value = &ui->tree->layers[layer];
    Focal_Layer_setScale(ui->tree, layer, scale_x, scale_y,
                         value->model.width * 0.5f, value->model.height * 0.5f);
}

void Focal_setLayerScaleAbout(uint16_t layer, float scale_x, float scale_y,
                              float anchor_x, float anchor_y)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    if (layer >= ui->tree->count) { ui->error = 1; ui->error_name = "Focal_setLayerScaleAbout"; return; }
    Focal_Layer_setScale(ui->tree, layer, scale_x, scale_y, anchor_x, anchor_y);
}

static int in_subtree(const struct Focal_LayerTree *tree, uint16_t index, uint16_t subtree)
{
    while (index < tree->count && index != subtree) index = tree->layers[index].model.parent;
    return index == subtree;
}

void Focal_suspendSubtree(struct Focal_UI *ui, uint16_t subtree, uint32_t retained_id)
{
    if (!ui || subtree >= ui->tree->count || !retained_id) return;
    /* Rekeying empties the record's bucket, and the rest of its cluster moves
     * back into it: look at the same bucket again. */
    for (unsigned int i = 0; i < FOCAL_RECORDS;) {
        struct Focal_Record *record = ui->records[i];
        if (!record || !record->active || record->running || record->suspended ||
            (!in_subtree(ui->tree, record->layer, subtree) &&
             (!record->owned_layer_id ||
              !in_subtree(ui->tree, Focal_Layer_find(ui->tree, record->owned_layer_id),
                          subtree)))) {
            ++i;
            continue;
        }
        record->saved_scope = record->scope;
        record->saved_layer = record->layer;
        record->saved_layer_id = record->layer_id;
        if (!Focal__rekeyRecord(ui, record,
                Focal_scopeKeyed(record->scope, retained_id))) {
            ui->error = 1;
            ui->error_name = "Focal_suspendSubtree.full";
            record->saved_scope = 0;
            record->saved_layer = 0;
            record->saved_layer_id = 0;
            return;
        }
        record->layer = subtree;
        record->layer_id = retained_id;
        record->suspended = 1;
    }
}

void Focal_resumeSubtree(struct Focal_UI *ui, uint32_t retained_id)
{
    if (!ui || !retained_id) return;
    for (unsigned int i = 0; i < FOCAL_RECORDS;) {
        struct Focal_Record *record = ui->records[i];
        if (!record || !record->active || record->running || !record->suspended ||
            record->layer_id != retained_id) {
            ++i;
            continue;
        }
        const uint32_t scope = record->saved_scope;
        struct Focal_Record *duplicate = Focal__findRecord(ui, scope, record->site);
        if (duplicate && duplicate != record) {
            Focal__discardRecord(ui, duplicate);
            /* Its bucket may lie before this one: records can move there. */
            i = 0;
        }
        if (!Focal__rekeyRecord(ui, record, scope)) {
            ui->error = 1;
            ui->error_name = "Focal_resumeSubtree.full";
            return;
        }
        record->layer = record->saved_layer;
        record->layer_id = record->saved_layer_id;
        record->saved_scope = 0;
        record->saved_layer = 0;
        record->saved_layer_id = 0;
        record->suspended = 0;
    }
}

void Focal_own(uint32_t layer_id, Focal_Responder respond,
                Focal_Motion move, Focal_Place place, void *state)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    struct Focal_Owner *owner;
    if (ui->pending_count == FOCAL_PASS_OWNERS) {
        ui->error = 1;
        ui->error_name = "Focal_own";
        return;
    }
    owner = &ui->pending[ui->pending_count++];
    owner->id = layer_id;
    owner->respond = respond;
    owner->move = move;
    owner->place = place;
    owner->state = state;
    /* An inline layer can retain the record behind its responder even when
     * the component was declared by an ancestor's layout pass. */
    struct Focal_Record *record = Focal__recordOf(ui, state);
    if (record) record->owned_layer_id = layer_id;
}

void Focal_ownRoot(Focal_Responder respond, void *state)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    Focal_own(ui->tree->layers[0].model.id, respond, 0, 0, state);
}

void Focal_onCleanup(void *state, Focal_Cleanup cleanup)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    if (!state || !cleanup) {
        ui->error = 1;
        ui->error_name = "Focal_onCleanup";
        return;
    }
    struct Focal_Record *record = Focal__recordOf(ui, state);
    if (record) {
        record->cleanup = cleanup;
        return;
    }
    ui->error = 1;
    ui->error_name = "Focal_onCleanup";
}

void Focal_relayout(const void *state)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    if (!state) { ui->error = 1; ui->error_name = "Focal_relayout"; return; }
    note_layout_request(ui);
    uint16_t index;
    uint32_t layer_id;
    const struct Focal_Record *record = Focal__recordOf(ui, state);
    if (!record) { ui->error = 1; ui->error_name = "Focal_relayout.record"; return; }
    index = record->layer;
    layer_id = record->layer_id;
    if (!Focal_Layer_holds(ui->tree, index, layer_id)) return;
    /* The layer and its ancestors laid out alone lay out again. */
    while (index != FOCAL_LAYER_NONE && index < ui->tree->count) {
        if (ui->layout.roots[index].id) ui->layout.roots[index] = (struct Focal_LayerMemo){0};
        index = ui->tree->layers[index].model.parent;
    }
    ui->root_valid = 0;
}

void Focal_restoreFocus(uint32_t layer_id, uint32_t element)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    ui->focus_layer_id = layer_id;
    ui->focus_element = element;
}

void Focal__focus(struct Focal_UI *ui, uint32_t layer_id, uint32_t element, int reveal)
{
    uint16_t before = Focal_Layer_find(ui->tree, ui->focus_layer_id), after;
    if (ui->focus_layer_id == layer_id && ui->focus_element == element) return;
    Focal_restoreFocus(layer_id, element);
    after = Focal_Layer_find(ui->tree, layer_id);
    /* Owners that show focus place their decorations again. */
    if (before != FOCAL_LAYER_NONE) Focal_setNeedsPlace(before);
    if (after != FOCAL_LAYER_NONE) Focal_setNeedsPlace(after);
    if (reveal) Focal__revealFocus(ui);
}

void Focal_focus(uint32_t layer_id, uint32_t element)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    Focal__focus(ui, layer_id, element, 1);
}

int Focal_focused(uint32_t element)
{
    const struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return 0; }
    return ui->focus_element == element;
}

/* Records whose layer is gone, which no later pass of it would reclaim. */
static void reclaim_orphans(struct Focal_UI *ui)
{
    Focal__reclaimOrphanRecords(ui);
    Focal_Gesture_reclaim(ui);
}

/* Run each queued owner's callback; those that report more work stay queued
 * for the next frame. Owners queued while the phase runs run in it. */
static int run_queue(struct Focal_UI *ui, uint16_t *queue, uint8_t *count,
                     int placing, double now_ms)
{
    uint16_t again[FOCAL_QUEUE];
    unsigned int i, j, kept = 0;
    int ran = 0;
    ui->running_queue = queue;
    for (i = 0; i < *count; ++i) {
        const struct Focal_Owner *owner = owner_of(ui, queue[i]);
        int more;
        ui->running_index = (uint8_t)i;
        if (!owner) continue;
        ran = 1;
#ifdef X70MOD_DEBUG
        ui->motion_relayout = 0;
#endif
        more = placing ? (owner->place ? owner->place(owner->state, queue[i], now_ms) : 0)
                       : (owner->move ? owner->move(owner->state, queue[i], now_ms) : 0);
#ifdef X70MOD_DEBUG
        if (more && ui->motion_relayout) {
            ui->error = 1;
            ui->error_name = "Focal_relayout.motion";
        }
#endif
        /* An owner that ran twice in the phase waits once for the next frame. */
        for (j = 0; more && j < kept; ++j)
            if (again[j] == queue[i]) more = 0;
        if (more) again[kept++] = queue[i];
    }
    ui->running_queue = 0;
    memcpy(queue, again, kept * sizeof *queue);
    *count = (uint8_t)kept;
    return ran;
}

static int dispatch(struct Focal_UI *ui, struct Focal_Event *event);

/* Keys that waited for a route's layout or for a named focus target. */
static void deliver_waiting(struct Focal_UI *ui)
{
    struct Focal_Event waiting[FOCAL_WAITING_EVENTS];
    unsigned int count = ui->waiting_count;
    if (!count) return;
    memcpy(waiting, ui->waiting, count * sizeof waiting[0]);
    ui->waiting_count = 0;
    for (unsigned int i = 0; i < count; ++i) {
        if (!ui->waiting_for_layout && ui->focus_layer_id &&
            Focal_Layer_find(ui->tree, ui->focus_layer_id) == FOCAL_LAYER_NONE) continue;
        (void)dispatch(ui, &waiting[i]);
    }
}

/* Scanout only publishes this pass's acknowledgment. Consume it while the
 * UI owns the tree, before layout can ask for another presentation. */
static void apply_presentation(struct Focal_UI *ui)
{
    if (!__sync_lock_test_and_set(&ui->drawing.presented, 0)) return;
    ui->presented_since = 1;
    if (ui->presentation_waiting && ui->drawing.sequence &&
        (int32_t)(ui->drawing.sequence - ui->presentation_requested) >= 0) {
        ui->presentation_waiting = 0;
    }
}

int Focal_Presentation_waiting(const struct Focal_UI *ui)
{
    return ui->presentation_waiting;
}

const struct Focal_FramePass *Focal_captureFrame(struct Focal_UI *ui)
{
    apply_presentation(ui);
    ui->drawing = (struct Focal_FramePass){
        .sequence = ui->frame_sequence,
        .waiting = ui->presentation_waiting,
    };
    return &ui->drawing;
}

void Focal_frameDrawn(struct Focal_UI *ui, uint32_t sequence)
{
    if (sequence == ui->drawing.sequence)
        __sync_lock_test_and_set(&ui->drawing.drawn, 1);
}

void Focal_framePresented(struct Focal_UI *ui, uint32_t now_ms)
{
    if (!__sync_lock_test_and_set(&ui->drawing.drawn, 0)) return;
    ui->drawing.presented_ms = now_ms;
    __sync_lock_test_and_set(&ui->drawing.presented, 1);
}

void Focal_runWork(struct Focal_UI *ui, double now_ms)
{
    struct Focal_UI *outer = current_ui;
    current_ui = ui;
    ui->now_ms = now_ms;
    run_work(ui);
    current_ui = outer;
    finish_context(ui);
}

static int frame(struct Focal_UI *ui, Focal_LayerComponent root,
                 const void *props, uint32_t revision, double now_ms, int work)
{
    struct Focal_UI *outer = current_ui;
    int changed = 0;
    apply_presentation(ui);
    current_ui = ui;
    if (!++ui->frame_sequence) ++ui->frame_sequence;
    ui->now_ms = now_ms;
    if (work) run_work(ui);
    ui->framing = 1;
    start_presented(ui);
    for (unsigned int i = 0; i < ui->next_placing_count; ++i)
        Focal_setNeedsPlace(ui->next_placing[i]);
    ui->next_placing_count = 0;
    /* What waits already is placed after what this frame's layout declares: a
     * list after its scroll view, which first takes the content's new length. */
    uint16_t waiting[FOCAL_QUEUE];
    const unsigned int waiting_count = ui->placing_count;
    memcpy(waiting, ui->placing, waiting_count * sizeof waiting[0]);
    ui->placing_count = 0;
    Focal_LayerLayout_beginFrame(&ui->layout);
    if (!ui->root_valid || root != ui->root || revision != ui->root_revision) {
        ui->waiting_for_layout = 0;
        ui->root = root;
        ui->root_props = props;
        ui->root_revision = revision;
        ui->root_valid = 1;
        ui->pending_count = 0;
        ui->frame_stages |= FOCAL_FRAME_LAID_OUT;
        if (Focal_LayerLayout_run(&ui->layout, 0, root, props)) {
            /* Try again next frame; what did lay out is kept. */
            ui->root_valid = 0;
            ui->error = ui->layout.error ? ui->layout.error : 1;
        }
        reclaim_orphans(ui);
    }
    for (unsigned int i = 0; i < waiting_count; ++i) Focal_setNeedsPlace(waiting[i]);
    start_timed(ui, now_ms);
    if (ui->moving_count || ui->placing_count) ui->frame_stages |= FOCAL_FRAME_PLACED;
    changed |= run_queue(ui, ui->moving, &ui->moving_count, 0, now_ms);
    changed |= run_queue(ui, ui->placing, &ui->placing_count, 1, now_ms);
    /* A component can defer for another layout while its anchor is placed.
     * A queued action can also open another route during delivery. */
    if (!ui->waiting_for_layout) deliver_waiting(ui);
    /* Focus cannot stay on a layer that layout no longer declares: every
     * event would wait for that layer. Nothing is focused instead, and the
     * next pass lets whatever claims focus take it: every layer declares
     * again, as one this pass declared left focus to the layer then set. */
    if (ui->layout.laid_out && !ui->waiting_for_layout && ui->focus_layer_id &&
        Focal_Layer_find(ui->tree, ui->focus_layer_id) == FOCAL_LAYER_NONE) {
        ui->focus_layer_id = ui->focus_element = 0;
        for (uint16_t index = 0; index < ui->tree->count; ++index)
            ui->layout.roots[index] = (struct Focal_LayerMemo){0};
        ui->root_valid = 0;
    }
    if (ui->layout.laid_out && ui->activation_layer_id &&
        Focal_Layer_find(ui->tree, ui->activation_layer_id) == FOCAL_LAYER_NONE)
        ui->activation_layer_id = ui->activation_element = 0;
    if (ui->layout.laid_out) changed = 1;
    ui->framing = 0;
    current_ui = outer;
    finish_context(ui);
    return changed || Focal_pending(ui);
}

int Focal_hasContext(void) { return current_ui && current_ui->tree; }

uint32_t Focal_framePass(void)
{
    return current_ui && current_ui->framing ? current_ui->frame_sequence : 0;
}

int Focal_frame(struct Focal_UI *ui, Focal_LayerComponent root,
                 const void *props, uint32_t revision, double now_ms)
{
    return frame(ui, root, props, revision, now_ms, 1);
}

int Focal_layoutFrame(struct Focal_UI *ui, Focal_LayerComponent root,
                       const void *props, uint32_t revision, double now_ms)
{
    return frame(ui, root, props, revision, now_ms, 0);
}

void Focal_step(struct Focal_UI *ui, Focal_StepFn step, void *context)
{
    struct Focal_UI *outer = current_ui;
    if (!ui || !step) { if (ui) ui->error = 1; return; }
    current_ui = ui;
    step(context);
    current_ui = outer;
    finish_context(ui);
}

/* Deliver up the responder chain from `layer`; the handling slot, or
 * FOCAL_LAYER_NONE. */
static uint16_t deliver(struct Focal_UI *ui, uint16_t layer,
                        const struct Focal_Event *event)
{
    while (layer != FOCAL_LAYER_NONE && layer < ui->tree->count) {
        const struct Focal_Owner *owner = owner_of(ui, layer);
        if (owner && owner->respond &&
            owner->respond(owner->state, layer, event))
            return layer;
        layer = ui->tree->layers[layer].model.parent;
    }
    return FOCAL_LAYER_NONE;
}


int Focal_dispatch(struct Focal_UI *ui, struct Focal_Event *event)
{
    struct Focal_UI *outer = current_ui;
    const double frame_ms = ui->now_ms;
    int handled;
    current_ui = ui;
    ui->event_placed = 0;
    ui->event_quiet = 0;
    /* What a handler starts, it starts at the event's time: Focal_nowMs()
     * is otherwise the last frame's, which may be long past for a key that
     * ends an idle screen, and motion begun then would end at once. */
    if (event->time_ms) ui->now_ms = event->time_ms;
    handled = dispatch(ui, event);
    ui->now_ms = frame_ms;
    current_ui = outer;
    finish_context(ui);
    return handled;
}

int Focal_eventPlaced(const struct Focal_UI *ui)
{
    return ui && ui->event_placed;
}

unsigned int Focal_droppedEvents(const struct Focal_UI *ui)
{
    return ui ? ui->dropped_events : 0;
}

int Focal_eventAddTurn(struct Focal_Event *newest, const struct Focal_Event *event)
{
    int amount;
    if (event->kind != FOCAL_ADJUST || newest->kind != FOCAL_ADJUST ||
        newest->dial != event->dial || newest->priority_only != event->priority_only)
        return 0;
    amount = newest->amount + event->amount;
    if (amount < INT16_MIN || amount > INT16_MAX) return 0;
    newest->amount = (int16_t)amount;
    newest->time_ms = event->time_ms;
    return 1;
}

void Focal_quietEvent(void)
{
    if (current_ui) current_ui->event_quiet = 1;
}

int Focal_eventQuiet(const struct Focal_UI *ui)
{
    return ui && ui->event_quiet;
}

int Focal_dispatchCurrent(struct Focal_Event *event)
{
    if (!current_ui) { Focal_contextError(); return 0; }
    return Focal_dispatch(current_ui, event);
}

void Focal_waitForLayout(void)
{
    struct Focal_UI *ui = current_ui;
    if (!ui) { Focal_contextError(); return; }
    ui->waiting_for_layout = 1;
    Focal_invalidate(ui);
}

void Focal_prioritizeLayer(uint32_t layer_id)
{
    if (!current_ui) { Focal_contextError(); return; }
    current_ui->priority_layer_id = layer_id;
}

static int inside_layer(const struct Focal_LayerTree *tree, uint16_t layer, uint16_t root)
{
    while (layer != FOCAL_LAYER_NONE && layer < tree->count) {
        if (tree->layers[layer].model.flags & FOCAL_LAYER_HIDDEN) return 0;
        if (layer == root) return 1;
        layer = tree->layers[layer].model.parent;
    }
    return 0;
}

/* Visit children in reverse sibling order, then their parent. */
static int priority_respond(struct Focal_UI *ui, uint16_t layer,
                            struct Focal_Event *event)
{
    const struct Focal_Owner *owner;
    uint16_t next;
    if (layer == FOCAL_LAYER_NONE) return 0;
    next = ui->tree->layers[layer].model.next_sibling;
    if (priority_respond(ui, next, event)) return 1;
    if (ui->tree->layers[layer].model.flags & FOCAL_LAYER_HIDDEN) return 0;
    if (priority_respond(ui, ui->tree->layers[layer].model.first_child, event)) return 1;
    owner = owner_of(ui, layer);
    event->layer = layer;
    return owner && owner->respond && owner->respond(owner->state, layer, event);
}

static int activation_feedback(struct Focal_UI *ui, struct Focal_Event *event)
{
    const int down = event->kind == FOCAL_ACTIVATE_DOWN;
    const uint32_t id = down ? ui->focus_layer_id : ui->activation_layer_id;
    if (!id) return 0;
    const uint16_t layer = Focal_Layer_find(ui->tree, id);
    const struct Focal_Owner *owner = owner_of(ui, layer);
    event->element = down ? ui->focus_element : ui->activation_element;
    event->layer = layer;
    if (down) {
        uint16_t priority = ui->priority_layer_id ?
            Focal_Layer_find(ui->tree, ui->priority_layer_id) : FOCAL_LAYER_NONE;
        if (priority != FOCAL_LAYER_NONE && ui->tree->layers[priority].model.flags & FOCAL_LAYER_HIDDEN)
            priority = FOCAL_LAYER_NONE;
        if (ui->waiting_for_layout ||
            !inside_layer(ui->tree, layer, priority == FOCAL_LAYER_NONE ? 0 : priority)) return 0;
        if (ui->activation_layer_id) return 0;
    } else {
        ui->activation_layer_id = ui->activation_element = 0;
    }
    if (!owner || !owner->respond || !owner->respond(owner->state, layer, event)) return 0;
    if (down) {
        ui->activation_layer_id = id;
        ui->activation_element = event->element;
    }
    ui->event_placed = 1;
    return 1;
}

static int dispatch(struct Focal_UI *ui, struct Focal_Event *event)
{
    uint16_t target;
    if (event->kind == FOCAL_TOUCHES) {
        Focal_Gesture_frame(ui, event->touches);
        return 1;
    }
    if (event->kind == FOCAL_POINTER_HOVER) {
        Focal_Gesture_hover(ui, event->pointer_x, event->pointer_y, event->pointer_inside);
        return 1;
    }
    if (event->kind == FOCAL_ACTIVATE_DOWN || event->kind == FOCAL_ACTIVATE_UP)
        return activation_feedback(ui, event);
    target = Focal_Layer_find(ui->tree, ui->focus_layer_id);
    if (ui->priority_layer_id) {
        uint16_t priority = Focal_Layer_find(ui->tree, ui->priority_layer_id);
        if (priority != FOCAL_LAYER_NONE &&
            !(ui->tree->layers[priority].model.flags & FOCAL_LAYER_HIDDEN)) {
            if (inside_layer(ui->tree, target, priority)) {
                if (event->priority_only) {
                    uint16_t layer = target;
                    event->element = ui->focus_element;
                    event->layer = target;
                    while (layer != FOCAL_LAYER_NONE) {
                        const struct Focal_Owner *owner = owner_of(ui, layer);
                        if (owner && owner->respond && owner->respond(owner->state, layer, event)) return 1;
                        if (layer == priority) break;
                        layer = ui->tree->layers[layer].model.parent;
                    }
                    return 0;
                }
            } else {
                const struct Focal_Owner *owner;
                event->element = 0;
                event->layer = priority;
                if (priority_respond(ui, ui->tree->layers[priority].model.first_child, event)) return 1;
                owner = owner_of(ui, priority);
                event->layer = priority;
                if (owner && owner->respond && owner->respond(owner->state, priority, event)) return 1;
            }
        }
    }
    if (event->priority_only) return 0;
    if (event->kind != FOCAL_KEY &&
        (ui->waiting_for_layout ||
         (target == FOCAL_LAYER_NONE && ui->focus_layer_id))) {
        if (ui->waiting_count < FOCAL_WAITING_EVENTS) {
            ui->waiting[ui->waiting_count++] = *event;
            return 1;
        }
        /* Full: the key is still this UI's, whose focus is on its way. */
        if (!Focal_eventAddTurn(&ui->waiting[ui->waiting_count - 1u], event))
            ++ui->dropped_events;
        return 1;
    }
    /* Nothing is focused: the root's responder decides. */
    if (target == FOCAL_LAYER_NONE) target = 0;
    event->element = ui->focus_element;
    event->layer = target;
    return deliver(ui, target, event) != FOCAL_LAYER_NONE;
}
