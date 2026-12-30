/* Identity scopes, FOCAL_STATE records and the theme context. */
#include "ui_internal.h"
#include <limits.h>
#include <string.h>

static uint32_t mix(uint32_t scope, uintptr_t key)
{
    uint32_t folded = (uint32_t)key;
#if UINTPTR_MAX > 0xffffffffu
    folded ^= (uint32_t)(key >> 32) * 0x85ebca6bu;
#endif
    uint32_t hash = scope ^ (folded + 0x9e3779b9u + (scope << 6) + (scope >> 2));
    hash ^= hash >> 16;
    hash *= 0x7feb352du;
    hash ^= hash >> 15;
    return hash ? hash : 1u;
}

Clay_ElementId Focal_id(uint32_t scope, Clay_String label)
{
    return Clay__HashString(label, scope);
}

uint32_t Focal_scopeKeyed(uint32_t scope, uint32_t key)
{
    return mix(scope, key);
}

Clay_ElementId Focal_idIndexed(uint32_t scope, Clay_String label, uint32_t index)
{
    return Focal_id(Focal_scopeKeyed(scope, index), label);
}

uint32_t Focal_childID(uint32_t parent, uint32_t index)
{
    return Focal_scopeKeyed(parent, index);
}

static uint32_t scoped(uint32_t parent, uint32_t key, Clay_String name)
{
    return Focal_scopeKeyed(parent, name.chars ? Focal_id(parent, name).id : key);
}

/* The scope starts as the running layer's id in each pass. */
static uint32_t *scope_of(struct Focal_UI *ui)
{
    const uint16_t layer = ui->layout.running;
    if (ui->scope_pass != ui->layout.passes) {
        ui->scope_pass = ui->layout.passes;
        ui->scope = layer == FOCAL_LAYER_NONE ? 0 : ui->tree->layers[layer].model.id;
        ui->scope_name = 0;
    }
    return &ui->scope;
}

uint32_t Focal_scope(struct Focal_ScopeCapability *capability)
{
    (void)capability;
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    return *scope_of(ui);
}

uint32_t Focal_scopeID(void)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    return *scope_of(ui);
}

struct Focal_ScopeMark Focal_scopeEnter(struct Focal_ScopeCapability *capability,
                                        uint32_t key, Clay_String name)
    FOCAL_CAPABILITY(no_thread_safety_analysis)
{
    (void)capability;
    struct Focal_UI *ui = Focal_current();
    struct Focal_ScopeMark mark = {0};
    if (!ui) { Focal_contextError(); return mark; }
    uint32_t *scope = scope_of(ui);
    mark = (struct Focal_ScopeMark){{0}, *scope, ui->scope_pass, ui->scope_name};
    *scope = scoped(*scope, key, name);
    if (name.chars) ui->scope_name = name.chars;
    return mark;
}

void Focal_scopeLeave(struct Focal_ScopeMark mark)
{
    struct Focal_UI *ui = Focal_current();
    if (!ui) return;
    /* A pass that began inside the block keeps its own scope. */
    if (ui->scope_pass != mark.pass) return;
    ui->scope = mark.scope;
    ui->scope_name = mark.name;
}

void Focal__scopeExit(struct Focal_ScopeMark *mark)
    FOCAL_CAPABILITY(no_thread_safety_analysis)
{
    Focal_scopeLeave(*mark);
}

const struct Focal_Theme *Focal_theme(void)
{
    struct Focal_UI *ui = Focal_current();
    return ui ? (const struct Focal_Theme *)ui->layout.environment : 0;
}

struct Focal_ThemeMark Focal_themeEnter(const struct Focal_Theme *theme)
{
    struct Focal_UI *ui = Focal_current();
    struct Focal_ThemeMark mark = {0};
    if (!ui) { Focal_contextError(); return mark; }
    mark.previous = ui->layout.environment;
    ui->layout.environment = theme;
    return mark;
}

void Focal_themeLeave(struct Focal_ThemeMark mark)
{
    struct Focal_UI *ui = Focal_current();
    if (ui) ui->layout.environment = mark.previous;
}

void Focal__themeExit(struct Focal_ThemeMark *mark)
{
    Focal_themeLeave(*mark);
}

const char *Focal_errorName(const struct Focal_UI *ui)
{
    return ui ? ui->error_name : 0;
}

void Focal_setAllocator(struct Focal_UI *ui, void *(*allocate)(unsigned int bytes),
                        void (*release)(void *block))
{
    ui->allocate = allocate;
    ui->release = release;
    Focal_LayerLayout_setAllocator(&ui->layout, allocate, release);
}

uint32_t Focal_Record_peak(const struct Focal_UI *ui)
{
    return ui->record_peak;
}

static uint32_t record_hash(uint32_t scope, const void *site)
{
    return mix(scope, (uintptr_t)site);
}

