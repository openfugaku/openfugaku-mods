#include "fm_playback.h"

typedef char FM_PlaybackEntrySize[(sizeof(struct FM_PlaybackEntry) <= 32) ? 1 : -1];

struct FM_PlaybackSettings FM_Playback_defaults(void)
{
    struct FM_PlaybackSettings s = {
        .session_gap_minutes = 30, .group_gap_seconds = 2,
        .grouped = 1, .group_mask = 0xff, .cover = FM_PB_FIRST_PICK, .columns = 4, .thumb_info = FM_PB_INFO_MARKS,
        .group_opens = FM_PB_GROUP_KEY_FRAME,
        .xmp_sidecars = FM_PB_XMP_ON,
        .hud_histogram_mode = FM_PB_HIST_LUMA, .af_point = 1,
        .hud_pos = {
            [FM_PB_HUD_FRAME] = FM_PB_CORNER_TL,
            [FM_PB_HUD_MARKS] = FM_PB_CORNER_TR,
            /* As single view's default layout draws them (pictures.c hud()). */
            [FM_PB_HUD_DATE] = FM_PB_CORNER_TL,
            [FM_PB_HUD_EXPOSURE] = FM_PB_CORNER_BL,
            [FM_PB_HUD_LENS] = FM_PB_CORNER_OFF,
            [FM_PB_HUD_FILM] = FM_PB_CORNER_BR,
            [FM_PB_HUD_WB] = FM_PB_CORNER_OFF,
            [FM_PB_HUD_DR] = FM_PB_CORNER_OFF,
            [FM_PB_HUD_MODE_AF] = FM_PB_CORNER_OFF,
            [FM_PB_HUD_TONE] = FM_PB_CORNER_OFF,
            [FM_PB_HUD_FORMAT] = FM_PB_CORNER_TR,
            [FM_PB_HUD_HISTOGRAM] = FM_PB_CORNER_OFF,
        },
    };
    for (unsigned k = 0; k < FM_PB_HUD_ITEMS; ++k) s.hud_order[k] = (uint8_t)k;
    return s;
}

/* The order is a bit set over the items. */
typedef char FM_PlaybackHudOrderItems[FM_PB_HUD_ITEMS <= 31 ? 1 : -1];

int FM_Playback_hudOrderValid(const uint8_t *order)
{
    unsigned seen = 0;
    for (unsigned k = 0; k < FM_PB_HUD_ITEMS; ++k) {
        if (order[k] >= FM_PB_HUD_ITEMS) return 0;
        seen |= 1u << order[k];
    }
    return seen == (1u << FM_PB_HUD_ITEMS) - 1u;
}

int FM_Playback_hudOrderDefault(const struct FM_PlaybackSettings *s)
{
    uint8_t next[FM_PB_CORNERS] = {0};
    for (unsigned k = 0; k < FM_PB_HUD_ITEMS; ++k) {
        const uint8_t item = s->hud_order[k], zone = s->hud_pos[item];
        if (zone == FM_PB_CORNER_OFF || zone >= FM_PB_CORNERS) continue;
        if (item < next[zone]) return 0;
        next[zone] = (uint8_t)(item + 1u);
    }
    return 1;
}

int FM_Playback_hudMove(struct FM_PlaybackSettings *s, uint8_t item, enum FM_PlaybackKey direction)
{
    if (item >= FM_PB_HUD_ITEMS || !FM_Playback_hudOrderValid(s->hud_order)) return 0;
    const uint8_t zone = s->hud_pos[item];
    if (zone == FM_PB_CORNER_OFF || zone >= FM_PB_CORNERS) return 0;
    const int bottom = zone >= FM_PB_CORNER_BL, column = (zone - 1) % 3;
    if (direction == FM_PB_LEFT || direction == FM_PB_RIGHT) {
        const int to = column + (direction == FM_PB_LEFT ? -1 : 1);
        if (to < 0 || to > 2) return 0;
        s->hud_pos[item] = (uint8_t)(zone + to - column);
        return 1;
    }
    if (direction != FM_PB_UP && direction != FM_PB_DOWN) return 0;
    /* Away from the screen's edge is later in the order. */
    const int inward = bottom == (direction == FM_PB_UP);
    unsigned at = 0;
    while (s->hud_order[at] != item) ++at;
    for (int k = (int)at + (inward ? 1 : -1); k >= 0 && k < FM_PB_HUD_ITEMS; k += inward ? 1 : -1) {
        const uint8_t other = s->hud_order[k];
        if (s->hud_pos[other] != zone) continue;
        s->hud_order[k] = item;
        s->hud_order[at] = other;
        return 1;
    }
    if (!inward) return 0;
    /* Past the zone's innermost item: the other zone's innermost line. */
    s->hud_pos[item] = (uint8_t)(bottom ? zone - 3 : zone + 3);
    for (; at + 1u < FM_PB_HUD_ITEMS; ++at) s->hud_order[at] = s->hud_order[at + 1u];
    s->hud_order[at] = item;
    return 1;
}

static void marks_apply(struct FM_PlaybackModel *m, struct FM_PlaybackEntry *entry)
{
    if (m->mark_hooks && m->mark_hooks->apply)
        m->mark_hooks->apply(m->mark_hooks->context, entry);
}

static void marks_remember(struct FM_PlaybackModel *m, const struct FM_PlaybackEntry *entry)
{
    if (m->mark_hooks && m->mark_hooks->remember)
        m->mark_hooks->remember(m->mark_hooks->context, entry);
}

static int before(const struct FM_PlaybackEntry *a, const struct FM_PlaybackEntry *b, int by_file)
{
    if (!by_file && a->captured != b->captured) return a->captured < b->captured;
    if (a->directory != b->directory) return a->directory < b->directory;
    if (a->file_number != b->file_number) return a->file_number < b->file_number;
    return a->key < b->key;
}

static int by_file(const struct FM_PlaybackModel *m)
{
    return m->engine && m->engine->order == FM_PB_ORDER_FILE;
}

/* Keep the newest capacity entries with a min-heap of slot indexes. The
 * slots themselves remain stable until a newer entry displaces one. */
static void sift_min(struct FM_PlaybackStorage s, unsigned root, unsigned count, int by_file)
{
    uint16_t entry = s.order[root];
    for (unsigned child = root * 2 + 1; child < count; child = root * 2 + 1) {
        if (child + 1 < count && before(&s.entries[s.order[child + 1]], &s.entries[s.order[child]], by_file))
            ++child;
        if (!before(&s.entries[s.order[child]], &s.entries[entry], by_file)) break;
        s.order[root] = s.order[child];
        root = child;
    }
    s.order[root] = entry;
}

int FM_Playback_open(struct FM_PlaybackModel *m, const struct FM_PlaybackEngine *engine,
                     struct FM_PlaybackStorage s)
{
    if (!m || !engine || !engine->catalog_start || !engine->catalog_poll || !engine->catalog_cancel ||
        !s.entries || !s.groups || !s.items || !s.order || !s.group_of || !s.next ||
        !s.index || !s.rows || !s.sessions || !s.tags || !s.frames || !s.pick_order ||
        !s.reject_order || !s.live_order || !s.job_targets || !s.capacity ||
        s.capacity > UINT16_MAX / 2)
        return 0;
    *m = (struct FM_PlaybackModel){0};
    m->engine = engine;
    m->storage = s;
    m->settings = FM_Playback_defaults();
    m->columns = m->settings.columns;
    m->entry = m->group = m->stack_group = m->stack_frame = m->action_group =
        m->action_entry = m->erase_entry = m->erase_group = m->slot_entry = FM_PB_NONE;
    m->compare.group = m->compare.entry[0] = m->compare.entry[1] = FM_PB_NONE;
    m->want_entry = m->undo_ungroup = FM_PB_NONE;
    m->early_steps = 0;
    m->catalog_id = engine->catalog_start(engine->context);
    m->catalog_failed = !m->catalog_id;
    m->view = FM_PB_LIBRARY;
    if (m->catalog_id) FM_Playback_pollCatalog(m);
    return 1;
}

/* A record the catalogue delivered for the provisional entry's frame names its
 * key: the host can read and decode the frame the camera is already on while
 * the traversal still runs, instead of showing an empty picture until it
 * completes (seen in a camera video: the picture area stayed black for
 * the whole scan). Returns 1 when the provisional entry gained the key. */
static int provisional_keyed(struct FM_PlaybackModel *m, const struct FM_PlaybackEntry *entry)
{
    if (!m->provisional_valid || m->provisional.key || !entry->key ||
        entry->directory != m->provisional.directory ||
        entry->file_number != m->provisional.file_number)
        return 0;
    m->provisional.key = entry->key;
    return 1;
}

static int add_entry(struct FM_PlaybackModel *m, struct FM_PlaybackEntry entry)
{
    struct FM_PlaybackStorage s = m->storage;
    if (!entry.key || (entry.flags & FM_PB_ERASED)) return 0;
    int keyed = provisional_keyed(m, &entry);
    entry.flags &= ~FM_PB_PICK_HELD;
    marks_apply(m, &entry);
    if (m->count < s.capacity) {
        s.order[m->count] = m->count;
        s.entries[m->count++] = entry;
        return keyed;
    }
    if (!m->omitted) {
        for (unsigned parent = m->count / 2; parent > 0; --parent)
            sift_min(s, parent - 1, m->count, by_file(m));
    }
    ++m->omitted;
    if (before(&s.entries[s.order[0]], &entry, by_file(m))) {
        s.entries[s.order[0]] = entry;
        sift_min(s, 0, m->count, by_file(m));
    }
    return keyed;
}

static void sort_order(struct FM_PlaybackModel *m)
{
    struct FM_PlaybackStorage s = m->storage;
    const int file = by_file(m);
    for (uint16_t i = 0; i < m->count; ++i) s.order[i] = i;
    for (uint16_t gap = m->count / 2; gap; gap /= 2) {
        for (uint16_t i = gap; i < m->count; ++i) {
            uint16_t at = i, entry = s.order[i];
            while (at >= gap && before(&s.entries[entry], &s.entries[s.order[at - gap]], file)) {
                s.order[at] = s.order[at - gap];
                at -= gap;
            }
            s.order[at] = entry;
        }
    }
}

/* The catalogue slot that carries this directory and file number. */
static uint16_t entry_named(const struct FM_PlaybackModel *m, uint16_t directory,
                            uint16_t file_number)
{
    for (uint16_t i = 0; i < m->count; ++i) {
        const struct FM_PlaybackEntry *e = &m->storage.entries[i];
        if ((e->flags & FM_PB_ERASED) || e->directory != directory ||
            e->file_number != file_number)
            continue;
        return i;
    }
    return FM_PB_NONE;
}