static struct Focal_Record *record_find(struct Focal_UI *ui, uint32_t scope,
                                        const void *site, uint32_t hash)
{
    const unsigned int start = hash & (FOCAL_RECORDS - 1u);
    for (unsigned int probe = 0; probe < FOCAL_RECORDS; ++probe) {
        const unsigned int bucket = (start + probe) & (FOCAL_RECORDS - 1u);
        struct Focal_Record *record = ui->records[bucket];
        if (!record) return 0;
        if (record->running || !record->active)
            continue;
        if (record->hash == hash && record->scope == scope && record->site == site)
            return record;
    }
    return 0;
}

/* The hash table indexes stable allocations. Reclaiming a bucket shifts
 * the rest of its cluster so a long session cannot fill the table with
 * deleted identities. */
static int record_insert(struct Focal_UI *ui, struct Focal_Record *record)
{
    const unsigned int mask = FOCAL_RECORDS - 1u;
    const unsigned int start = record->hash & mask;
    for (unsigned int probe = 0; probe < FOCAL_RECORDS; ++probe) {
        const unsigned int bucket = (start + probe) & mask;
        if (ui->records[bucket]) continue;
        ui->records[bucket] = record;
        record->bucket = (uint16_t)bucket;
        record->active = 1;
        ++ui->record_count;
        Focal__noteWork(ui, record);
        return 1;
    }
    return 0;
}

static void record_unlink(struct Focal_UI *ui, struct Focal_Record *record)
{
    const unsigned int mask = FOCAL_RECORDS - 1u;
    unsigned int hole = record->bucket;
    if (hole >= FOCAL_RECORDS || ui->records[hole] != record) return;
    ui->records[hole] = 0;
    for (unsigned int probe = 1, scan = (hole + 1u) & mask;
         probe < FOCAL_RECORDS && ui->records[scan]; ++probe, scan = (scan + 1u) & mask) {
        struct Focal_Record *held = ui->records[scan];
        const unsigned int home = held->hash & mask;
        if (((hole - home) & mask) >= ((scan - home) & mask)) continue;
        ui->records[hole] = held;
        held->bucket = (uint16_t)hole;
        Focal__noteWork(ui, held);
        ui->records[scan] = 0;
        hole = scan;
    }
    --ui->record_count;
    record->active = 0;
}

/* Check callback arguments by their address without reading memory preceding
 * an untrusted pointer. This index owns no state; rekeying leaves it alone. */
static unsigned int data_home(const void *data)
{
    return mix(0, (uintptr_t)data) & (FOCAL_RECORDS - 1u);
}

static int data_insert(struct Focal_UI *ui, struct Focal_Record *record)
{
    const unsigned int mask = FOCAL_RECORDS - 1u, home = data_home(record->data);
    for (unsigned int probe = 0; probe < FOCAL_RECORDS; ++probe) {
        unsigned int bucket = (home + probe) & mask;
        if (ui->data_records[bucket]) continue;
        ui->data_records[bucket] = record;
        record->data_bucket = (uint16_t)bucket;
        return 1;
    }
    return 0;
}

static void data_unlink(struct Focal_UI *ui, struct Focal_Record *record)
{
    const unsigned int mask = FOCAL_RECORDS - 1u;
    unsigned int hole = record->data_bucket;
    ui->data_records[hole] = 0;
    for (unsigned int probe = 1, scan = (hole + 1u) & mask;
         probe < FOCAL_RECORDS && ui->data_records[scan]; ++probe, scan = (scan + 1u) & mask) {
        struct Focal_Record *held = ui->data_records[scan];
        const unsigned int home = data_home(held->data);
        if (((hole - home) & mask) >= ((scan - home) & mask)) continue;
        ui->data_records[hole] = held;
        held->data_bucket = (uint16_t)hole;
        ui->data_records[scan] = 0;
        hole = scan;
    }
}

struct Focal_Record *Focal__findRecord(struct Focal_UI *ui, uint32_t scope,
                                       const void *site)
{
    return ui && site ? record_find(ui, scope, site, record_hash(scope, site)) : 0;
}

int Focal__rekeyRecord(struct Focal_UI *ui, struct Focal_Record *record,
                       uint32_t scope)
{
    const uint32_t old_scope = record->scope, old_hash = record->hash;
    record_unlink(ui, record);
    record->scope = scope;
    record->hash = record_hash(scope, record->site);
    if (record_insert(ui, record)) return 1;
    record->scope = old_scope;
    record->hash = old_hash;
    (void)record_insert(ui, record);
    return 0;
}