/* Select the frame the provisional entry names, if the catalogue has it. */
static int select_provisional(struct FM_PlaybackModel *m)
{
    uint16_t at = entry_named(m, m->provisional.directory, m->provisional.file_number);
    if (at == FM_PB_NONE) return 0;
    m->entry = at;
    m->group = FM_PB_NONE;
    m->library_item = FM_Playback_library_item_for(m, at);
    return 1;
}

int FM_Playback_provisional(struct FM_PlaybackModel *m, uint16_t directory,
                            uint16_t file_number, uint8_t kind)
{
    if (!m || directory > 999 || !file_number || file_number > 9999) return 0;
    struct FM_PlaybackEntry provisional = {
        .directory = directory, .file_number = file_number, .kind = kind,
        .flags = FM_PB_PROVISIONAL,
    };
    /* The catalogue may already name the frame: the record's key then lets the
     * host show its picture before the traversal completes, as it does for a
     * record that arrives during the listing (provisional_keyed). */
    const uint16_t at = entry_named(m, directory, file_number);
    if (at != FM_PB_NONE) provisional.key = m->storage.entries[at].key;
    marks_apply(m, &provisional);
    m->provisional = provisional;
    m->provisional_valid = 1;
    if (m->catalog_id) {
        m->view = FM_PB_SINGLE;
        m->entry = FM_PB_NONE;
        m->group = FM_PB_NONE;
        m->info = 0;
        ++m->revision;
        return 1;
    }
    /* The catalogue is already there: pick the frame it names and show what
     * the catalogue says, exactly as a finished traversal does. */
    m->provisional_valid = 0;
    if (m->items) m->view = FM_PB_SINGLE;
    m->info = 0;
    select_provisional(m);
    ++m->revision;
    return 1;
}

int FM_Playback_isProvisional(const struct FM_PlaybackModel *m)
{
    return m && m->provisional_valid;
}

const struct FM_PlaybackEntry *FM_Playback_shown(const struct FM_PlaybackModel *m, uint16_t entry)
{
    if (!m) return 0;
    if (entry >= m->count) return entry == FM_PB_NONE && m->provisional_valid ? &m->provisional : 0;
    return &m->storage.entries[entry];
}

static void finish_catalog(struct FM_PlaybackModel *m)
{
    struct FM_PlaybackStorage s = m->storage;
    sort_order(m);
    if (!m->omitted && m->mark_hooks && m->mark_hooks->retain)
        m->mark_hooks->retain(m->mark_hooks->context, s.entries, m->count);
    m->view = FM_PB_SINGLE;
    FM_Playback_rebuild(m);
    if (m->items) {
        m->library_item = m->settings.newest_top ? 0 : m->items - 1;
        m->entry = s.items[m->library_item].entry;
    }
    /* The frame the page already shows becomes the catalogue entry with the
     * same directory and file number, so the arrival moves no picture. A frame
     * the catalogue does not have leaves the newest one. */
    if (m->provisional_valid) {
        select_provisional(m);
        m->provisional_valid = 0;
    }
    int steps = m->early_steps;
    m->early_steps = 0;
    for (; steps; steps += steps < 0 ? 1 : -1)
        (void)FM_Playback_key(m, steps < 0 ? FM_PB_LEFT : FM_PB_RIGHT);
    if (m->omitted) m->notice = FM_PB_NOTICE_TRUNCATED;
}

int FM_Playback_pollCatalog(struct FM_PlaybackModel *m)
{
    if (!m->catalog_id) return 0;
    const struct FM_PlaybackEngine *engine = m->engine;
    struct FM_PlaybackEntry chunk[8];
    int keyed = 0;
    for (unsigned pass = 0; pass < 8; ++pass) {
        uint8_t written = 0;
        enum FM_PlaybackPoll result = engine->catalog_poll(engine->context, m->catalog_id,
            chunk, sizeof(chunk) / sizeof(*chunk), &written);
        if (result == FM_PB_FAILED || written > sizeof(chunk) / sizeof(*chunk)) {
            if (result == FM_PB_PENDING) engine->catalog_cancel(engine->context, m->catalog_id);
            m->catalog_id = 0;
            m->catalog_failed = 1;
            m->provisional_valid = 0;
            m->want_entry = FM_PB_NONE;
            m->count = m->omitted = 0;
            return 1;
        }
        for (unsigned i = 0; i < written; ++i)
            if (add_entry(m, chunk[i])) keyed = 1;
        if (result == FM_PB_READY) {
            m->catalog_id = 0;
            if (engine->catalog_omitted) {
                uint32_t extra = engine->catalog_omitted(engine->context);
                m->omitted = m->omitted > UINT32_MAX - extra ? UINT32_MAX : m->omitted + extra;
            }
            finish_catalog(m);
            return 1;
        }
        if (!written) break;
    }
    /* The provisional entry's key arrived: the page redraws and asks for the
     * frame's picture while the rest of the catalogue is still listed. */
    return keyed;
}

void FM_Playback_cancelCatalog(struct FM_PlaybackModel *m)
{
    if (!m->catalog_id) return;
    m->engine->catalog_cancel(m->engine->context, m->catalog_id);
    m->catalog_id = 0;
    m->count = m->omitted = 0;
    m->provisional_valid = 0;
    m->want_entry = FM_PB_NONE;
}

/* Take one finished record into the slot it was delivered in. The slot index
 * is stable, so the view's entry references stay valid. A job in flight owns
 * its record's rating and protection until it reports. */
static int apply_change(struct FM_PlaybackModel *m, const struct FM_PlaybackEntry *record,
                        int *recaptured)
{
    if (!record->key) return 0;
    for (uint16_t slot = 0; slot < m->count; ++slot) {
        struct FM_PlaybackEntry *entry = &m->storage.entries[slot];
        if (entry->key != record->key || (entry->flags & FM_PB_ERASED)) continue;
        int busy = m->job_id && record->key == m->pending.key;
        if (entry->captured != record->captured) *recaptured = 1;
        entry->captured = record->captured;
        entry->bytes = record->bytes;
        entry->width = record->width;
        entry->height = record->height;
        entry->orientation = record->orientation;
        entry->kind = record->kind;
        entry->group_kind = record->group_kind;
        entry->group_tag = record->group_tag;
        entry->group_index = record->group_index;
        if (!busy) {
            entry->rating = record->rating;
            entry->flags = (entry->flags & ~FM_PB_PROTECTED) | (record->flags & FM_PB_PROTECTED);
        }
        entry->flags = (entry->flags & ~FM_PB_PROVISIONAL) | (record->flags & FM_PB_PROVISIONAL);
        marks_apply(m, entry);
        return 1;
    }
    return 0;
}

/* Drain the backend's finished records: up to 8 chunks of 8 per tick. One
 * sort, one rebuild and one revalidation per batch, so a change costs the
 * same as one catalogue arrival. */
int FM_Playback_pollChanges(struct FM_PlaybackModel *m)
{
    const struct FM_PlaybackEngine *engine = m->engine;
    if (!engine->catalog_changes) return 0;
    int applied = 0, recaptured = 0;
    for (unsigned pass = 0; pass < 8; ++pass) {
        struct FM_PlaybackEntry chunk[8];
        uint8_t written = engine->catalog_changes(engine->context, chunk,
                                                  sizeof(chunk) / sizeof(*chunk));
        if (written > sizeof(chunk) / sizeof(*chunk)) written = sizeof(chunk) / sizeof(*chunk);
        for (unsigned i = 0; i < written; ++i)
            applied |= apply_change(m, &chunk[i], &recaptured);
        if (written < sizeof(chunk) / sizeof(*chunk)) break;
    }
    if (!applied) return 0;
    if (recaptured && !by_file(m)) sort_order(m);
    FM_Playback_rebuild(m);
    FM_Playback_revalidate(m);
    return 1;
}

void FM_Playback_want(const struct FM_PlaybackModel *m, uint16_t entry)
{
    const struct FM_PlaybackEngine *engine = m->engine;
    if (!engine->catalog_want || m->catalog_id || entry >= m->count) return;
    const struct FM_PlaybackEntry *record = &m->storage.entries[entry];
    if ((record->flags & (FM_PB_PROVISIONAL | FM_PB_ERASED)) != FM_PB_PROVISIONAL) return;
    engine->catalog_want(engine->context, record->key);
}

enum FM_PlaybackPoll FM_Playback_detail(const struct FM_PlaybackModel *m,
                                        uint16_t entry, struct FM_PlaybackDetail *detail)
{
    *detail = (struct FM_PlaybackDetail){0};
    const struct FM_PlaybackEngine *engine = m->engine;
    if (m->catalog_id || entry >= m->count || (m->storage.entries[entry].flags & FM_PB_ERASED) ||
        !engine->detail_start || !engine->detail_poll) return FM_PB_FAILED;
    uint32_t key = m->storage.entries[entry].key;
    if (!engine->detail_start(engine->context, key)) return FM_PB_PENDING;
    enum FM_PlaybackPoll result = engine->detail_poll(engine->context, key, detail);
    if (result != FM_PB_READY) *detail = (struct FM_PlaybackDetail){0};
    return result;
}

static int stacked(const struct FM_PlaybackModel *m, uint16_t g)
{
    if (g == FM_PB_NONE || !m->settings.grouped) return 0;
    const struct FM_PlaybackGroup *group = &m->storage.groups[g];
    const struct FM_PlaybackEntry *first = &m->storage.entries[group->first];
    return group->count > 1 && (m->settings.group_mask & (1u << first->group_kind)) &&
        !(first->flags & FM_PB_UNGROUPED);
}

static uint16_t group_for(struct FM_PlaybackModel *m, uint16_t entry, uint16_t previous)
{
    struct FM_PlaybackStorage *s = &m->storage;
    const struct FM_PlaybackEntry *e = &s->entries[entry];
    if (!e->group_kind || e->group_kind > FM_PB_EDITS) return FM_PB_NONE;
    unsigned slot = 0;
    if (e->group_tag) {
        unsigned slots = 2u * s->capacity;
        uint32_t hash = e->group_tag ^ (0x9e3779b9u * e->group_kind);
        hash ^= hash >> 16;
        hash *= 0x7feb352du;
        hash ^= hash >> 15;
        slot = hash % slots;
        while (s->tags[slot] != FM_PB_NONE) {
            uint16_t g = s->tags[slot];
            const struct FM_PlaybackEntry *first = &s->entries[s->groups[g].anchor];
            if (first->group_kind == e->group_kind && first->group_tag == e->group_tag)
                return g;
            if (++slot == slots) slot = 0;
        }
    } else if (previous != FM_PB_NONE && s->group_of[previous] != FM_PB_NONE) {
        const struct FM_PlaybackEntry *prev = &s->entries[previous];
        if (!prev->group_tag && prev->group_kind == e->group_kind &&
            e->captured - prev->captured <= m->settings.group_gap_seconds)
            return s->group_of[previous];
    }
    uint16_t id = m->groups++;
    if (e->group_tag) s->tags[slot] = id;
    s->groups[id] = (struct FM_PlaybackGroup){
        .first = entry, .last = entry, .cover = entry, .anchor = entry,
    };
    return id;
}