void *Focal_record(struct Focal_ScopeCapability *capability, const void *site,
                   unsigned int bytes)
{
    (void)capability;
    struct Focal_UI *ui = Focal_current();
    if (!ui) { Focal_contextError(); return 0; }
    const uint16_t layer = ui->layout.running;
    const uint32_t scope = *scope_of(ui);
    const uint32_t hash = record_hash(scope, site);
    struct Focal_Record *record;
    if (layer == FOCAL_LAYER_NONE || !site || !ui->allocate ||
        bytes > UINT_MAX - sizeof(struct Focal_Record)) {
        ui->error = 1;
        ui->error_name = "Focal_record";
        return 0;
    }
    record = record_find(ui, scope, site, hash);
    if (record) {
        if (record->seen_pass == ui->layout.passes) {
            /* Two declarations of one identity in a pass. */
            ui->error = 1;
            ui->error_name = ui->scope_name ? ui->scope_name : "Focal_record.duplicate";
            return 0;
        }
        record->seen_pass = ui->layout.passes;
        record->layer = layer;
        record->layer_id = ui->tree->layers[layer].model.id;
        return record->data;
    }
    record = ui->allocate((unsigned int)(sizeof *record + (bytes ? bytes : 1u)));
    if (!record) {
        ui->error = 1;
        ui->error_name = ui->scope_name ? ui->scope_name : "Focal_record.full";
        return 0;
    }
    memset(record, 0, sizeof *record + bytes);
    record->hash = hash;
    record->scope = scope;
    record->site = site;
    record->seen_pass = ui->layout.passes;
    record->generation = ++ui->record_generation;
    record->layer = layer;
    record->layer_id = ui->tree->layers[layer].model.id;
    record->bytes = bytes;
    if (!record_insert(ui, record) || !data_insert(ui, record)) {
        if (record->active) record_unlink(ui, record);
        ui->release(record);
        ui->error = 1;
        ui->error_name = ui->scope_name ? ui->scope_name : "Focal_record.full";
        return 0;
    }
    if (ui->record_count > ui->record_peak)
        ui->record_peak = (uint16_t)ui->record_count;
    return record->data;
}

struct Focal_Record *Focal__recordOf(struct Focal_UI *ui, const void *data)
{
    if (!ui || !data) return 0;
    const unsigned int mask = FOCAL_RECORDS - 1u, home = data_home(data);
    for (unsigned int probe = 0; probe < FOCAL_RECORDS; ++probe) {
        struct Focal_Record *record = ui->data_records[(home + probe) & mask];
        if (!record) break;
        if (record->data == data) return record->active && !record->running ? record : 0;
    }
    return 0;
}

/* Run a record's cleanup, keeping its data alive until the batch frees it:
 * one cleanup may name another record's root (a feature and its app). */
static void begin_release(struct Focal_Record *record)
{
    if (record->running) return;
    record->running = 1;
    if (record->cleanup) record->cleanup(record->data);
}

static void finish_release(struct Focal_UI *ui, struct Focal_Record *record)
{
    data_unlink(ui, record);
    record_unlink(ui, record);
    if (ui->release) ui->release(record);
}

void Focal__discardRecord(struct Focal_UI *ui, struct Focal_Record *record)
{
    if (!ui || !record || !record->active || record->running) return;
    begin_release(record);
    finish_release(ui, record);
}

void Focal__reclaimRecords(struct Focal_UI *ui, uint16_t layer, uint32_t pass)
{
    for (unsigned int i = 0; i < FOCAL_RECORDS; ++i) {
        struct Focal_Record *record = ui->records[i];
        if (record && record->active &&
            !record->running && !record->suspended && record->layer == layer &&
            record->seen_pass != pass)
            begin_release(record);
    }
    Focal__finishReleases(ui);
}

void Focal__reclaimOrphanRecords(struct Focal_UI *ui)
{
    for (unsigned int i = 0; i < FOCAL_RECORDS; ++i) {
        struct Focal_Record *record = ui->records[i];
        if (!record || !record->active ||
            record->running) continue;
        if (!Focal_Layer_holds(ui->tree, record->layer, record->layer_id))
            begin_release(record);
    }
    Focal__finishReleases(ui);
}

/* A leaving page keeps its display lists, but will never be live again. */
void Focal__retireSubtreeRecords(struct Focal_UI *ui, uint32_t retained_id)
{
    for (unsigned int i = 0; i < FOCAL_RECORDS; ++i) {
        struct Focal_Record *record = ui->records[i];
        if (record && record->active && record->suspended &&
            record->layer_id == retained_id) begin_release(record);
    }
    Focal__finishReleases(ui);
}

void Focal__releaseRecords(struct Focal_UI *ui)
{
    for (unsigned int i = 0; i < FOCAL_RECORDS; ++i) {
        struct Focal_Record *record = ui->records[i];
        if (record && record->active &&
            !record->running) begin_release(record);
    }
    Focal__finishReleases(ui);
}

/* The batch's cleanups have all run, so its records can give their memory
 * back: one cleanup may name another record's root (a feature and its app). */
void Focal__finishReleases(struct Focal_UI *ui)
{
    for (unsigned int i = 0; i < FOCAL_RECORDS;) {
        struct Focal_Record *record = ui->records[i];
        if (record && record->running) finish_release(ui, record);
        else ++i;
    }
}