static int reject(const struct FM_PlaybackEntry *e)
{
    return (e->flags & (FM_PB_REJECT | FM_PB_PROTECTED | FM_PB_ERASED)) == FM_PB_REJECT;
}

static int has_raw(const struct FM_PlaybackEntry *e)
{
    return e->kind == FM_PB_RAW || e->kind == FM_PB_JPEG_RAW;
}

static int frame_before(const struct FM_PlaybackStorage *s, uint16_t a, uint16_t b)
{
    if (s->entries[a].group_index != s->entries[b].group_index)
        return s->entries[a].group_index < s->entries[b].group_index;
    /* A burst frame with a RAW leads the copies developed from it. */
    int raw_a = has_raw(&s->entries[a]), raw_b = has_raw(&s->entries[b]);
    if (raw_a != raw_b) return raw_a;
    return s->index[a].rank < s->index[b].rank;
}

/* The middle frame of a tagged burst, counted without its developed copies, so
 * saving an edit does not move the cover. */
static uint16_t burst_middle(const struct FM_PlaybackStorage *s, const uint16_t *frames,
                             uint16_t count)
{
    uint16_t taken = 0;
    for (int pass = 0; pass < 2; ++pass) {
        uint16_t seen = 0;
        for (uint16_t n = 0; n < count; ++n) {
            uint16_t index = s->entries[frames[n]].group_index;
            if (index == FM_PB_INDEX_LOOSE ||
                (n && index == s->entries[frames[n - 1]].group_index)) continue;
            if (pass && seen == taken / 2) return frames[n];
            ++seen;
        }
        taken = seen;
    }
    return frames[count / 2];
}

void FM_Playback_rebuild(struct FM_PlaybackModel *m)
{
    struct FM_PlaybackStorage *s = &m->storage;
    uint16_t library = m->library_item < m->items ? s->items[m->library_item].entry : m->entry;
    uint16_t pick = FM_Playback_pick_entry(m, m->picks_item);
    uint16_t rejected = FM_Playback_reject_entry(m, m->reject_item);
    m->groups = m->items = m->live_frames = m->picks = m->held_picks = m->rejects = 0;
    m->reject_mb = 0;
    unsigned remainder = 0;
    for (unsigned i = 0; i < 2u * s->capacity; ++i) s->tags[i] = FM_PB_NONE;
    uint16_t previous = FM_PB_NONE;
    for (uint16_t i = 0; i < m->count; ++i) {
        uint16_t at = s->order[i];
        struct FM_PlaybackEntry *e = &s->entries[at];
        /* A frame is never both: protecting it, here or in the camera's own menu, keeps it. */
        if ((e->flags & (FM_PB_PROTECTED | FM_PB_REJECT)) == (FM_PB_PROTECTED | FM_PB_REJECT)) {
            e->flags &= (uint8_t)~FM_PB_REJECT;
            marks_remember(m, e); /* or the saved mark comes back once it is unprotected */
        }
        s->index[at] = (struct FM_PlaybackIndex){FM_PB_NONE, i, FM_PB_NONE, FM_PB_NONE, FM_PB_NONE};
        s->group_of[at] = s->next[at] = FM_PB_NONE;
        if (e->flags & FM_PB_ERASED) continue;
        s->live_order[m->live_frames++] = at;
        if (e->flags & FM_PB_PICK) ++m->picks;
        else if (e->flags & FM_PB_PICK_HELD) ++m->held_picks;
        if (reject(e)) {
            s->index[at].reject = m->rejects;
            s->reject_order[m->rejects++] = at;
            m->reject_mb += e->bytes / 1000000u;
            remainder += e->bytes % 1000000u;
            if (remainder >= 1000000u) {
                ++m->reject_mb;
                remainder -= 1000000u;
            }
        }
        uint16_t id = group_for(m, at, previous);
        s->group_of[at] = id;
        if (id != FM_PB_NONE) ++s->groups[id].count;
        previous = at;
    }
    m->reject_mb += remainder >= 500000u;
    uint16_t offset = 0;
    for (uint16_t i = 0; i < m->groups; ++i) {
        struct FM_PlaybackGroup *g = &s->groups[i];
        g->offset = offset;
        offset += g->count;
        g->count = 0;
    }
    uint16_t pick_at = 0;
    for (uint16_t i = 0; i < m->live_frames; ++i) {
        uint16_t at = s->live_order[i], id = s->group_of[at];
        if (id != FM_PB_NONE) {
            struct FM_PlaybackGroup *g = &s->groups[id];
            s->frames[g->offset + g->count++] = at;
        }
        at = s->live_order[m->settings.newest_top ? m->live_frames - 1 - i : i];
        if (s->entries[at].flags & (FM_PB_PICK | FM_PB_PICK_HELD)) {
            s->index[at].pick = pick_at;
            s->pick_order[pick_at++] = at;
        }
    }
    for (uint16_t i = 0; i < m->groups; ++i) {
        struct FM_PlaybackGroup *g = &s->groups[i];
        uint16_t *frames = s->frames + g->offset;
        if (s->entries[g->anchor].group_tag) {
            for (unsigned gap = g->count / 2; gap; gap /= 2) {
                for (unsigned n = gap; n < g->count; ++n) {
                    unsigned at = n;
                    uint16_t e = frames[n];
                    while (at >= gap && frame_before(s, e, frames[at - gap])) {
                        frames[at] = frames[at - gap];
                        at -= gap;
                    }
                    frames[at] = e;
                }
            }
        }
        g->first = frames[0];
        g->last = frames[g->count - 1];
        uint16_t key = FM_PB_NONE, pick = FM_PB_NONE, middle = frames[g->count / 2];
        for (uint16_t n = 0; n < g->count; ++n) {
            uint16_t e = frames[n];
            uint8_t flags = s->entries[e].flags;
            s->index[e].frame = n;
            if (n + 1 < g->count) s->next[e] = frames[n + 1];
            if (flags & FM_PB_KEY) key = e;
            if (pick == FM_PB_NONE && (flags & FM_PB_PICK)) pick = e;
        }
        if (s->entries[g->first].group_kind == FM_PB_EDITS) {
            g->cover = key != FM_PB_NONE ? key : g->last;
        } else {
            g->cover = g->first;
            const struct FM_PlaybackEntry *lead = &s->entries[g->first];
            if (lead->group_kind == FM_PB_BURST && lead->group_tag && lead->group_index)
                middle = burst_middle(s, frames, g->count);
            if (m->settings.cover == FM_PB_MIDDLE) g->cover = middle;
            if (m->settings.cover == FM_PB_FIRST_PICK && pick != FM_PB_NONE) g->cover = pick;
            if (key != FM_PB_NONE) g->cover = key;
        }
    }
    uint16_t session = 0;
    previous = FM_PB_NONE;
    for (uint16_t i = 0; i < m->count; ++i) {
        uint16_t at = s->order[i], g = s->group_of[at];
        const struct FM_PlaybackEntry *e = &s->entries[at];
        if (e->flags & FM_PB_ERASED) continue;
        if (previous != FM_PB_NONE) {
            uint32_t last = s->entries[previous].captured;
            if (e->captured / 86400 != last / 86400 ||
                (m->settings.headers == FM_PB_BY_SESSION && m->columns != 9 &&
                 e->captured - last > m->settings.session_gap_minutes * 60u))
                session++;
        }
        previous = at;
        if (stacked(m, g)) {
            if (at != s->groups[g].anchor) continue;
            s->items[m->items++] = (struct FM_PlaybackItem){s->groups[g].cover, g, session, 0};
        } else {
            s->items[m->items++] = (struct FM_PlaybackItem){at, FM_PB_NONE, session, 0};
        }
    }
    if (m->settings.newest_top) {
        for (uint16_t i = 0; i < m->items / 2; ++i) {
            uint16_t end = m->items - i - 1;
            struct FM_PlaybackItem tmp = s->items[end];
            s->items[end] = s->items[i];
            s->items[i] = tmp;
        }
    }
    for (uint16_t i = 0; i < m->items; ++i) {
        const struct FM_PlaybackItem *item = &s->items[i];
        struct FM_PlaybackSession *section = &s->sessions[item->session];
        if (!i || s->items[i - 1].session != item->session)
            *section = (struct FM_PlaybackSession){.first = i, .start = UINT32_MAX};
        section->last = i;
        uint16_t at = item->entry;
        if (item->group != FM_PB_NONE) at = s->groups[item->group].first;
        do {
            s->index[at].library = i;
            uint32_t captured = s->entries[at].captured;
            if (captured < section->start) section->start = captured;
            if (captured > section->end) section->end = captured;
            ++section->frames;
            at = item->group == FM_PB_NONE ? FM_PB_NONE : s->next[at];
        } while (at != FM_PB_NONE);
    }
    if (library < m->count && s->index[library].library != FM_PB_NONE)
        m->library_item = s->index[library].library;
    if (pick < m->count && s->index[pick].pick != FM_PB_NONE) m->picks_item = s->index[pick].pick;
    if (rejected < m->count && s->index[rejected].reject != FM_PB_NONE)
        m->reject_item = s->index[rejected].reject;
    struct FM_PlaybackRow row = {0};
    m->rows = m->headings = 0;
    while (FM_Playback_grid_next(m, &row)) {
        s->rows[m->rows] = (struct FM_PlaybackRowIndex){
            row.first, m->headings | (row.header ? 0x8000 : 0),
        };
        m->headings += row.header;
        for (unsigned i = 0; i < row.count; ++i) s->items[row.first + i].row = m->rows;
        ++m->rows;
    }
    FM_Playback_revalidate(m);
    ++m->revision;
}

void FM_Playback_settings(struct FM_PlaybackModel *m, struct FM_PlaybackSettings settings)
{
    if (settings.columns != 3 && settings.columns != 4 && settings.columns != 6 &&
        settings.columns != 9) settings.columns = 4;
    if (settings.group_opens > FM_PB_GROUP_KEY_FRAME) settings.group_opens = FM_PB_GROUP_KEY_FRAME;
    if (settings.xmp_sidecars > FM_PB_XMP_ON) settings.xmp_sidecars = FM_PB_XMP_ON;
    if (!FM_Playback_hudOrderValid(settings.hud_order))
        for (unsigned k = 0; k < FM_PB_HUD_ITEMS; ++k) settings.hud_order[k] = (uint8_t)k;
    for (unsigned k = 0; k < FM_PB_HUD_ITEMS; ++k)
        if (settings.hud_size[k] >= FM_PB_HUD_SIZES_COUNT) settings.hud_size[k] = FM_PB_HUD_NORMAL;
    uint16_t selected = m->library_item < m->items ? m->storage.items[m->library_item].entry : m->entry;
    if (m->settings.columns != settings.columns) m->columns = settings.columns;
    m->settings = settings;
    if (m->catalog_id) return;
    FM_Playback_rebuild(m);
    if (selected < m->count && m->storage.index[selected].library != FM_PB_NONE)
        m->library_item = FM_Playback_library_item_for(m, selected);
    if (m->group != FM_PB_NONE && !stacked(m, m->group)) m->group = FM_PB_NONE;
}

uint16_t FM_Playback_library_item_for(const struct FM_PlaybackModel *m, uint16_t entry)
{
    if (entry >= m->count || m->storage.index[entry].library == FM_PB_NONE) return 0;
    return m->storage.index[entry].library;
}

uint16_t FM_Playback_lower_day(const struct FM_PlaybackModel *m, uint32_t day)
{
    if (by_file(m)) {
        for (uint16_t i = 0; i < m->live_frames; ++i) {
            uint16_t entry = m->storage.live_order[i];
            if (m->storage.entries[entry].captured / 86400u >= day) return i;
        }
        return m->live_frames;
    }
    uint16_t lo = 0, hi = m->live_frames;
    while (lo < hi) {
        uint16_t mid = lo + (hi - lo) / 2;
        uint16_t entry = m->storage.live_order[mid];
        if (m->storage.entries[entry].captured / 86400u < day) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

uint32_t FM_Playback_latest_day(const struct FM_PlaybackModel *m)
{
    if (!m->live_frames) return 0;
    if (!by_file(m)) {
        uint32_t cap = m->storage.entries[m->storage.live_order[m->live_frames - 1]].captured;
        return cap ? cap / 86400u : 0;
    }
    uint32_t latest = 0;
    for (uint16_t i = 0; i < m->live_frames; ++i) {
        uint32_t cap = m->storage.entries[m->storage.live_order[i]].captured;
        uint32_t day = cap ? cap / 86400u : 0;
        if (day > latest) latest = day;
    }
    return latest;
}

uint16_t FM_Playback_day_summary(const struct FM_PlaybackModel *m, uint32_t day,
                                 uint16_t *last_entry)
{
    if (last_entry) *last_entry = FM_PB_NONE;
    if (!by_file(m)) {
        uint16_t lo = FM_Playback_lower_day(m, day);
        uint16_t hi = FM_Playback_lower_day(m, day + 1);
        if (lo < hi && last_entry) *last_entry = m->storage.live_order[hi - 1];
        return (uint16_t)(hi - lo);
    }
    uint16_t count = 0, last = FM_PB_NONE;
    for (uint16_t i = 0; i < m->live_frames; ++i) {
        uint16_t entry = m->storage.live_order[i];
        uint32_t cap = m->storage.entries[entry].captured;
        if (cap && cap / 86400u == day) {
            last = entry;
            ++count;
        }
    }
    if (last_entry) *last_entry = last;
    return count;
}

int FM_Playback_step_day(const struct FM_PlaybackModel *m, uint32_t bound,
                         int direction, uint32_t *out_day)
{
    if (!m->live_frames) return 0;
    if (!by_file(m)) {
        uint16_t at = FM_Playback_lower_day(m, bound);
        if (direction < 0) {
            if (!at) return 0;
            --at;
        }
        if (at >= m->live_frames) return 0;
        uint32_t cap = m->storage.entries[m->storage.live_order[at]].captured;
        if (!cap) return 0;
        if (out_day) *out_day = cap / 86400u;
        return 1;
    }
    int found = 0;
    uint32_t best = 0;
    for (uint16_t i = 0; i < m->live_frames; ++i) {
        uint32_t cap = m->storage.entries[m->storage.live_order[i]].captured;
        if (!cap) continue;
        uint32_t day = cap / 86400u;
        if (direction < 0) {
            if (day < bound && (!found || day > best)) { best = day; found = 1; }
        } else {
            if (day >= bound && (!found || day < best)) { best = day; found = 1; }
        }
    }
    if (found && out_day) *out_day = best;
    return found;
}

uint16_t FM_Playback_library_item_on_day(const struct FM_PlaybackModel *m, uint32_t day)
{
    if (by_file(m)) {
        uint16_t found = FM_PB_NONE;
        for (uint16_t i = 0; i < m->live_frames; ++i) {
            uint16_t entry = m->storage.live_order[i];
            uint32_t cap = m->storage.entries[entry].captured;
            if (cap && cap / 86400u == day) {
                found = entry;
                if (!m->settings.newest_top) break;
            }
        }
        return found == FM_PB_NONE ? FM_PB_NONE : FM_Playback_library_item_for(m, found);
    }
    uint16_t lo = FM_Playback_lower_day(m, day), hi = FM_Playback_lower_day(m, day + 1);
    if (lo == hi) return FM_PB_NONE;
    return FM_Playback_library_item_for(m, m->storage.live_order[m->settings.newest_top ? hi - 1 : lo]);
}

uint16_t FM_Playback_pick_count(const struct FM_PlaybackModel *m, int include_held)
{
    return m->picks + (include_held ? m->held_picks : 0);
}

uint16_t FM_Playback_pick_entry(const struct FM_PlaybackModel *m, uint16_t index)
{
    return index < FM_Playback_pick_count(m, 1) ? m->storage.pick_order[index] : FM_PB_NONE;
}

uint16_t FM_Playback_group_entry(const struct FM_PlaybackModel *m, uint16_t group,
                                 uint16_t frame)
{
    if (group >= m->groups || frame >= m->storage.groups[group].count) return FM_PB_NONE;
    return m->storage.frames[m->storage.groups[group].offset + frame];
}

uint16_t FM_Playback_reject_count(const struct FM_PlaybackModel *m)
{
    return m->rejects;
}

unsigned FM_Playback_reject_megabytes(const struct FM_PlaybackModel *m)
{
    return m->reject_mb;
}

uint16_t FM_Playback_reject_entry(const struct FM_PlaybackModel *m, uint16_t index)
{
    return index < m->rejects ? m->storage.reject_order[index] : FM_PB_NONE;
}

/* Start with a zeroed row and retain the last row between calls. */
int FM_Playback_grid_next(const struct FM_PlaybackModel *m, struct FM_PlaybackRow *row)
{
    uint16_t at = row->first + row->count;
    if (at >= m->items) return 0;
    uint16_t session = m->storage.items[at].session;
    int divided = m->settings.headers != FM_PB_NO_HEADERS;
    if (divided && !row->header && (!at || m->storage.items[at - 1].session != session)) {
        *row = (struct FM_PlaybackRow){at, session, 0, 1};
    } else {
        uint16_t end = at + 1;
        while (end < m->items && end - at < m->columns &&
               (!divided || m->storage.items[end].session == session))
            ++end;
        *row = (struct FM_PlaybackRow){at, session, end - at, 0};
    }
    return 1;
}

static unsigned clamp_scroll(unsigned offset, unsigned content, unsigned viewport)
{
    unsigned limit = content > viewport ? content - viewport : 0;
    return offset < limit ? offset : limit;
}

unsigned FM_Playback_grid_scroll(unsigned offset, unsigned top, unsigned height,
                                 unsigned content, unsigned viewport)
{
    if (top < offset + 10) offset = top > 46 ? top - 46 : 0;
    else if (top + height + 12 > offset + viewport)
        offset = top + height + 12 > viewport ? top + height + 12 - viewport : 0;
    return clamp_scroll(offset, content, viewport);
}

unsigned FM_Playback_grid_anchor(unsigned top, int screen_y, unsigned content, unsigned viewport)
{
    int offset = (int)top - screen_y;
    return clamp_scroll(offset > 0 ? (unsigned)offset : 0, content, viewport);
}

uint16_t FM_Playback_grid_headings_before(const struct FM_PlaybackModel *m, uint16_t row)
{
    return row < m->rows ? m->storage.rows[row].headings & 0x7fff : m->headings;
}

uint16_t FM_Playback_grid_rows(const struct FM_PlaybackModel *m)
{
    return m->rows;
}

int FM_Playback_grid_row(const struct FM_PlaybackModel *m, uint16_t index,
                         struct FM_PlaybackRow *row)
{
    if (index >= m->rows) return 0;
    const struct FM_PlaybackRowIndex *at = &m->storage.rows[index];
    uint16_t end = index + 1 < m->rows ? at[1].first : m->items;
    *row = (struct FM_PlaybackRow){at->first, m->storage.items[at->first].session,
        end - at->first, !!(at->headings & 0x8000)};
    return 1;
}

uint16_t FM_Playback_grid_row_for(const struct FM_PlaybackModel *m, uint16_t item)
{
    return item < m->items ? m->storage.items[item].row : FM_PB_NONE;
}

unsigned FM_Playback_grid_gap(uint8_t spacing)
{
    return spacing == FM_PB_WIDE ? 12 : spacing == FM_PB_NO_SPACING ? 1 : 4;
}

struct FM_PlaybackBox FM_Playback_grid_box(uint16_t width, uint8_t columns, uint8_t square,
                                           uint8_t spacing, uint8_t column)
{
    unsigned gap = FM_Playback_grid_gap(spacing);
    unsigned pad = spacing == FM_PB_WIDE ? 16 : spacing == FM_PB_NO_SPACING ? 0 : gap;
    if (!columns || column >= columns) return (struct FM_PlaybackBox){0};
    unsigned margins = pad * 2 + gap * (columns - 1);
    if (width <= margins) return (struct FM_PlaybackBox){0};
    unsigned available = width - margins;
    unsigned start = available * column / columns;
    unsigned end = available * (column + 1) / columns;
    unsigned cell = end - start;
    return (struct FM_PlaybackBox){pad + gap * column + start, 0, cell,
                                    square ? cell : cell * 2 / 3};
}
