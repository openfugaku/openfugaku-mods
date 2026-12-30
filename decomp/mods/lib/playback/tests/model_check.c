#include "fm_playback.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { CAPACITY = 12, LARGE = 2000 };
static const struct FM_PlaybackEntry sample[] = {
    {.key = 1, .file_number = 360, .captured = 86400 + 3200},
    {.key = 2, .file_number = 361, .captured = 86400 + 1200, .group_tag = 8,
     .group_kind = FM_PB_BURST},
    {.key = 3, .file_number = 362, .captured = 86400 + 1201, .group_tag = 8,
     .group_index = 1, .group_kind = FM_PB_BURST, .flags = FM_PB_PICK},
    {.key = 4, .file_number = 363, .captured = 86400 + 1202, .group_tag = 8,
     .group_index = 2, .group_kind = FM_PB_BURST},
    {.key = 5, .file_number = 364, .captured = 86400 + 1203, .group_tag = 9,
     .group_kind = FM_PB_FILM_BRACKET},
    {.key = 6, .file_number = 365, .captured = 86400 + 1204, .group_tag = 9,
     .group_kind = FM_PB_FILM_BRACKET, .group_index = 1},
    {.key = 7, .file_number = 366, .captured = 86400 + 1205, .group_kind = FM_PB_INTERVAL},
    {.key = 8, .file_number = 367, .captured = 86400 + 1207, .group_kind = FM_PB_INTERVAL},
    {.key = 9, .file_number = 368, .captured = 86400 + 4800, .kind = FM_PB_JPEG_RAW},
    {.key = 10, .file_number = 369, .captured = 86400 * 2, .flags = FM_PB_PROTECTED | FM_PB_REJECT},
};

struct test_backend {
    struct FM_PlaybackJob last;
    unsigned submitted, delay, canceled;
    int fail;
};

static uint32_t count(void *context)
{
    (void)context;
    return sizeof(sample) / sizeof(*sample);
}

static int entry(void *context, uint32_t index, struct FM_PlaybackEntry *out)
{
    (void)context;
    *out = sample[index];
    return 1;
}

static uint32_t submit(void *context, const struct FM_PlaybackJob *job)
{
    struct test_backend *backend = context;
    backend->last = *job;
    ++backend->submitted;
    backend->delay = 1;
    return backend->submitted;
}

static enum FM_PlaybackPoll job(void *context, uint32_t id)
{
    struct test_backend *backend = context;
    assert(backend->submitted == id);
    if (backend->delay) {
        --backend->delay;
        return FM_PB_PENDING;
    }
    return backend->fail ? FM_PB_FAILED : FM_PB_READY;
}

static void cancel_job(void *context, uint32_t id)
{
    struct test_backend *backend = context;
    assert(backend->submitted == id);
    ++backend->canceled;
}

static enum FM_PlaybackPoll detail_status;

static int detail_start(void *context, uint32_t key)
{
    (void)context;
    return key != 0;
}

static enum FM_PlaybackPoll detail_poll(void *context, uint32_t key, struct FM_PlaybackDetail *out)
{
    (void)context;
    assert(key == 10);
    memcpy(out->recipe, "Fixture", sizeof("Fixture"));
    return detail_status;
}

static void drain(struct FM_PlaybackModel *m)
{
    for (unsigned i = 0; i < CAPACITY * 3 && m->job_active; ++i) FM_Playback_tick(m);
    assert(!m->job_active);
}

static void check_library_tabs(struct FM_PlaybackModel *m)
{
    assert(FM_Playback_key(m, FM_PB_REAR_OUT) && m->view == FM_PB_LIBRARY);
    assert(m->library_tab == FM_PB_LIBRARY_ALL && m->notice == FM_PB_NOTICE_LIBRARY_TIP);
    assert(FM_Playback_key(m, FM_PB_FRONT_RIGHT) && m->library_tab == FM_PB_LIBRARY_PICKS);
    assert(FM_Playback_pick_count(m, 0) == 1 && FM_Playback_pick_entry(m, 0) == 2);
    FM_Playback_focus(m, 0);
    assert(FM_Playback_key(m, FM_PB_AFL));
    assert(FM_Playback_pick_count(m, 0) == 0 && FM_Playback_pick_count(m, 1) == 1);
    assert(FM_Playback_key(m, FM_PB_AFL) && FM_Playback_pick_count(m, 0) == 1);
    assert(FM_Playback_key(m, FM_PB_FRONT_RIGHT) && m->library_tab == FM_PB_LIBRARY_DAYS);
    assert(FM_Playback_library_item_on_day(m, 0) == FM_PB_NONE);
    m->library_day = 1;
    assert(FM_Playback_key(m, FM_PB_OK) && m->library_tab == FM_PB_LIBRARY_ALL);
    assert(m->library_item == FM_Playback_library_item_on_day(m, 1));
    assert(FM_Playback_key(m, FM_PB_FRONT_LEFT) && m->library_tab == FM_PB_LIBRARY_MENU);
    assert(FM_Playback_key(m, FM_PB_BACK) && m->view == FM_PB_SINGLE);
}

/* Opening resets the settings: the checks that walk the group overview ask
 * for that route, KEY FRAME being the default. */
static void use_overview(struct FM_PlaybackModel *m)
{
    struct FM_PlaybackSettings s = m->settings;
    s.group_opens = FM_PB_GROUP_OVERVIEW;
    FM_Playback_settings(m, s);
}

static void check_group_opens(struct FM_PlaybackModel *m)
{
    const uint16_t cover = m->storage.groups[0].cover;
    assert(cover == 2 && m->storage.groups[0].count == 3);
    /* KEY FRAME is the default. OVERVIEW: OK on the group tile opens the
     * group's overview. */
    assert(FM_Playback_defaults().group_opens == FM_PB_GROUP_KEY_FRAME);
    assert(FM_Playback_defaults().xmp_sidecars == FM_PB_XMP_ON);
    struct FM_PlaybackSettings s = m->settings;
    s.group_opens = FM_PB_GROUP_OVERVIEW;
    FM_Playback_settings(m, s);
    assert(FM_Playback_key(m, FM_PB_REAR_OUT) && m->view == FM_PB_LIBRARY);
    FM_Playback_focus(m, 0);
    assert(m->library_item == 0);
    assert(FM_Playback_key(m, FM_PB_OK) && m->view == FM_PB_STACK && m->stack_group == 0);
    assert(FM_Playback_key(m, FM_PB_BACK) && m->view == FM_PB_LIBRARY);
    /* KEY FRAME: the same OK opens the cover in the single view, with the
     * group strip; BACK returns to the grid at that tile. */
    s.group_opens = FM_PB_GROUP_KEY_FRAME;
    FM_Playback_settings(m, s);
    FM_Playback_focus(m, 0);
    assert(FM_Playback_key(m, FM_PB_OK) && m->view == FM_PB_SINGLE);
    assert(m->entry == cover && m->group == 0 && m->info == 0);
    assert(m->stack_group == 0 && m->stack_frame == cover && m->stack_back == FM_PB_LIBRARY);
    assert(m->library_item == 0 && m->group_back_library);
    assert(FM_Playback_key(m, FM_PB_RIGHT) && m->entry == 3 && m->group == 0);
    assert(FM_Playback_key(m, FM_PB_BACK));
    assert(m->view == FM_PB_LIBRARY && m->library_item == 0 && m->group == FM_PB_NONE);
    assert(!m->group_back_library);
    /* OVERVIEW again keeps the old route and BACK. */
    s.group_opens = FM_PB_GROUP_OVERVIEW;
    FM_Playback_settings(m, s);
    FM_Playback_focus(m, 0);
    assert(FM_Playback_key(m, FM_PB_OK) && m->view == FM_PB_STACK && m->stack_group == 0);
    assert(FM_Playback_key(m, FM_PB_BACK) && m->view == FM_PB_LIBRARY);
    puts("group opens: key frame by default, it opens the cover with its strip and BACK returns to the tile");
}

static void check_grid_settings(struct FM_PlaybackModel *m)
{
    struct FM_PlaybackSettings original = m->settings, setting = original;
    setting.grouped = 0;
    setting.headers = FM_PB_NO_HEADERS;
    setting.square = 1;
    setting.columns = 3;
    FM_Playback_settings(m, setting);
    assert(m->items == 10 && m->columns == 3 && FM_Playback_grid_rows(m) == 4);
    setting.grouped = 1;
    setting.group_mask &= ~(1u << FM_PB_BURST);
    setting.session_gap_minutes = 60;
    setting.headers = FM_PB_BY_DAY;
    FM_Playback_settings(m, setting);
    assert(m->items == 8 && m->storage.items[0].group == FM_PB_NONE);
    assert(FM_Playback_grid_rows(m) == 6);
    setting.columns = 5;
    FM_Playback_settings(m, setting);
    assert(m->columns == 4 && m->settings.columns == 4);
    setting.xmp_sidecars = 7;
    FM_Playback_settings(m, setting);
    assert(m->settings.xmp_sidecars == FM_PB_XMP_ON);
    FM_Playback_settings(m, original);
    assert(m->items == 6 && m->groups == 3);

    assert(FM_Playback_grid_scroll(0, 360, 120, 600, 432) == 60);
    assert(FM_Playback_grid_scroll(200, 210, 100, 800, 432) == 200);
    assert(FM_Playback_grid_scroll(200, 209, 100, 800, 432) == 163);
    assert(FM_Playback_grid_scroll(600, 540, 120, 660, 432) == 228);
    assert(FM_Playback_grid_scroll(228, 400, 80, 480, 432) == 48);
    assert(FM_Playback_grid_scroll(48, 0, 50, 380, 432) == 0);
    assert(FM_Playback_grid_anchor(500, 140, 900, 432) == 360);
    assert(FM_Playback_grid_anchor(20, 140, 900, 432) == 0);
    assert(FM_Playback_grid_anchor(500, -30, 600, 432) == 168);
}

static void motion_budget(void)
{
    const struct FM_PlaybackMotionBudget none = {0};
    const struct FM_PlaybackMotionBudget translate = {.placements = 3, .translate = 1};
    const struct FM_PlaybackMotionBudget resize = {.placements = 8, .resizes = 2, .translate = 1};
    assert(FM_Playback_motion_allowed(none, 0, 0));
    assert(!FM_Playback_motion_allowed(none, 1, 0));
    assert(FM_Playback_motion_allowed(translate, 3, 0));
    assert(!FM_Playback_motion_allowed(translate, 4, 0));
    assert(!FM_Playback_motion_allowed(translate, 1, 1));
    assert(FM_Playback_motion_allowed(resize, 8, 2));
    assert(!FM_Playback_motion_allowed(resize, 8, 3));
    assert(!FM_Playback_motion_allowed(resize, 9, 2));
    assert(!FM_Playback_motion_allowed(resize, 1, 2));
}

static uint32_t large_count(void *context)
{
    (void)context;
    return LARGE + 2;
}

static int large_entry(void *context, uint32_t index, struct FM_PlaybackEntry *out)
{
    (void)context;
    *out = (struct FM_PlaybackEntry){
        .key = index + 1, .captured = 86400 - 3 + index,
        .flags = index % 2 ? FM_PB_PICK : FM_PB_REJECT, .bytes = 1000000,
        .group_kind = FM_PB_BURST, .group_tag = index % 997 + 1,
        .group_index = LARGE + 2 - index,
    };
    if (index == 2 || index == 3) {
        out->group_kind = FM_PB_INTERVAL;
        out->group_tag = 0;
    }
    return 1;
}

static uint32_t cursor;
static unsigned catalog_paused, catalog_canceled;

static uint32_t catalog_start(void *context)
{
    (void)context;
    cursor = 0;
    return 1;
}

static void catalog_cancel(void *context, uint32_t id)
{
    (void)context;
    assert(id == 1);
    ++catalog_canceled;
}

static enum FM_PlaybackPoll read_catalog(void *context,
    uint32_t total, int (*read_entry)(void *, uint32_t, struct FM_PlaybackEntry *),
    struct FM_PlaybackEntry *out, uint8_t capacity, uint8_t *written)
{
    *written = 0;
    if (catalog_paused) return FM_PB_PENDING;
    while (*written < capacity && cursor < total) {
        if (read_entry(context, cursor++, &out[*written])) ++*written;
    }
    return cursor == total ? FM_PB_READY : FM_PB_PENDING;
}

static enum FM_PlaybackPoll catalog_poll(void *context, uint32_t id,
    struct FM_PlaybackEntry *out, uint8_t capacity, uint8_t *written)
{
    assert(id == 1);
    return read_catalog(context, count(context), entry, out, capacity, written);
}

static enum FM_PlaybackPoll large_catalog_poll(void *context, uint32_t id,
    struct FM_PlaybackEntry *out, uint8_t capacity, uint8_t *written)
{
    assert(id == 1);
    return read_catalog(context, large_count(context), large_entry, out, capacity, written);
}

static void check_large_catalogue(void)
{
    static struct FM_PlaybackEntry entries[LARGE];
    static struct FM_PlaybackGroup groups[LARGE];
    static struct FM_PlaybackItem items[LARGE];
    static struct FM_PlaybackIndex index[LARGE];
    static struct FM_PlaybackRowIndex rows[2 * LARGE];
    static struct FM_PlaybackSession sessions[LARGE];
    static uint16_t order[LARGE], group_of[LARGE], next[LARGE];
    static uint16_t tags[2 * LARGE], frames[LARGE], picks[LARGE], rejects[LARGE], live[LARGE];
    static uint16_t targets[LARGE];
    const struct FM_PlaybackStorage storage = {
        .entries = entries, .groups = groups, .items = items,
        .order = order, .group_of = group_of, .next = next, .capacity = LARGE,
        .index = index, .rows = rows, .sessions = sessions, .tags = tags, .frames = frames,
        .pick_order = picks, .reject_order = rejects, .live_order = live,
        .job_targets = targets,
    };
    const struct FM_PlaybackEngine engine = {
        .catalog_start = catalog_start, .catalog_poll = large_catalog_poll, .catalog_cancel = catalog_cancel,
    };
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, storage));
    assert(m.catalog_id && m.count == 64 && m.live_frames == 0);
    for (unsigned i = 0; i < 40 && m.catalog_id; ++i) FM_Playback_tick(&m);
    assert(!m.catalog_id);
    assert(m.count == LARGE && m.omitted == 2 && m.notice == FM_PB_NOTICE_TRUNCATED);
    assert(entries[order[0]].key == 3 && entries[order[LARGE - 1]].key == LARGE + 2);
    assert(group_of[order[0]] == group_of[order[1]] && groups[group_of[order[0]]].count == 2);
    assert(group_of[order[2]] == group_of[order[999]]);
    assert(entries[FM_Playback_group_entry(&m, group_of[order[2]], 0)].key > 5);
    assert(FM_Playback_pick_count(&m, 1) == 1000 && FM_Playback_reject_megabytes(&m) == 1000);
    for (uint16_t i = 0; i < 1000; ++i) {
        assert(entries[FM_Playback_pick_entry(&m, i)].key == 4 + 2u * i);
        assert(entries[FM_Playback_reject_entry(&m, i)].key == 3 + 2u * i);
    }
    for (uint16_t i = 0; i < m.items; ++i) {
        struct FM_PlaybackRow row;
        assert(FM_Playback_library_item_for(&m, items[i].entry) == i);
        assert(FM_Playback_grid_row(&m, FM_Playback_grid_row_for(&m, i), &row));
        assert(!row.header && i >= row.first && i < row.first + row.count);
    }
    assert(FM_Playback_library_item_on_day(&m, 0) != FM_PB_NONE);
    assert(FM_Playback_library_item_on_day(&m, 1) != FM_PB_NONE);
    assert(!FM_Playback_can(&m, FM_PB_CAN_ERASE));
}

static uint32_t backend_omitted(void *context)
{
    (void)context;
    return 3;
}

/* A backend that could not represent everything reports how many pictures or
 * files it left out; the model adds that to its own omissions, so the
 * truncation notice shows. */
static void check_catalog_omitted(void)
{
    static struct FM_PlaybackEntry entries[CAPACITY];
    static struct FM_PlaybackGroup groups[CAPACITY];
    static struct FM_PlaybackItem items[CAPACITY];
    static struct FM_PlaybackIndex index[CAPACITY];
    static struct FM_PlaybackRowIndex rows[2 * CAPACITY];
    static struct FM_PlaybackSession sessions[CAPACITY];
    static uint16_t order[CAPACITY], group_of[CAPACITY], next[CAPACITY];
    static uint16_t tags[2 * CAPACITY], frames[CAPACITY], picks[CAPACITY], rejects[CAPACITY], live[CAPACITY];
    static uint16_t targets[CAPACITY];
    const struct FM_PlaybackStorage storage = {
        .entries = entries, .groups = groups, .items = items,
        .order = order, .group_of = group_of, .next = next, .capacity = CAPACITY,
        .index = index, .rows = rows, .sessions = sessions, .tags = tags, .frames = frames,
        .pick_order = picks, .reject_order = rejects, .live_order = live, .job_targets = targets,
    };
    const struct FM_PlaybackEngine engine = {
        .catalog_start = catalog_start, .catalog_poll = catalog_poll,
        .catalog_cancel = catalog_cancel, .catalog_omitted = backend_omitted,
    };
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, storage));
    assert(!m.catalog_id);
    assert(m.count == 10 && m.omitted == 3 && m.notice == FM_PB_NOTICE_TRUNCATED);
}

/* A record for a frame the truncated catalogue omitted must survive: retain
 * only trims records after a complete traversal. */
struct mark_probe {
    uint16_t directory, file_number;
    unsigned int retain_calls, kept;
};

static void probe_retain(void *context, const struct FM_PlaybackEntry *entries, uint16_t count)
{
    struct mark_probe *probe = context;
    ++probe->retain_calls;
    probe->kept = 0;
    for (uint16_t i = 0; i < count; ++i) {
        const struct FM_PlaybackEntry *entry = &entries[i];
        if (!(entry->flags & FM_PB_ERASED) && entry->directory == probe->directory &&
            entry->file_number == probe->file_number)
            probe->kept = 1;
    }
}

static uint32_t no_omitted(void *context)
{
    (void)context;
    return 0;
}

static void check_truncated_keeps_marks(void)
{
    static struct FM_PlaybackEntry entries[CAPACITY];
    static struct FM_PlaybackGroup groups[CAPACITY];
    static struct FM_PlaybackItem items[CAPACITY];
    static struct FM_PlaybackIndex index[CAPACITY];
    static struct FM_PlaybackRowIndex rows[2 * CAPACITY];
    static struct FM_PlaybackSession sessions[CAPACITY];
    static uint16_t order[CAPACITY], group_of[CAPACITY], next[CAPACITY];
    static uint16_t tags[2 * CAPACITY], frames[CAPACITY], picks[CAPACITY], rejects[CAPACITY], live[CAPACITY];
    static uint16_t targets[CAPACITY];
    const struct FM_PlaybackStorage storage = {
        .entries = entries, .groups = groups, .items = items,
        .order = order, .group_of = group_of, .next = next, .capacity = CAPACITY,
        .index = index, .rows = rows, .sessions = sessions, .tags = tags, .frames = frames,
        .pick_order = picks, .reject_order = rejects, .live_order = live, .job_targets = targets,
    };
    struct mark_probe probe = {.directory = 100, .file_number = 999};
    const struct FM_PlaybackMarkHooks hooks = {.context = &probe, .retain = probe_retain};
    const struct FM_PlaybackEngine truncated = {
        .catalog_start = catalog_start, .catalog_poll = catalog_poll,
        .catalog_cancel = catalog_cancel, .catalog_omitted = backend_omitted,
    };
    const struct FM_PlaybackEngine complete = {
        .catalog_start = catalog_start, .catalog_poll = catalog_poll,
        .catalog_cancel = catalog_cancel, .catalog_omitted = no_omitted,
    };
    struct FM_PlaybackModel m;

    /* Hold the traversal until the model's mark hooks are in place. */
    catalog_paused = 1;
    probe.retain_calls = 0;
    probe.kept = 1;
    assert(FM_Playback_open(&m, &truncated, storage));
    assert(m.catalog_id);
    m.mark_hooks = &hooks;
    catalog_paused = 0;
    assert(FM_Playback_tick(&m));
    catalog_paused = 1;
    assert(!m.catalog_id && m.omitted == 3 && m.notice == FM_PB_NOTICE_TRUNCATED);
    assert(probe.retain_calls == 0 && probe.kept == 1);

    /* A complete traversal does retain: the omitted frame's record goes. */
    assert(FM_Playback_open(&m, &complete, storage));
    assert(m.catalog_id);
    m.mark_hooks = &hooks;
    catalog_paused = 0;
    assert(FM_Playback_tick(&m));
    catalog_paused = 0;
    assert(!m.catalog_id && !m.omitted && m.notice == FM_PB_NOTICE_NONE);
    assert(probe.retain_calls == 1 && probe.kept == 0);
}

/* A provisional entry: the frame the host names before the catalogue exists,
 * such as the one the camera's own screens already show. The single view shows
 * it; no key but the exits may act; the catalogue's arrival selects the same
 * frame, or leaves the newest when it does not have that frame. */
static void check_provisional_frame(void)
{
    static struct FM_PlaybackEntry entries[CAPACITY];
    static struct FM_PlaybackGroup groups[CAPACITY];
    static struct FM_PlaybackItem items[CAPACITY];
    static struct FM_PlaybackIndex index[CAPACITY];
    static struct FM_PlaybackRowIndex rows[2 * CAPACITY];
    static struct FM_PlaybackSession sessions[CAPACITY];
    static uint16_t order[CAPACITY], group_of[CAPACITY], next[CAPACITY];
    static uint16_t tags[2 * CAPACITY], frames[CAPACITY], picks[CAPACITY], rejects[CAPACITY];
    static uint16_t live[CAPACITY], targets[CAPACITY];
    const struct FM_PlaybackStorage storage = {
        .entries = entries, .groups = groups, .items = items,
        .order = order, .group_of = group_of, .next = next, .capacity = CAPACITY,
        .index = index, .rows = rows, .sessions = sessions, .tags = tags, .frames = frames,
        .pick_order = picks, .reject_order = rejects, .live_order = live, .job_targets = targets,
    };
    const struct FM_PlaybackEngine engine = {
        .catalog_start = catalog_start, .catalog_poll = catalog_poll,
        .catalog_cancel = catalog_cancel,
    };
    struct FM_PlaybackModel m;
    catalog_paused = 1;
    assert(FM_Playback_open(&m, &engine, storage));
    assert(m.catalog_id && !m.count && m.view == FM_PB_LIBRARY && m.entry == FM_PB_NONE);
    /* Only a frame the catalogue's own numbering can name is taken. */
    assert(!FM_Playback_provisional(&m, 100, 0, FM_PB_JPEG));
    assert(!FM_Playback_provisional(&m, 1000, 1, FM_PB_JPEG));
    assert(!FM_Playback_provisional(&m, 100, 10000, FM_PB_JPEG));
    assert(!FM_Playback_isProvisional(&m) && !FM_Playback_shown(&m, FM_PB_NONE));
    assert(FM_Playback_provisional(&m, 0, 363, FM_PB_RAW));
    const struct FM_PlaybackEntry *shown = FM_Playback_shown(&m, FM_PB_NONE);
    assert(shown && shown->directory == 0 && shown->file_number == 363 && shown->kind == FM_PB_RAW);
    assert(shown->flags == FM_PB_PROVISIONAL && !shown->key && !shown->captured);
    assert(m.view == FM_PB_SINGLE && m.entry == FM_PB_NONE && FM_Playback_isProvisional(&m));
    /* While the catalogue is listed the exits pass through and every other key
     * is consumed and dropped: no key may act on a frame that is not there. */
    assert(!FM_Playback_key(&m, FM_PB_BACK) && !FM_Playback_key(&m, FM_PB_PLAY));
    for (unsigned key = 0; key <= FM_PB_FN; ++key) {
        if (key == FM_PB_BACK || key == FM_PB_PLAY) continue;
        assert(FM_Playback_key(&m, key));
    }
    assert(m.view == FM_PB_SINGLE && FM_Playback_isProvisional(&m) && !m.job_active);
    assert(!m.handoff_kind && !m.notice);
    /* The catalogue arrives with the frame: the same frame, selected. */
    catalog_paused = 0;
    assert(FM_Playback_tick(&m));
    assert(!m.catalog_id && !FM_Playback_isProvisional(&m) && m.count == 10);
    assert(m.entry == 3 && m.storage.entries[m.entry].file_number == 363);
    assert(m.library_item == FM_Playback_library_item_for(&m, m.entry));
    assert(FM_Playback_shown(&m, m.entry) == &m.storage.entries[m.entry]);
    assert(!FM_Playback_shown(&m, FM_PB_NONE));
    /* Steps pressed during the traversal start at the frame it names; a pick
     * pressed then is dropped. */
    catalog_paused = 1;
    assert(FM_Playback_open(&m, &engine, storage));
    assert(FM_Playback_key(&m, FM_PB_LEFT));
    assert(FM_Playback_provisional(&m, 0, 366, FM_PB_JPEG));
    assert(FM_Playback_key(&m, FM_PB_FRONT_LEFT) && FM_Playback_key(&m, FM_PB_AFL));
    catalog_paused = 0;
    assert(FM_Playback_tick(&m));
    assert(!m.catalog_id && m.view == FM_PB_SINGLE && m.entry != 6);
    const uint16_t stepped = m.entry;
    assert(FM_Playback_key(&m, FM_PB_RIGHT) && FM_Playback_key(&m, FM_PB_RIGHT) && m.entry == 6);
    assert(m.storage.entries[stepped].flags == sample[stepped].flags);
    /* They are taken once: the next traversal starts without them. */
    catalog_paused = 1;
    assert(FM_Playback_open(&m, &engine, storage));
    assert(FM_Playback_provisional(&m, 0, 366, FM_PB_JPEG));
    catalog_paused = 0;
    assert(FM_Playback_tick(&m) && m.entry == 6);
    /* A frame the catalogue does not have leaves the newest item. */
    catalog_paused = 1;
    assert(FM_Playback_open(&m, &engine, storage));
    assert(FM_Playback_provisional(&m, 0, 777, FM_PB_MOVIE));
    catalog_paused = 0;
    assert(FM_Playback_tick(&m));
    assert(!FM_Playback_isProvisional(&m) && m.entry == 9);
    /* A catalogue that is already there selects the frame at once. */
    assert(FM_Playback_open(&m, &engine, storage));
    assert(!m.catalog_id && m.entry == 9);
    assert(FM_Playback_provisional(&m, 0, 366, FM_PB_MOVIE));
    assert(!FM_Playback_isProvisional(&m) && m.view == FM_PB_SINGLE && m.entry == 6);
    assert(m.storage.entries[6].file_number == 366);
    /* A kind the host could not tell stays unknown, never a default. */
    assert(FM_Playback_provisional(&m, 0, 362, 0xff));
    assert(m.entry == 2 && m.storage.entries[2].kind != 0xff);
    catalog_paused = 1;
    assert(FM_Playback_open(&m, &engine, storage));
    assert(FM_Playback_provisional(&m, 0, 362, 0xff));
    assert(FM_Playback_shown(&m, FM_PB_NONE)->kind == 0xff);
    catalog_paused = 0;
    assert(FM_Playback_tick(&m));
    puts("provisional entry: shown before the catalogue, same frame selected after");
}

/* The provisional frame's picture, before the catalogue is complete: the
 * records carry the frame's key, the model takes the key of the record that
 * names the provisional frame, and the tick reports the change so the page
 * asks for that picture. The finished catalogue then selects the same record,
 * so the picture the page decoded keeps its key. */
static unsigned partial_limit, partial_delivered;

static enum FM_PlaybackPoll partial_catalog_poll(void *context, uint32_t id,
    struct FM_PlaybackEntry *out, uint8_t capacity, uint8_t *written)
{
    assert(id == 1);
    const uint32_t total = count(context);
    *written = 0;
    while (*written < capacity && partial_delivered < partial_limit &&
           partial_delivered < total) {
        if (entry(context, partial_delivered++, &out[*written])) ++*written;
    }
    return partial_delivered >= total ? FM_PB_READY : FM_PB_PENDING;
}

static void check_provisional_key(void)
{
    static struct FM_PlaybackEntry entries[CAPACITY];
    static struct FM_PlaybackGroup groups[CAPACITY];
    static struct FM_PlaybackItem items[CAPACITY];
    static struct FM_PlaybackIndex index[CAPACITY];
    static struct FM_PlaybackRowIndex rows[2 * CAPACITY];
    static struct FM_PlaybackSession sessions[CAPACITY];
    static uint16_t order[CAPACITY], group_of[CAPACITY], next[CAPACITY];
    static uint16_t tags[2 * CAPACITY], frames[CAPACITY], picks[CAPACITY], rejects[CAPACITY];
    static uint16_t live[CAPACITY], targets[CAPACITY];
    const struct FM_PlaybackStorage storage = {
        .entries = entries, .groups = groups, .items = items,
        .order = order, .group_of = group_of, .next = next, .capacity = CAPACITY,
        .index = index, .rows = rows, .sessions = sessions, .tags = tags, .frames = frames,
        .pick_order = picks, .reject_order = rejects, .live_order = live, .job_targets = targets,
    };
    const struct FM_PlaybackEngine engine = {
        .catalog_start = catalog_start, .catalog_poll = partial_catalog_poll,
        .catalog_cancel = catalog_cancel,
    };
    struct FM_PlaybackModel m;
    partial_delivered = 0;
    partial_limit = 0;
    assert(FM_Playback_open(&m, &engine, storage));
    assert(m.catalog_id && !m.count);
    assert(FM_Playback_provisional(&m, 0, 363, FM_PB_RAW));
    const struct FM_PlaybackEntry *shown = FM_Playback_shown(&m, FM_PB_NONE);
    assert(shown && !shown->key);
    /* The folder walk ends: the first records arrive, one names the frame. */
    partial_limit = 4;
    assert(FM_Playback_tick(&m));
    assert(m.catalog_id && m.count == 4 && FM_Playback_isProvisional(&m));
    assert(m.view == FM_PB_SINGLE && m.entry == FM_PB_NONE);
    shown = FM_Playback_shown(&m, FM_PB_NONE);
    assert(shown && shown->key == sample[3].key && shown->directory == 0 &&
           shown->file_number == 363);
    /* Nothing new arrived: no change to report. */
    assert(!FM_Playback_tick(&m));
    assert(m.count == 4 && FM_Playback_shown(&m, FM_PB_NONE)->key == sample[3].key);
    /* The rest of the catalogue: the same frame becomes the entry, so the key
     * its picture was asked for stays, and nothing was left out. */
    partial_limit = sizeof(sample) / sizeof(*sample);
    assert(FM_Playback_tick(&m));
    assert(!m.catalog_id && !FM_Playback_isProvisional(&m) && m.count == 10);
    assert(m.entry == 3 && m.storage.entries[m.entry].key == sample[3].key);
    assert(!m.omitted && m.notice == FM_PB_NOTICE_NONE);
    puts("provisional key: taken from the catalogue's first records, kept");
}

static void check_stack_mask(struct FM_PlaybackModel *m)
{
    use_overview(m);
    m->view = FM_PB_LIBRARY;
    m->library_tab = FM_PB_LIBRARY_ALL;
    FM_Playback_focus(m, 0);
    assert(FM_Playback_key(m, FM_PB_OK) && m->view == FM_PB_STACK);
    uint16_t burst = m->stack_group;
    m->storage.entries[m->storage.groups[1].first].flags |= FM_PB_UNGROUPED;
    m->settings.group_mask &= ~(1u << FM_PB_INTERVAL);
    FM_Playback_rebuild(m);
    assert(FM_Playback_key(m, FM_PB_FRONT_RIGHT) && m->stack_group == burst);
    m->storage.entries[m->stack_frame].flags |= FM_PB_ERASED;
    FM_Playback_rebuild(m);
    assert(m->view == FM_PB_LIBRARY && m->stack_group == FM_PB_NONE && m->stack_frame == FM_PB_NONE);
}

struct remembered { unsigned calls; uint32_t key; uint8_t flags; };

static void remember_probe(void *context, const struct FM_PlaybackEntry *entry)
{
    struct remembered *r = context;
    ++r->calls;
    r->key = entry->key;
    r->flags = entry->flags;
}

static unsigned ungrouped_frames(const struct FM_PlaybackModel *m)
{
    unsigned n = 0;
    for (uint16_t i = 0; i < m->count; ++i) n += (m->storage.entries[i].flags & FM_PB_UNGROUPED) != 0;
    return n;
}

/* Taking a group apart can be undone: with Q while its notice shows, from the
 * menus afterwards, and it is remembered by the group's first frame alone. */
static void check_ungroup(struct FM_PlaybackModel *m)
{
    struct remembered saved = {0};
    const struct FM_PlaybackMarkHooks hooks = {.context = &saved, .remember = remember_probe};
    m->mark_hooks = &hooks;
    m->view = FM_PB_LIBRARY;
    m->library_tab = FM_PB_LIBRARY_ALL;
    FM_Playback_focus(m, 0);
    const uint16_t items = m->items, first = m->storage.groups[0].first;
    const uint16_t count = m->storage.groups[0].count;
    const uint32_t key = m->storage.entries[first].key;
    assert(m->storage.items[0].group == 0 && count > 2 && !FM_Playback_ungrouped(m, 0));

    assert(FM_Playback_key(m, FM_PB_Q) && m->view == FM_PB_ACTIONS);
    assert(FM_Playback_action(m, FM_PB_ROW_UNGROUP, 0, 0) && m->view == FM_PB_LIBRARY);
    assert(FM_Playback_ungrouped(m, 0) && m->items == items + count - 1);
    assert(m->notice == FM_PB_NOTICE_UNGROUPED && m->undo_ungroup == first);
    assert(ungrouped_frames(m) == 1 && saved.calls == 1 && saved.key == key &&
           (saved.flags & FM_PB_UNGROUPED));

    /* Q while the notice shows. */
    assert(FM_Playback_key(m, FM_PB_Q) && m->view == FM_PB_LIBRARY && m->items == items);
    assert(!ungrouped_frames(m) && m->undo_ungroup == FM_PB_NONE && m->library_item == 0);
    assert(saved.calls == 2 && saved.key == key && !(saved.flags & FM_PB_UNGROUPED));

    /* Any other key the model takes ends the undo; Q then opens the group's menu. */
    assert(FM_Playback_key(m, FM_PB_Q) && FM_Playback_action(m, FM_PB_ROW_UNGROUP, 0, 0));
    assert(!FM_Playback_key(m, FM_PB_RIGHT) && m->undo_ungroup == first);
    assert(FM_Playback_key(m, FM_PB_REAR_OUT) && m->undo_ungroup == FM_PB_NONE);
    FM_Playback_focus(m, 1);
    assert(FM_Playback_key(m, FM_PB_Q) && m->view == FM_PB_ACTIONS && FM_Playback_ungrouped(m, 0));
    assert(FM_Playback_action(m, FM_PB_ROW_UNGROUP, 0, 0) && m->view == FM_PB_LIBRARY);
    assert(m->items == items && m->library_item == 0 && m->undo_ungroup == FM_PB_NONE &&
           m->notice != FM_PB_NOTICE_UNGROUPED);

    /* From the single view, through the quick menu: the group's strip returns. */
    FM_Playback_focus(m, 0);
    assert(FM_Playback_key(m, FM_PB_Q) && FM_Playback_action(m, FM_PB_ROW_UNGROUP, 0, 0));
    FM_Playback_focus(m, 1);
    const uint16_t shown = m->storage.items[1].entry;
    assert(FM_Playback_key(m, FM_PB_OK) && m->view == FM_PB_SINGLE && m->entry == shown);
    assert(m->group == FM_PB_NONE);
    assert(FM_Playback_key(m, FM_PB_OK) && m->view == FM_PB_QUICK);
    assert(FM_Playback_action(m, FM_PB_ROW_UNGROUP, 0, 0) && m->view == FM_PB_SINGLE);
    assert(m->entry == shown && m->group == 0 && m->items == items && !ungrouped_frames(m));

    /* Erasing the first frame hands the state to the next one. */
    assert(FM_Playback_key(m, FM_PB_Q) && FM_Playback_action(m, FM_PB_ROW_UNGROUP, 0, 0));
    m->view = FM_PB_LIBRARY;
    FM_Playback_focus(m, 0);
    const uint16_t second = m->storage.next[first];
    assert(FM_Playback_key(m, FM_PB_DELETE_HELD) && m->erase_entry == first);
    assert(FM_Playback_action(m, FM_PB_ROW_ERASE, 0, 0));
    drain(m);
    assert((m->storage.entries[first].flags & FM_PB_ERASED) && m->storage.groups[0].first == second);
    assert(FM_Playback_ungrouped(m, 0) && saved.key == m->storage.entries[second].key &&
           (saved.flags & FM_PB_UNGROUPED));
    m->mark_hooks = 0;
    puts("ungroup: undone with Q and from both menus, kept by the first frame");
}

static void check_cancel_and_empty(struct FM_PlaybackModel *m, struct test_backend *backend)
{
    m->view = FM_PB_LIBRARY;
    m->library_tab = FM_PB_LIBRARY_ALL;
    m->storage.entries[0].flags |= FM_PB_REJECT;
    m->storage.entries[8].flags |= FM_PB_REJECT;
    FM_Playback_rebuild(m);
    assert(FM_Playback_key(m, FM_PB_DELETE_HELD));
    assert(FM_Playback_action(m, FM_PB_ROW_PURGE, 0, 0));
    assert(FM_Playback_action(m, FM_PB_ROW_ERASE_REJECTS, 0, 0));
    unsigned submitted = backend->submitted;
    assert(!FM_Playback_tick(m) && backend->submitted == submitted + 1);
    assert(FM_Playback_key(m, FM_PB_LEFT) && m->notice == FM_PB_NOTICE_BUSY);
    assert(FM_Playback_key(m, FM_PB_BACK) && backend->canceled == 1);
    drain(m);
    assert(m->job_done == 1 && m->job_total == 2 && m->notice == FM_PB_NOTICE_BATCH_RESULT);
    assert(FM_Playback_reject_count(m) == 1 && FM_Playback_reject_entry(m, 0) == 8);

    m->storage.entries[1].flags |= FM_PB_REJECT;
    m->storage.entries[2].flags |= FM_PB_REJECT;
    FM_Playback_rebuild(m);
    assert(FM_Playback_key(m, FM_PB_DELETE_HELD));
    assert(FM_Playback_action(m, FM_PB_ROW_PURGE, 0, 0));
    assert(FM_Playback_action(m, FM_PB_ROW_ERASE_REJECTS, 0, 0));
    submitted = backend->submitted;
    for (unsigned i = 0; i < 5 && backend->submitted < submitted + 2; ++i) FM_Playback_tick(m);
    assert(backend->submitted == submitted + 2 && backend->last.key == 3);
    backend->fail = 1;
    drain(m);
    backend->fail = 0;
    assert(backend->submitted == submitted + 2 && m->job_done == 1 && m->job_total == 3);
    assert(m->notice == FM_PB_NOTICE_BATCH_RESULT && FM_Playback_reject_count(m) == 2);
    assert(FM_Playback_reject_entry(m, 0) == 2 && FM_Playback_reject_entry(m, 1) == 8);

    for (uint16_t i = 0; i < m->count; ++i)
        if (i != 8) m->storage.entries[i].flags |= FM_PB_ERASED;
    FM_Playback_rebuild(m);
    assert(m->entry == 8 && m->items == 1);
    assert(FM_Playback_key(m, FM_PB_PLAY));
    assert(FM_Playback_key(m, FM_PB_REAR_IN) && m->view == FM_PB_ZOOM_VIEW);
    assert(FM_Playback_key(m, FM_PB_DELETE_HELD));
    assert(!FM_Playback_action(m, FM_PB_ROW_ERASE_JPEG, 0, 0));
    assert(FM_Playback_action(m, FM_PB_ROW_ERASE, 0, 0));
    submitted = backend->submitted;
    assert(!FM_Playback_tick(m) && backend->last.value == FM_PB_ERASE_JPEG);
    drain(m);
    assert(backend->submitted == submitted + 2);
    assert(m->entry == FM_PB_NONE && m->view == FM_PB_LIBRARY);
    assert(m->stack_group == FM_PB_NONE && m->action_group == FM_PB_NONE);
    assert(!m->picks_item && !m->reject_item && !m->info);
    for (unsigned key = FM_PB_UP; key <= FM_PB_FN; ++key) FM_Playback_key(m, key);
    assert(!FM_Playback_key(m, FM_PB_BACK) && !FM_Playback_key(m, FM_PB_PLAY));
    assert(m->entry == FM_PB_NONE);
}

/* --- provisional records and their finished changes --- */

enum { CHANGE_CAPACITY = 64 };

struct change_engine {
    const struct FM_PlaybackEntry *records;
    unsigned total, cursor;
    struct FM_PlaybackEntry changes[CHANGE_CAPACITY];
    unsigned change_count, change_at, chunk;
    uint32_t want_key[16];
    unsigned want_calls, wants;
    struct FM_PlaybackJob last;
    uint32_t keys[16];
    unsigned key_count;
    unsigned submitted, delay;
};

static struct FM_PlaybackEntry change_entries[CHANGE_CAPACITY];
static struct FM_PlaybackGroup change_groups[CHANGE_CAPACITY];
static struct FM_PlaybackItem change_items[CHANGE_CAPACITY];
static uint16_t change_order[CHANGE_CAPACITY], change_group_of[CHANGE_CAPACITY];
static uint16_t change_next[CHANGE_CAPACITY];
static struct FM_PlaybackIndex change_index[CHANGE_CAPACITY];
static struct FM_PlaybackRowIndex change_rows[2 * CHANGE_CAPACITY];
static struct FM_PlaybackSession change_sessions[CHANGE_CAPACITY];
static uint16_t change_tags[2 * CHANGE_CAPACITY], change_frames[CHANGE_CAPACITY];
static uint16_t change_targets[CHANGE_CAPACITY];
static uint16_t change_picks[CHANGE_CAPACITY], change_rejects[CHANGE_CAPACITY];
static uint16_t change_live[CHANGE_CAPACITY];

static struct FM_PlaybackStorage change_storage(void)
{
    return (struct FM_PlaybackStorage){
        .entries = change_entries, .groups = change_groups, .items = change_items,
        .order = change_order, .group_of = change_group_of, .next = change_next,
        .capacity = CHANGE_CAPACITY, .index = change_index, .rows = change_rows,
        .sessions = change_sessions, .tags = change_tags, .frames = change_frames,
        .pick_order = change_picks, .reject_order = change_rejects, .live_order = change_live,
        .job_targets = change_targets,
    };
}

static uint32_t change_catalog_start(void *context)
{
    struct change_engine *engine = context;
    engine->cursor = 0;
    return 1;
}

static enum FM_PlaybackPoll change_catalog_poll(void *context, uint32_t id,
    struct FM_PlaybackEntry *out, uint8_t capacity, uint8_t *written)
{
    struct change_engine *engine = context;
    (void)id;
    *written = 0;
    while (*written < capacity && engine->cursor < engine->total)
        out[(*written)++] = engine->records[engine->cursor++];
    return engine->cursor == engine->total ? FM_PB_READY : FM_PB_PENDING;
}

static void change_catalog_cancel(void *context, uint32_t id)
{
    (void)context;
    (void)id;
}

static uint8_t change_catalog_changes(void *context, struct FM_PlaybackEntry *out, uint8_t capacity)
{
    struct change_engine *engine = context;
    unsigned limit = engine->chunk && engine->chunk < capacity ? engine->chunk : capacity;
    uint8_t written = 0;
    while (written < limit && engine->change_at < engine->change_count)
        out[written++] = engine->changes[engine->change_at++];
    return written;
}

static void change_catalog_want(void *context, uint32_t key)
{
    struct change_engine *engine = context;
    ++engine->want_calls;
    if (engine->wants < sizeof(engine->want_key) / sizeof(*engine->want_key))
        engine->want_key[engine->wants++] = key;
}

static uint32_t change_submit(void *context, const struct FM_PlaybackJob *job)
{
    struct change_engine *engine = context;
    engine->last = *job;
    if (engine->key_count < sizeof(engine->keys) / sizeof(*engine->keys))
        engine->keys[engine->key_count] = job->key;
    ++engine->key_count;
    ++engine->submitted;
    engine->delay = 1;
    return engine->submitted;
}

static enum FM_PlaybackPoll change_job(void *context, uint32_t id)
{
    struct change_engine *engine = context;
    assert(engine->submitted == id);
    if (engine->delay) {
        --engine->delay;
        return FM_PB_PENDING;
    }
    return FM_PB_READY;
}

static void change_cancel_job(void *context, uint32_t id)
{
    (void)context;
    (void)id;
}

static struct FM_PlaybackEngine change_engine_of(struct change_engine *engine)
{
    return (struct FM_PlaybackEngine){
        .context = engine, .capabilities = FM_PB_CAN_RATE | FM_PB_CAN_ERASE,
        .catalog_start = change_catalog_start, .catalog_poll = change_catalog_poll,
        .catalog_cancel = change_catalog_cancel, .catalog_changes = change_catalog_changes,
        .catalog_want = change_catalog_want, .submit = change_submit, .job = change_job,
        .cancel_job = change_cancel_job,
    };
}

static void queue_changes(struct change_engine *engine, const struct FM_PlaybackEntry *records,
                          unsigned first, unsigned last)
{
    engine->change_count = engine->change_at = 0;
    for (unsigned i = first; i < last; ++i) engine->changes[engine->change_count++] = records[i];
}

static void provisional_run(struct change_engine *engine, struct FM_PlaybackEntry *records,
                            unsigned total)
{
    *engine = (struct change_engine){.records = records, .total = total};
}

/* Every record provisional, as the folder listing alone delivers it. */
static void provisional_records(struct FM_PlaybackEntry *records, unsigned total,
                                uint32_t first_captured)
{
    for (unsigned i = 0; i < total; ++i)
        records[i] = (struct FM_PlaybackEntry){
            .key = i + 1, .file_number = 100 + i, .directory = 100,
            .captured = first_captured + i * 60, .bytes = 3000000 + i,
            .kind = FM_PB_JPEG, .flags = FM_PB_PROVISIONAL,
        };
}

/* Finished record: same slot facts, real picture facts. */
static struct FM_PlaybackEntry finished(const struct FM_PlaybackEntry *from, uint32_t captured)
{
    struct FM_PlaybackEntry record = *from;
    record.flags &= ~FM_PB_PROVISIONAL;
    record.captured = captured;
    record.width = 6000;
    record.height = 4000;
    record.orientation = 1;
    record.rating = 3;
    return record;
}

/* File order (the camera's): folder, then file number, whatever the times
 * say; a header read later changes no place. By capture time the same
 * records sort by their times. */
/* A copy developed from a burst frame sits behind that frame, opens its RAW
 * and does not move the burst's cover; a loose copy goes last, without a RAW. */
static void check_burst_copy(void)
{
    static struct FM_PlaybackEntry records[5];
    for (unsigned i = 0; i < 5; ++i)
        records[i] = (struct FM_PlaybackEntry){
            .key = 40 + i, .directory = 100, .file_number = (uint16_t)(40 + i),
            .captured = 1700000010u + i, .bytes = 1000, .kind = i < 3 ? FM_PB_RAW : FM_PB_JPEG,
            .group_kind = FM_PB_BURST, .group_tag = 777, .group_index = (uint16_t)(i + 1),
        };
    records[3].group_index = 2;
    records[3].captured = records[1].captured - 1; /* sorts before its RAW by time */
    records[4].group_index = FM_PB_INDEX_LOOSE;
    struct change_engine backend;
    provisional_run(&backend, records, 5);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    assert(m.groups == 1 && m.items == 1 && m.storage.groups[0].count == 5);
    static const uint32_t order[5] = {40, 41, 43, 42, 44};
    uint16_t at[5];
    for (uint16_t i = 0; i < 5; ++i) {
        at[i] = FM_Playback_group_entry(&m, 0, i);
        assert(m.storage.entries[at[i]].key == order[i]);
    }
    struct FM_PlaybackSettings s = m.settings;
    s.cover = FM_PB_MIDDLE;
    FM_Playback_settings(&m, s);
    assert(m.storage.entries[m.storage.groups[0].cover].key == 41);
    s.cover = FM_PB_FIRST_PICK;
    FM_Playback_settings(&m, s);
    assert(m.storage.entries[m.storage.groups[0].cover].key == 40);
    for (int grouped = 1; grouped >= 0; --grouped) {
        s.grouped = (uint8_t)grouped;
        FM_Playback_settings(&m, s);
        assert(FM_Playback_rawTarget(&m, at[2]) == at[1]);
        assert(FM_Playback_rawTarget(&m, at[4]) == FM_PB_NONE);
    }
    puts("burst copy: behind its frame, Q opens its RAW, cover stays");
}

static void check_edits_group(void)
{
    static struct FM_PlaybackEntry records[3];
    const uint32_t tag = 33779;
    records[0] = (struct FM_PlaybackEntry){
        .key = 20, .directory = 100, .file_number = 20, .captured = 1700000010u,
        .bytes = 1000, .kind = FM_PB_JPEG_RAW, .group_kind = FM_PB_EDITS,
        .group_tag = tag, .group_index = 0,
    };
    records[1] = (struct FM_PlaybackEntry){
        .key = 10, .directory = 100, .file_number = 10, .captured = 1700000001u,
        .bytes = 1000, .kind = FM_PB_JPEG, .group_kind = FM_PB_EDITS,
        .group_tag = tag, .group_index = 1,
    };
    records[2] = (struct FM_PlaybackEntry){
        .key = 11, .directory = 100, .file_number = 11, .captured = 1700000002u,
        .bytes = 1000, .kind = FM_PB_JPEG, .group_kind = FM_PB_EDITS,
        .group_tag = tag, .group_index = 2,
    };
    struct change_engine backend;
    provisional_run(&backend, records, 3);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    assert(m.count == 3 && m.groups == 1 && m.items == 1);
    assert(m.storage.groups[0].count == 3);
    assert(m.storage.entries[FM_Playback_group_entry(&m, 0, 0)].key == 20);
    assert(m.storage.entries[FM_Playback_group_entry(&m, 0, 1)].key == 10);
    assert(m.storage.entries[FM_Playback_group_entry(&m, 0, 2)].key == 11);
    /* Latest edit is the default cover; manual KEY overrides; MIDDLE/PICK do not. */
    assert(m.storage.entries[m.storage.groups[0].cover].key == 11);
    for (uint16_t i = 0; i < m.count; ++i)
        if (m.storage.entries[i].key == 20) m.storage.entries[i].flags |= FM_PB_PICK;
    struct FM_PlaybackSettings s = m.settings;
    s.cover = FM_PB_MIDDLE;
    FM_Playback_settings(&m, s);
    assert(m.storage.entries[m.storage.groups[0].cover].key == 11);
    s.cover = FM_PB_FIRST_PICK;
    FM_Playback_settings(&m, s);
    assert(m.storage.entries[m.storage.groups[0].cover].key == 11);
    for (uint16_t i = 0; i < m.count; ++i)
        if (m.storage.entries[i].key == 10) m.storage.entries[i].flags |= FM_PB_KEY;
    FM_Playback_rebuild(&m);
    assert(m.storage.entries[m.storage.groups[0].cover].key == 10);
    for (uint16_t i = 0; i < m.count; ++i)
        m.storage.entries[i].flags &= (uint8_t)~(FM_PB_KEY | FM_PB_PICK);
    FM_Playback_rebuild(&m);
    assert(m.storage.entries[m.storage.groups[0].cover].key == 11);

    /* Pressing Q / EDIT on a developed JPEG targets the group's original RAF. */
    uint16_t jpg_idx = FM_PB_NONE, raf_idx = FM_PB_NONE;
    for (uint16_t i = 0; i < m.count; ++i) {
        if (m.storage.entries[i].key == 11) jpg_idx = i;
        if (m.storage.entries[i].key == 20) raf_idx = i;
    }
    assert(jpg_idx != FM_PB_NONE && raf_idx != FM_PB_NONE);
    assert(FM_Playback_rawTarget(&m, jpg_idx) == raf_idx);
    assert(FM_Playback_rawTarget(&m, raf_idx) == raf_idx);
    engine.capabilities |= FM_PB_CAN_HANDOFF_RAW;
    m.engine = &engine;
    m.entry = jpg_idx;
    m.view = FM_PB_SINGLE;
    assert(FM_Playback_key(&m, FM_PB_Q));
    assert(m.handoff_kind == FM_PB_HANDOFF_RAW && m.handoff_entry == raf_idx &&
           m.handoff_source == jpg_idx);
    uint16_t got_entry = FM_PB_NONE;
    uint8_t got_kind = FM_PB_HANDOFF_NONE;
    assert(FM_Playback_takeHandoff(&m, &got_entry, &got_kind));
    assert(got_entry == raf_idx && got_kind == FM_PB_HANDOFF_RAW && m.handoff_source == FM_PB_NONE);

    /* The mask bit stacks and un-stacks EDITS like the other kinds. */
    s.group_mask &= (uint8_t)~(1u << FM_PB_EDITS);
    FM_Playback_settings(&m, s);
    assert(m.items == 3 && m.storage.items[0].group == FM_PB_NONE);
    s.group_mask |= (uint8_t)(1u << FM_PB_EDITS);
    FM_Playback_settings(&m, s);
    assert(m.items == 1 && m.storage.items[0].group == 0);

    /* Erasing the original leaves the developments; erasing down to one
     * frame stops stacking the group. */
    for (uint16_t i = 0; i < m.count; ++i)
        if (m.storage.entries[i].key == 20) m.storage.entries[i].flags |= FM_PB_ERASED;
    FM_Playback_rebuild(&m);
    assert(m.live_frames == 2 && m.storage.groups[0].count == 2);
    assert(m.storage.entries[FM_Playback_group_entry(&m, 0, 0)].key == 10);
    assert(m.storage.entries[FM_Playback_group_entry(&m, 0, 1)].key == 11);
    for (uint16_t i = 0; i < m.count; ++i)
        if (m.storage.entries[i].key == 10) m.storage.entries[i].flags |= FM_PB_ERASED;
    FM_Playback_rebuild(&m);
    assert(m.live_frames == 1 && m.storage.groups[0].count == 1);
    assert(m.items == 1 && m.storage.items[0].group == FM_PB_NONE);
    puts("edits group: original first, cover latest edit, rawTarget resolves RAF, mask bit, erase shrinks it");
}

static void check_file_order(void)
{
    static struct FM_PlaybackEntry records[8], changes[8];
    /* Delivered out of order: folder 101 first; the times run backwards. */
    for (unsigned i = 0; i < 8; ++i) {
        const unsigned folder = i < 4 ? 101 : 100, number = 10 + i % 4;
        records[i] = (struct FM_PlaybackEntry){
            .key = folder * 65536u + number, .directory = (uint16_t)folder,
            .file_number = (uint16_t)number, .captured = 1700000000u - i * 60u,
            .bytes = 1000, .kind = FM_PB_JPEG, .flags = FM_PB_PROVISIONAL,
        };
    }
    struct change_engine backend;
    provisional_run(&backend, records, 8);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    engine.order = FM_PB_ORDER_FILE;
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    assert(!m.catalog_id && m.count == 8 && m.items == 8);
    for (unsigned i = 0; i < 8; ++i) {
        const struct FM_PlaybackEntry *e = &m.storage.entries[m.storage.items[i].entry];
        assert(e->directory == (i < 4 ? 100 : 101) && e->file_number == 10 + i % 4);
    }
    uint16_t before_change[8];
    for (unsigned i = 0; i < 8; ++i) before_change[i] = m.storage.items[i].entry;
    const uint16_t selected = m.entry;
    /* Headers whose capture times reverse the order once more. */
    for (unsigned i = 0; i < 8; ++i) changes[i] = finished(&records[i], 1600000000u + i * 3600u);
    queue_changes(&backend, changes, 0, 8);
    assert(FM_Playback_tick(&m));
    assert(m.entry == selected && m.items == 8);
    for (unsigned i = 0; i < 8; ++i) assert(m.storage.items[i].entry == before_change[i]);

    /* The same records by capture time: newest file first in time is last. */
    provisional_run(&backend, records, 8);
    engine.order = FM_PB_ORDER_CAPTURED;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    for (unsigned i = 0; i + 1 < 8; ++i)
        assert(m.storage.entries[m.storage.items[i].entry].captured <
               m.storage.entries[m.storage.items[i + 1].entry].captured);
    puts("catalogue: file order is the folder and file number, and headers move nothing");
}

static void check_changes_group(void)
{
    static struct FM_PlaybackEntry records[40], changes[40];
    struct change_engine backend;
    provisional_run(&backend, records, 40);
    provisional_records(records, 40, 1700000000);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    assert(!m.catalog_id && m.count == 40 && m.view == FM_PB_SINGLE);
    assert(m.entry == 39 && m.live_frames == 40 && m.groups == 0 && m.items == 40);
    assert(m.storage.entries[m.entry].flags & FM_PB_PROVISIONAL);
    uint16_t selected = m.entry;
    uint32_t revision = m.revision;

    for (unsigned i = 0; i < 40; ++i)
        changes[i] = finished(&records[i], records[i].captured - i % 3);
    queue_changes(&backend, changes, 0, 20);
    assert(FM_Playback_tick(&m));
    assert(m.entry == selected && m.count == 40 && m.live_frames == 40);
    assert(m.items == 40 && m.groups == 0 && m.revision == revision + 1);
    assert(FM_Playback_library_item_for(&m, m.entry) == m.library_item);
    assert(!(m.storage.entries[0].flags & FM_PB_PROVISIONAL));
    assert(m.storage.entries[0].width == 6000 && m.storage.entries[0].rating == 3);
    assert(m.storage.entries[20].flags & FM_PB_PROVISIONAL);

    for (unsigned i = 29; i < 32; ++i) {
        changes[i].group_kind = FM_PB_BURST;
        changes[i].group_tag = 0x51;
        changes[i].group_index = (uint16_t)(i - 29);
    }
    queue_changes(&backend, changes, 20, 40);
    revision = m.revision;
    assert(FM_Playback_tick(&m));
    assert(m.entry == selected && m.count == 40 && m.live_frames == 40);
    assert(m.revision == revision + 1);
    assert(FM_Playback_library_item_for(&m, m.entry) == m.library_item);
    assert(m.groups == 1 && m.storage.groups[0].count == 3);
    assert(m.items == 38);
    assert(m.storage.group_of[29] == m.storage.group_of[30]);
    assert(m.storage.group_of[30] == m.storage.group_of[31]);
    for (unsigned n = 0; n < 3; ++n)
        assert(m.storage.entries[FM_Playback_group_entry(&m, m.storage.group_of[29], (uint16_t)n)].key == 30 + n);
    assert(!(m.storage.entries[39].flags & FM_PB_PROVISIONAL));
}

static void check_changes_order(void)
{
    static struct FM_PlaybackEntry records[3];
    struct change_engine backend;
    provisional_run(&backend, records, 3);
    provisional_records(records, 3, 1000);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    assert(m.entry == 2 && m.storage.order[2] == 2);
    struct FM_PlaybackEntry record = finished(&records[2], 1030);
    queue_changes(&backend, &record, 0, 1);
    assert(FM_Playback_tick(&m));
    assert(m.entry == 2);
    assert(m.storage.entries[2].key == 3 && m.storage.entries[2].captured == 1030);
    assert(m.storage.order[0] == 0 && m.storage.order[1] == 2 && m.storage.order[2] == 1);
    assert(m.library_item == 1 && FM_Playback_library_item_for(&m, m.entry) == 1);
    assert(m.storage.items[1].entry == 2);
}

static void check_changes_flags(void)
{
    static struct FM_PlaybackEntry records[3];
    struct change_engine backend;
    provisional_run(&backend, records, 3);
    provisional_records(records, 3, 2000);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    m.storage.entries[0].flags |= FM_PB_PICK | FM_PB_PICK_HELD | FM_PB_KEY;
    m.storage.entries[1].flags |= FM_PB_REJECT | FM_PB_PROTECTED;
    struct FM_PlaybackEntry changes[2];
    changes[0] = finished(&records[0], records[0].captured);
    changes[0].flags |= FM_PB_PROTECTED;
    changes[1] = finished(&records[1], records[1].captured);
    queue_changes(&backend, changes, 0, 2);
    assert(FM_Playback_tick(&m));
    uint8_t held = m.storage.entries[0].flags;
    assert((held & FM_PB_PICK) && (held & FM_PB_PICK_HELD) && (held & FM_PB_KEY));
    assert((held & FM_PB_PROTECTED) && !(held & FM_PB_PROVISIONAL));
    assert(m.picks == 1);
    uint8_t rejected = m.storage.entries[1].flags;
    assert((rejected & FM_PB_REJECT) && !(rejected & FM_PB_PROTECTED));
    assert(!(rejected & FM_PB_PROVISIONAL));
    assert(m.rejects == 1);
}

static void check_changes_skip(void)
{
    static struct FM_PlaybackEntry records[3];
    struct change_engine backend;
    provisional_run(&backend, records, 3);
    provisional_records(records, 3, 3000);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    uint32_t revision = m.revision;
    struct FM_PlaybackEntry unknown = finished(&records[0], records[0].captured);
    unknown.key = 999;
    queue_changes(&backend, &unknown, 0, 1);
    assert(!FM_Playback_tick(&m) && m.revision == revision);
    m.storage.entries[1].flags |= FM_PB_ERASED;
    struct FM_PlaybackEntry erased = finished(&records[1], records[1].captured);
    queue_changes(&backend, &erased, 0, 1);
    assert(!FM_Playback_tick(&m) && m.revision == revision);
    assert(m.storage.entries[1].flags & FM_PB_PROVISIONAL);
    struct FM_PlaybackEntry change = finished(&records[0], records[0].captured);
    queue_changes(&backend, &change, 0, 1);
    assert(FM_Playback_tick(&m) && m.revision == revision + 1);
}

static void check_changes_batches(void)
{
    static struct FM_PlaybackEntry records[64], changes[64];
    struct change_engine backend;
    provisional_run(&backend, records, 64);
    provisional_records(records, 64, 4000);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    for (unsigned i = 0; i < 64; ++i) changes[i] = finished(&records[i], records[i].captured);
    backend.chunk = 8;
    queue_changes(&backend, changes, 0, 8);
    uint32_t revision = m.revision;
    assert(FM_Playback_tick(&m));
    assert(m.revision == revision + 1);
    assert(backend.change_at == 8);

    queue_changes(&backend, changes, 0, 64);
    revision = m.revision;
    assert(FM_Playback_tick(&m));
    assert(m.revision == revision + 1);
    assert(backend.change_at == 64);
    assert(!(m.storage.entries[0].flags & FM_PB_PROVISIONAL));
    assert(!(m.storage.entries[63].flags & FM_PB_PROVISIONAL));
}

static void check_changes_job(void)
{
    static struct FM_PlaybackEntry records[3];
    struct change_engine backend;
    provisional_run(&backend, records, 3);
    provisional_records(records, 3, 5000);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    m.storage.entries[0].rating = 3;
    m.storage.entries[0].flags |= FM_PB_PROTECTED;
    m.action_entry = 0;
    m.action_group = FM_PB_NONE;
    assert(FM_Playback_action(&m, FM_PB_ROW_RATE, 0, 0));
    assert(!FM_Playback_tick(&m) && m.job_id && m.pending.key == 1);
    assert(m.pending.value == 4);
    struct FM_PlaybackEntry changes[2];
    changes[0] = finished(&records[0], records[0].captured);
    changes[0].rating = 0;
    changes[1] = finished(&records[1], records[1].captured);
    queue_changes(&backend, changes, 0, 2);
    assert(FM_Playback_tick(&m));
    assert(m.storage.entries[0].rating == 3);
    assert(m.storage.entries[0].flags & FM_PB_PROTECTED);
    assert(m.storage.entries[1].rating == 3);
    for (unsigned i = 0; i < 4 && m.job_active; ++i) FM_Playback_tick(&m);
    assert(!m.job_active && m.storage.entries[0].rating == 4);
}

/* A confirmed job keeps its targets while a change batch regroups the
 * catalogue. Groups are rebuilt on every batch, so a group index saved at
 * confirm time can name another group afterwards. */
static void check_job_targets_group(void)
{
    static struct FM_PlaybackEntry records[4], changes[4];
    struct change_engine backend;
    provisional_run(&backend, records, 4);
    provisional_records(records, 4, 9000);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    for (unsigned i = 0; i < 4; ++i) changes[i] = finished(&records[i], records[i].captured);
    changes[0].group_kind = changes[1].group_kind = FM_PB_BURST;
    changes[0].group_tag = changes[1].group_tag = 0x31;
    changes[1].group_index = 1;
    queue_changes(&backend, changes, 0, 4);
    assert(FM_Playback_tick(&m));
    assert(m.groups == 1 && m.storage.group_of[0] == 0 && m.storage.group_of[1] == 0);
    m.view = FM_PB_ACTIONS;
    m.actions_back = FM_PB_LIBRARY;
    m.action_entry = 0;
    m.action_group = 0;
    assert(FM_Playback_action(&m, FM_PB_ROW_RATE, 0, 0));
    assert(m.job_total == 2 && m.job_done == 0);
    backend.key_count = 0;
    assert(!FM_Playback_tick(&m) && m.job_id && backend.key_count == 1 && backend.keys[0] == 1);

    /* An older group arrives and takes the index the job saved. */
    changes[2].captured = 8000;
    changes[3].captured = 8060;
    changes[2].group_kind = changes[3].group_kind = FM_PB_BURST;
    changes[2].group_tag = changes[3].group_tag = 0x32;
    changes[3].group_index = 1;
    queue_changes(&backend, changes, 2, 4);
    drain(&m);
    assert(m.groups == 2 && m.storage.group_of[2] == 0 && m.storage.group_of[0] == 1);
    assert(backend.key_count == 2 && backend.keys[0] == 1 && backend.keys[1] == 2);
    assert(m.job_done == 2 && m.job_total == 2);
    assert(m.storage.entries[0].rating == 4 && m.storage.entries[1].rating == 4);
    assert(m.storage.entries[2].rating == 3 && m.storage.entries[3].rating == 3);
}

/* A target erased before its turn is skipped and leaves the total, so the
 * reported "done of total" stays truthful. A change batch cannot erase an
 * entry (apply_change keeps its flags), so this sets the flag the way an
 * erase job would and rebuilds as a batch does. */
static void check_job_targets_skip(void)
{
    static struct FM_PlaybackEntry records[4], changes[4];
    struct change_engine backend;
    provisional_run(&backend, records, 4);
    provisional_records(records, 4, 20000);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    for (unsigned i = 0; i < 4; ++i) changes[i] = finished(&records[i], records[i].captured);
    for (unsigned i = 0; i < 3; ++i) {
        changes[i].group_kind = FM_PB_BURST;
        changes[i].group_tag = 0x41;
        changes[i].group_index = (uint16_t)i;
    }
    queue_changes(&backend, changes, 0, 4);
    assert(FM_Playback_tick(&m));
    assert(m.groups == 1 && m.storage.groups[0].count == 3);
    m.view = FM_PB_ACTIONS;
    m.actions_back = FM_PB_LIBRARY;
    m.action_entry = 0;
    m.action_group = 0;
    assert(FM_Playback_action(&m, FM_PB_ROW_RATE, 0, 0));
    assert(m.job_total == 3);
    backend.key_count = 0;
    assert(!FM_Playback_tick(&m) && m.job_id && backend.key_count == 1 && backend.keys[0] == 1);

    m.storage.entries[1].flags |= FM_PB_ERASED;
    FM_Playback_rebuild(&m);
    drain(&m);
    assert(backend.key_count == 2 && backend.keys[0] == 1 && backend.keys[1] == 3);
    assert(m.job_done == 2 && m.job_total == 2);
}

/* The star strip: AF-L held, the dial, one job at the end. Entries 0..2 are a
 * group, 3 is alone. */
static void check_rating_strip(void)
{
    static struct FM_PlaybackEntry records[4], changes[4];
    struct change_engine backend;
    provisional_run(&backend, records, 4);
    provisional_records(records, 4, 20000);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    for (unsigned i = 0; i < 4; ++i) changes[i] = finished(&records[i], records[i].captured);
    for (unsigned i = 0; i < 3; ++i) {
        changes[i].group_kind = FM_PB_BURST;
        changes[i].group_tag = 0x41;
        changes[i].group_index = (uint16_t)i;
    }
    queue_changes(&backend, changes, 0, 4);
    assert(FM_Playback_tick(&m));
    assert(m.groups == 1 && m.storage.groups[0].count == 3);
    m.view = FM_PB_SINGLE;
    m.group = FM_PB_NONE;
    m.entry = 3;
    for (unsigned i = 0; i < 4; ++i) m.storage.entries[i].rating = 0;
    /* Held and turned: the release saves once, and the photo stays. */
    assert(FM_Playback_key(&m, FM_PB_AFL_HELD) && m.rating.state == FM_PB_RATING_HELD);
    assert(!m.rating.group && FM_Playback_ratingCount(&m) == 1 && !m.rating.value);
    for (unsigned i = 0; i < 7; ++i) assert(FM_Playback_key(&m, FM_PB_FRONT_RIGHT));
    assert(m.rating.value == 5 && m.entry == 3 && !m.job_active);   /* no wrap */
    assert(FM_Playback_key(&m, FM_PB_FRONT_LEFT) && m.rating.value == 4);
    assert(FM_Playback_key(&m, FM_PB_AFL_UP) && !m.rating.state && m.job_active);
    assert(m.job_total == 1);
    drain(&m);
    assert(m.storage.entries[3].rating == 4 && !(m.storage.entries[3].flags & FM_PB_PICK));
    /* Released unchanged: it waits; BACK cancels, also the view's own BACK. */
    const uint8_t info = m.info;
    assert(FM_Playback_key(&m, FM_PB_AFL_HELD) && m.rating.value == 4);
    assert(FM_Playback_key(&m, FM_PB_AFL_UP) && m.rating.state == FM_PB_RATING_OPEN);
    assert(FM_Playback_key(&m, FM_PB_LEFT) && m.rating.value == 3);
    assert(FM_Playback_key(&m, FM_PB_BACK) && !m.rating.state && !m.job_active);
    assert(m.storage.entries[3].rating == 4 && m.info == info && m.view == FM_PB_SINGLE);
    /* OK saves down to no stars; keys of the view do nothing meanwhile. */
    assert(FM_Playback_key(&m, FM_PB_AFL_HELD) && FM_Playback_key(&m, FM_PB_AFL_UP));
    for (unsigned i = 0; i < 6; ++i) assert(FM_Playback_key(&m, FM_PB_FRONT_LEFT));
    assert(FM_Playback_key(&m, FM_PB_AFL) && FM_Playback_key(&m, FM_PB_Q) && FM_Playback_key(&m, FM_PB_DELETE));
    assert(m.rating.state && !m.rating.value && !m.storage.entries[3].flags);
    assert(FM_Playback_key(&m, FM_PB_OK) && m.job_active);
    drain(&m);
    assert(!m.storage.entries[3].rating);
    /* OK on the value it had: nothing is written. BACK in the hold: its
     * release is nothing. */
    assert(FM_Playback_key(&m, FM_PB_AFL_HELD) && FM_Playback_key(&m, FM_PB_OK));
    assert(!m.rating.state && !m.job_active);
    assert(FM_Playback_key(&m, FM_PB_AFL_UP) && !m.rating.state && !m.storage.entries[3].flags);
    /* Turned against the end, or there and back: the strip closes with the
     * key and writes nothing. */
    assert(FM_Playback_key(&m, FM_PB_AFL_HELD) && FM_Playback_key(&m, FM_PB_FRONT_LEFT));
    assert(FM_Playback_key(&m, FM_PB_AFL_UP) && !m.rating.state && !m.job_active);
    assert(FM_Playback_key(&m, FM_PB_AFL_HELD) && FM_Playback_key(&m, FM_PB_FRONT_RIGHT));
    assert(FM_Playback_key(&m, FM_PB_FRONT_LEFT) && FM_Playback_key(&m, FM_PB_AFL_UP));
    assert(!m.rating.state && !m.job_active && !m.storage.entries[3].rating);
    /* The zoom rates its own frame, without the group, and stays zoomed. */
    m.view = FM_PB_ZOOM_VIEW;
    assert(FM_Playback_key(&m, FM_PB_AFL_HELD) && m.rating.state == FM_PB_RATING_HELD);
    assert(!m.rating.group && m.rating.entry == 3);
    assert(FM_Playback_key(&m, FM_PB_FRONT_RIGHT) && FM_Playback_key(&m, FM_PB_FRONT_RIGHT));
    assert(FM_Playback_key(&m, FM_PB_AFL_UP) && !m.rating.state && m.job_active);
    drain(&m);
    assert(m.storage.entries[3].rating == 2 && m.view == FM_PB_ZOOM_VIEW);
    m.storage.entries[3].rating = 0;
    m.view = FM_PB_SINGLE;
    /* A closed group: every frame that is not a reject. */
    m.storage.entries[1].flags |= FM_PB_REJECT;
    FM_Playback_rebuild(&m);
    m.entry = m.storage.groups[0].cover;
    m.group = FM_PB_NONE;
    assert(FM_Playback_key(&m, FM_PB_AFL_HELD) && m.rating.group);
    assert(FM_Playback_ratingCount(&m) == 2);
    assert(FM_Playback_ratingSet(&m, 2) && !FM_Playback_ratingSet(&m, 6));
    assert(FM_Playback_key(&m, FM_PB_AFL_UP) && m.job_total == 2);
    drain(&m);
    assert(m.storage.entries[0].rating == 2 && !m.storage.entries[1].rating &&
           m.storage.entries[2].rating == 2 && !m.storage.entries[3].rating);
    /* Opened, the group's frame is rated alone; so is one in its grid. */
    m.group = 0;
    m.entry = 2;
    assert(FM_Playback_key(&m, FM_PB_AFL_HELD) && !m.rating.group && m.rating.entry == 2);
    assert(FM_Playback_key(&m, FM_PB_BACK));
    m.view = FM_PB_STACK;
    m.stack_group = 0;
    m.stack_frame = 0;
    assert(FM_Playback_key(&m, FM_PB_AFL_HELD) && !m.rating.group && m.rating.entry == 0);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_STACK);
    /* The photo goes while the strip is up: the strip goes too. */
    assert(FM_Playback_key(&m, FM_PB_AFL_HELD));
    m.storage.entries[0].flags |= FM_PB_ERASED;
    FM_Playback_rebuild(&m);
    assert(!m.rating.state);
    /* The zoom view has the strip too (owner, 2026-12-18): a long press
     * rates the zoomed frame and picks nothing; BACK leaves it zoomed. */
    m.view = FM_PB_ZOOM_VIEW;
    m.zoom = 2;
    m.group = FM_PB_NONE;
    m.entry = 3;
    assert(FM_Playback_key(&m, FM_PB_AFL_HELD) && m.rating.state == FM_PB_RATING_HELD);
    assert(FM_Playback_key(&m, FM_PB_AFL_UP) && m.rating.state == FM_PB_RATING_OPEN);
    assert(!(m.storage.entries[3].flags & FM_PB_PICK));
    assert(FM_Playback_key(&m, FM_PB_BACK) && !m.rating.state && m.view == FM_PB_ZOOM_VIEW && m.zoom == 2);
    puts("star strip: hold, turn, release saves once; a closed group as a whole; also in the zoom");
}

/* A regrouped catalogue leaves a JOB_REJECTS job's targets alone. */
static void check_job_targets_rejects(void)
{
    static struct FM_PlaybackEntry records[5], changes[5];
    struct change_engine backend;
    provisional_run(&backend, records, 5);
    provisional_records(records, 5, 30000);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    for (unsigned i = 0; i < 5; ++i) changes[i] = finished(&records[i], records[i].captured);
    queue_changes(&backend, changes, 0, 5);
    assert(FM_Playback_tick(&m));
    m.storage.entries[0].flags |= FM_PB_REJECT;
    m.storage.entries[2].flags |= FM_PB_REJECT;
    FM_Playback_rebuild(&m);
    assert(FM_Playback_reject_count(&m) == 2);
    m.view = FM_PB_PURGE;
    m.purge_back = FM_PB_LIBRARY;
    assert(FM_Playback_action(&m, FM_PB_ROW_ERASE_REJECTS, 0, 0));
    assert(m.job_total == 2);
    backend.key_count = 0;
    assert(!FM_Playback_tick(&m) && m.job_id && backend.key_count == 1 && backend.keys[0] == 1);

    changes[3].captured = 1000;
    changes[4].captured = 1060;
    changes[3].group_kind = changes[4].group_kind = FM_PB_BURST;
    changes[3].group_tag = changes[4].group_tag = 0x51;
    changes[4].group_index = 1;
    queue_changes(&backend, changes, 3, 5);
    drain(&m);
    assert(m.groups == 1 && m.storage.group_of[3] == 0);
    assert(backend.key_count == 2 && backend.keys[0] == 1 && backend.keys[1] == 3);
    assert(m.job_done == 2 && m.job_total == 2);
    assert((m.storage.entries[0].flags & FM_PB_ERASED) &&
           (m.storage.entries[2].flags & FM_PB_ERASED));
    assert(!(m.storage.entries[1].flags & FM_PB_ERASED) &&
           !(m.storage.entries[3].flags & FM_PB_ERASED));
}

/* A reject opened from the rejects view steps through the rejects alone and
 * goes back to them; LEFT leaves both erase dialogs; protecting a reject takes
 * its mark off, so no frame is both. */
static void check_review_rejects(void)
{
    static struct FM_PlaybackEntry records[5], changes[5];
    struct change_engine backend;
    provisional_run(&backend, records, 5);
    provisional_records(records, 5, 30000);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    engine.capabilities |= FM_PB_CAN_PROTECT;
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    for (unsigned i = 0; i < 5; ++i) changes[i] = finished(&records[i], records[i].captured);
    queue_changes(&backend, changes, 0, 5);
    assert(FM_Playback_tick(&m));
    m.view = FM_PB_SINGLE;
    static const uint16_t marked[] = {0, 2, 3};
    for (unsigned i = 0; i < 3; ++i) {
        m.entry = marked[i];
        assert(FM_Playback_key(&m, FM_PB_DELETE) && !m.notice);
    }
    assert(FM_Playback_reject_count(&m) == 3);

    assert(FM_Playback_key(&m, FM_PB_DELETE_HELD) && m.view == FM_PB_ERASE_VIEW);
    assert(FM_Playback_key(&m, FM_PB_LEFT) && m.view == FM_PB_SINGLE);
    assert(FM_Playback_action(&m, FM_PB_ROW_PURGE, 0, 0) && m.view == FM_PB_PURGE);
    assert(FM_Playback_key(&m, FM_PB_LEFT) && m.view == FM_PB_SINGLE);

    assert(FM_Playback_action(&m, FM_PB_ROW_PURGE, 0, 0));
    assert(FM_Playback_action(&m, FM_PB_ROW_REJECT, 0, 0) && m.view == FM_PB_REJECTS);
    assert(FM_Playback_key(&m, FM_PB_OK) && m.view == FM_PB_SINGLE && m.reviewing);
    const uint16_t first = m.entry;
    for (unsigned i = 0; i < 3; ++i) {
        const uint16_t next = FM_Playback_neighbour(&m, 1);
        assert(m.storage.entries[m.entry].flags & FM_PB_REJECT);
        assert(FM_Playback_key(&m, FM_PB_RIGHT) && m.entry == next);
        assert(m.entry == FM_Playback_reject_entry(&m, m.reject_item));
    }
    assert(m.entry == first);
    assert(FM_Playback_key(&m, FM_PB_LEFT) && m.entry != first);
    assert(FM_Playback_key(&m, FM_PB_RIGHT) && m.entry == first);
    /* Unmarked, it stays on screen; the next key goes to a reject. */
    assert(FM_Playback_key(&m, FM_PB_DELETE) && m.entry == first && FM_Playback_reject_count(&m) == 2);
    assert(FM_Playback_key(&m, FM_PB_RIGHT) && m.entry != first);
    assert(m.storage.entries[m.entry].flags & FM_PB_REJECT);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_REJECTS && !m.reviewing);
    assert(FM_Playback_reject_entry(&m, m.reject_item) == m.entry);
    /* PLAY goes to the whole card again. */
    assert(FM_Playback_key(&m, FM_PB_OK) && m.reviewing);
    assert(FM_Playback_key(&m, FM_PB_PLAY) && !m.reviewing);

    /* So does the library that the frame's menu opens. */
    assert(FM_Playback_action(&m, FM_PB_ROW_PURGE, 0, 0));
    assert(FM_Playback_action(&m, FM_PB_ROW_REJECT, 0, 0) && m.view == FM_PB_REJECTS);
    assert(FM_Playback_key(&m, FM_PB_OK) && m.reviewing);
    assert(FM_Playback_key(&m, FM_PB_OK) && m.view == FM_PB_QUICK);
    assert(FM_Playback_action(&m, FM_PB_ROW_SETTINGS, 0, 0) && m.view == FM_PB_LIBRARY);
    FM_Playback_library_tab(&m, FM_PB_LIBRARY_ALL);
    m.library_item = FM_Playback_library_item_for(&m, 1);
    assert(FM_Playback_key(&m, FM_PB_OK) && m.view == FM_PB_SINGLE && m.entry == 1);
    for (unsigned i = 0, met = 0; i < 5; ++i) {
        met |= 1u << m.entry;
        assert(FM_Playback_key(&m, FM_PB_RIGHT));
        assert(i < 4 || (met == 0x1f && m.entry == 1));
    }
    assert(FM_Playback_key(&m, FM_PB_REAR_OUT) && m.view == FM_PB_LIBRARY);
    m.view = FM_PB_SINGLE;

    /* Protected, here or by the camera's own menu, a frame is no reject. */
    m.entry = FM_Playback_reject_entry(&m, 0);
    const uint16_t kept = m.entry;
    assert(FM_Playback_key(&m, FM_PB_OK) && m.view == FM_PB_QUICK);
    assert(FM_Playback_action(&m, FM_PB_ROW_PROTECT, 0, 0));
    drain(&m);
    assert(m.storage.entries[kept].flags & FM_PB_PROTECTED);
    assert(!(m.storage.entries[kept].flags & FM_PB_REJECT) && FM_Playback_reject_count(&m) == 1);
    /* The saved mark goes too, once. */
    struct remembered saved = {0};
    const struct FM_PlaybackMarkHooks hooks = {.context = &saved, .remember = remember_probe};
    m.mark_hooks = &hooks;
    const uint16_t stock = FM_Playback_reject_entry(&m, 0);
    m.storage.entries[stock].flags |= FM_PB_PROTECTED;
    FM_Playback_rebuild(&m);
    FM_Playback_rebuild(&m);
    assert(saved.calls == 1 && saved.key == m.storage.entries[stock].key);
    assert((saved.flags & (FM_PB_REJECT | FM_PB_PROTECTED)) == FM_PB_PROTECTED);
    m.mark_hooks = 0;
    for (unsigned i = 0; i < 5; ++i) assert(!(m.storage.entries[i].flags & FM_PB_REJECT));
    assert(!FM_Playback_reject_count(&m));
    /* A protected frame takes no reject mark. */
    m.view = FM_PB_SINGLE;
    assert(FM_Playback_key(&m, FM_PB_DELETE) && m.notice == FM_PB_NOTICE_PROTECTED);
    assert(!FM_Playback_reject_count(&m));
    puts("rejects: reviewed among themselves, LEFT cancels, never protected as well");
}

/* A replaced JPEG goes without a view, a question or a notice, and never with its RAW. */
static void check_erase_replaced(void)
{
    static struct FM_PlaybackEntry records[4], changes[4];
    struct change_engine backend;
    provisional_run(&backend, records, 4);
    provisional_records(records, 4, 30000);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    for (unsigned i = 0; i < 4; ++i) changes[i] = finished(&records[i], records[i].captured);
    queue_changes(&backend, changes, 0, 4);
    drain(&m);
    m.storage.entries[0].kind = FM_PB_RAW;
    m.storage.entries[1].kind = FM_PB_JPEG_RAW;
    m.storage.entries[2].kind = m.storage.entries[3].kind = FM_PB_JPEG;
    m.storage.entries[3].flags |= FM_PB_PROTECTED;
    m.view = FM_PB_SINGLE;
    m.entry = 2;
    m.group = FM_PB_NONE;
    assert(!FM_Playback_eraseReplaced(&m, 0) && !FM_Playback_eraseReplaced(&m, 1) &&
           !FM_Playback_eraseReplaced(&m, 3) && !FM_Playback_eraseReplaced(&m, 9));
    backend.key_count = 0;
    assert(FM_Playback_eraseReplaced(&m, 2) && m.job_active);
    assert(!FM_Playback_eraseReplaced(&m, 2));   /* one at a time */
    drain(&m);
    assert(backend.key_count == 1 && backend.keys[0] == records[2].key);
    assert(backend.last.kind == FM_PB_ERASE && backend.last.value == FM_PB_ERASE_FRAME);
    assert(!m.job_active && m.view == FM_PB_SINGLE && m.notice == FM_PB_NOTICE_NONE);
    assert(m.storage.entries[2].flags & FM_PB_ERASED);
    for (unsigned i = 0; i < 4; ++i)
        if (i != 2) assert(!(m.storage.entries[i].flags & FM_PB_ERASED));
    assert(m.entry != 2);
}

static void check_changes_want(void)
{
    static struct FM_PlaybackEntry records[3];
    struct change_engine backend;
    provisional_run(&backend, records, 3);
    provisional_records(records, 3, 6000);
    records[0].flags = 0;
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    assert(m.entry == 2);
    FM_Playback_tick(&m);
    assert(backend.want_calls == 1 && backend.want_key[0] == 3);
    assert(!FM_Playback_tick(&m) && backend.want_calls == 1);
    assert(FM_Playback_key(&m, FM_PB_LEFT) && m.entry == 1);
    FM_Playback_tick(&m);
    assert(backend.want_calls == 2 && backend.want_key[1] == 2);
    assert(FM_Playback_key(&m, FM_PB_LEFT) && m.entry == 0);
    assert(!FM_Playback_tick(&m) && backend.want_calls == 2);
}

static void check_changes_absent(void)
{
    static struct FM_PlaybackEntry records[3];
    struct change_engine backend;
    provisional_run(&backend, records, 3);
    provisional_records(records, 3, 7000);
    struct FM_PlaybackEngine engine = change_engine_of(&backend);
    engine.catalog_changes = 0;
    engine.catalog_want = 0;
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, change_storage()));
    uint32_t revision = m.revision;
    assert(!FM_Playback_tick(&m) && m.revision == revision && backend.want_calls == 0);
}

/* A host with stock's RAW CONVERSION and CROP: Q and the frame menu's EDIT
 * and CROP rows leave a request for the host, and nothing else changes.
 * Entry 8 is the RAW+JPEG frame (key 9), entry 0 a JPEG-only frame. */
static void check_handoff(struct FM_PlaybackModel *m)
{
    uint16_t entry = FM_PB_NONE;
    uint8_t kind = FM_PB_HANDOFF_NONE;
    assert(m->count == 10 && m->entry == 9 && m->view == FM_PB_SINGLE);
    assert(!FM_Playback_takeHandoff(m, &entry, &kind));
    assert(FM_Playback_can(m, FM_PB_CAN_HANDOFF_RAW) && FM_Playback_can(m, FM_PB_CAN_HANDOFF_CROP));
    /* Q on the RAW+JPEG frame names it for stock's RAW CONVERSION. */
    m->entry = 8;
    assert(FM_Playback_key(m, FM_PB_Q));
    assert(m->view == FM_PB_SINGLE && m->handoff_kind == FM_PB_HANDOFF_RAW);
    assert(FM_Playback_takeHandoff(m, &entry, &kind));
    assert(entry == 8 && kind == FM_PB_HANDOFF_RAW);
    assert(!FM_Playback_takeHandoff(m, &entry, &kind));
    /* Q on a JPEG-only frame asks for nothing, as the stock screen has
     * nothing to work on, and says so; it does not open the frame menu either. */
    m->entry = 0;
    m->notice = FM_PB_NOTICE_NONE;
    assert(FM_Playback_key(m, FM_PB_Q));
    assert(m->view == FM_PB_SINGLE && m->handoff_kind == FM_PB_HANDOFF_NONE);
    assert(m->notice == FM_PB_NOTICE_NO_RAW);
    m->notice = FM_PB_NOTICE_NONE;
    /* In the library Q is the RAW key on a frame cell and on a group cover. */
    m->view = FM_PB_LIBRARY;
    m->library_tab = FM_PB_LIBRARY_ALL;
    m->library_item = FM_Playback_library_item_for(m, 8);
    assert(FM_Playback_key(m, FM_PB_Q) && m->handoff_kind == FM_PB_HANDOFF_RAW);
    assert(FM_Playback_takeHandoff(m, &entry, &kind) && entry == 8);
    m->library_item = 0;
    assert(FM_Playback_key(m, FM_PB_Q) && m->view == FM_PB_LIBRARY);
    assert(m->handoff_kind != FM_PB_HANDOFF_NONE || m->notice == FM_PB_NOTICE_NO_RAW);
    (void)FM_Playback_takeHandoff(m, &entry, &kind);
    m->notice = FM_PB_NOTICE_NONE;
    /* Zoom view hands the frame it shows to stock. */
    m->entry = 8;
    m->view = FM_PB_ZOOM_VIEW;
    assert(FM_Playback_key(m, FM_PB_Q) && m->handoff_kind == FM_PB_HANDOFF_RAW);
    assert(FM_Playback_takeHandoff(m, &entry, &kind) && entry == 8);
    m->view = FM_PB_SINGLE;
    /* The frame menu's EDIT and CROP rows. */
    m->action_entry = 8;
    m->action_group = FM_PB_NONE;
    m->view = FM_PB_QUICK;
    assert(FM_Playback_action(m, FM_PB_ROW_HANDOFF_RAW, 0, 0));
    assert(FM_Playback_takeHandoff(m, &entry, &kind) && entry == 8 && kind == FM_PB_HANDOFF_RAW);
    assert(FM_Playback_action(m, FM_PB_ROW_HANDOFF_CROP, 0, 0));
    assert(FM_Playback_takeHandoff(m, &entry, &kind) && entry == 8 && kind == FM_PB_HANDOFF_CROP);
    m->action_entry = 0;
    assert(!FM_Playback_action(m, FM_PB_ROW_HANDOFF_RAW, 0, 0));
    assert(m->handoff_kind == FM_PB_HANDOFF_NONE);
    assert(FM_Playback_action(m, FM_PB_ROW_HANDOFF_CROP, 0, 0));
    assert(FM_Playback_takeHandoff(m, &entry, &kind) && entry == 0 && kind == FM_PB_HANDOFF_CROP);
    /* Stock's CROP does nothing on a RAW-only frame: no request. */
    {
        const uint8_t saved = m->storage.entries[0].kind;
        m->storage.entries[0].kind = FM_PB_RAW;
        assert(!FM_Playback_action(m, FM_PB_ROW_HANDOFF_CROP, 0, 0));
        assert(m->handoff_kind == FM_PB_HANDOFF_NONE);
        m->storage.entries[0].kind = saved;
    }
    /* RESIZE and the camera's own menu need their capabilities. RESIZE follows CROP's rule;
     * the menu takes any frame. */
    {
        const uint8_t saved = m->storage.entries[0].kind;
        const struct FM_PlaybackEngine *const without = m->engine;
        struct FM_PlaybackEngine with = *without;
        with.capabilities |= FM_PB_CAN_HANDOFF_RESIZE | FM_PB_CAN_HANDOFF_MENU;
        assert(!FM_Playback_can(m, FM_PB_CAN_HANDOFF_RESIZE) && !FM_Playback_can(m, FM_PB_CAN_HANDOFF_MENU));
        assert(!FM_Playback_action(m, FM_PB_ROW_HANDOFF_RESIZE, 0, 0));
        assert(!FM_Playback_action(m, FM_PB_ROW_HANDOFF_MENU, 0, 0));
        m->engine = &with;
        assert(FM_Playback_action(m, FM_PB_ROW_HANDOFF_RESIZE, 0, 0));
        assert(FM_Playback_takeHandoff(m, &entry, &kind) && entry == 0 && kind == FM_PB_HANDOFF_RESIZE);
        assert(FM_Playback_action(m, FM_PB_ROW_HANDOFF_MENU, 0, 0));
        assert(FM_Playback_takeHandoff(m, &entry, &kind) && entry == 0 && kind == FM_PB_HANDOFF_MENU);
        m->storage.entries[0].kind = FM_PB_RAW;
        assert(!FM_Playback_action(m, FM_PB_ROW_HANDOFF_RESIZE, 0, 0));
        assert(FM_Playback_action(m, FM_PB_ROW_HANDOFF_MENU, 0, 0));
        assert(FM_Playback_takeHandoff(m, &entry, &kind) && kind == FM_PB_HANDOFF_MENU);
        m->storage.entries[0].kind = saved;
        m->engine = without;
    }
    /* Q in a menu opens RAW CONVERSION, as on the photo. */
    m->quick_back = FM_PB_SINGLE;
    m->view = FM_PB_QUICK;
    m->action_entry = 8;
    assert(FM_Playback_key(m, FM_PB_Q));
    assert(FM_Playback_takeHandoff(m, &entry, &kind) && kind == FM_PB_HANDOFF_RAW);
    /* The host comes back to the frame's menu, and BACK leaves it for the view below. */
    m->entry = 8;
    m->view = FM_PB_SINGLE;
    FM_Playback_openMenu(m);
    assert(m->view == FM_PB_QUICK && m->quick_back == FM_PB_SINGLE && m->action_entry == 8);
    assert(FM_Playback_key(m, FM_PB_BACK) && m->view == FM_PB_SINGLE);
    m->view = FM_PB_ZOOM_VIEW;
    FM_Playback_openMenu(m);
    assert(m->view == FM_PB_ZOOM_VIEW);
    /* A frame that leaves the catalogue takes its pending request with it. */
    m->entry = 8;
    m->view = FM_PB_SINGLE;
    assert(FM_Playback_key(m, FM_PB_Q) && m->handoff_kind == FM_PB_HANDOFF_RAW);
    m->storage.entries[8].flags |= FM_PB_ERASED;
    FM_Playback_rebuild(m);
    FM_Playback_revalidate(m);
    assert(m->handoff_kind == FM_PB_HANDOFF_NONE && !FM_Playback_takeHandoff(m, &entry, &kind));
}

/* UP plays a clip, pauses and resumes it, DOWN and BACK stop it; nothing else
 * acts until the host reports its end. */
static void check_movie(struct FM_PlaybackModel *m)
{
    uint16_t entry;
    uint8_t kind;
    m->entry = 9;
    m->view = FM_PB_SINGLE;
    const uint8_t saved = m->storage.entries[9].kind;
    const unsigned flags = m->storage.entries[9].flags;
    assert(!FM_Playback_canPlay(m));
    m->storage.entries[9].kind = FM_PB_MOVIE;
    m->histogram = 1;
    m->info = 1;
    assert(FM_Playback_canPlay(m));
    assert(FM_Playback_key(m, FM_PB_UP) && m->movie.state == FM_PB_MOVIE_OPENING);
    assert(!m->histogram && !m->info && m->view == FM_PB_SINGLE);
    assert(FM_Playback_takeHandoff(m, &entry, &kind) && entry == 9 && kind == FM_PB_HANDOFF_MOVIE);
    /* Not playing yet: only a stop is kept. */
    assert(!FM_Playback_key(m, FM_PB_UP) && FM_Playback_takeMovieCommand(m) == FM_PB_MOVIE_NO_COMMAND);
    assert(FM_Playback_movieReport(m, FM_PB_MOVIE_PLAYING, 0, 66000));
    assert(!FM_Playback_movieReport(m, FM_PB_MOVIE_PLAYING, 900, 66000));
    assert(FM_Playback_movieReport(m, FM_PB_MOVIE_PLAYING, 1000, 66000) && m->movie.at_ms == 1000);
    assert(FM_Playback_key(m, FM_PB_UP) && FM_Playback_takeMovieCommand(m) == FM_PB_MOVIE_TOGGLE);
    assert(FM_Playback_takeMovieCommand(m) == FM_PB_MOVIE_NO_COMMAND);
    static const uint8_t idle[] = {FM_PB_LEFT, FM_PB_RIGHT, FM_PB_REAR_OUT, FM_PB_REAR_IN, FM_PB_REAR_PUSH,
        FM_PB_FRONT_LEFT, FM_PB_FRONT_RIGHT, FM_PB_Q, FM_PB_AFL, FM_PB_AEL, FM_PB_AEL_HELD,
        FM_PB_DELETE, FM_PB_DELETE_HELD, FM_PB_FN};
    for (unsigned i = 0; i < sizeof(idle); ++i)
        assert(!FM_Playback_key(m, (enum FM_PlaybackKey)idle[i]));
    assert(m->entry == 9 && m->view == FM_PB_SINGLE && !m->handoff_kind &&
           m->storage.entries[9].flags == flags);
    /* While the clip winds UP still pauses it. */
    assert(FM_Playback_movieReport(m, FM_PB_MOVIE_REWIND, 1100, 66000));
    assert(FM_Playback_key(m, FM_PB_UP) && FM_Playback_takeMovieCommand(m) == FM_PB_MOVIE_TOGGLE);
    /* A stop is not undone by a later UP. */
    assert(FM_Playback_movieReport(m, FM_PB_MOVIE_PAUSED, 1200, 66000));
    assert(FM_Playback_key(m, FM_PB_DOWN) && !FM_Playback_key(m, FM_PB_UP));
    assert(FM_Playback_takeMovieCommand(m) == FM_PB_MOVIE_STOP);
    assert(FM_Playback_key(m, FM_PB_BACK) && m->movie.command == FM_PB_MOVIE_STOP);
    assert(FM_Playback_movieReport(m, FM_PB_MOVIE_OFF, 0, 0));
    assert(!m->movie.state && !m->movie.command && FM_Playback_key(m, FM_PB_LEFT) && m->entry == 8);
    m->storage.entries[9].kind = saved;
    m->entry = 9;
}

static void check_handoff_absent(struct FM_PlaybackModel *m)
{
    /* Without the capabilities nothing changes: Q opens the frame menu and
     * the handoff rows refuse. */
    assert(!FM_Playback_can(m, FM_PB_CAN_HANDOFF_RAW) && !FM_Playback_can(m, FM_PB_CAN_HANDOFF_CROP));
    assert(m->entry == 9 && m->view == FM_PB_SINGLE);
    assert(FM_Playback_key(m, FM_PB_Q) && m->view == FM_PB_QUICK);
    assert(m->handoff_kind == FM_PB_HANDOFF_NONE);
    assert(!FM_Playback_action(m, FM_PB_ROW_HANDOFF_RAW, 0, 0));
    assert(!FM_Playback_action(m, FM_PB_ROW_HANDOFF_CROP, 0, 0));
}

/* The page's touch entry points: a double tap's zoom at a picture point, and
 * the zoom and compare views' drags. */
static struct FM_PlaybackEntry drag_entries[4];
static int drag_entry(void *context, uint32_t index, struct FM_PlaybackEntry *out)
{
    (void)context;
    *out = drag_entries[index];
    return 1;
}
static enum FM_PlaybackPoll drag_poll(void *context, uint32_t id,
    struct FM_PlaybackEntry *out, uint8_t capacity, uint8_t *written)
{
    assert(id == 1);
    return read_catalog(context, 4, drag_entry, out, capacity, written);
}

static void check_touch_entry_points(void)
{
    static struct FM_PlaybackGroup groups[4];
    static struct FM_PlaybackItem items[4];
    static struct FM_PlaybackIndex index[4];
    static struct FM_PlaybackRowIndex rows[8];
    static struct FM_PlaybackSession sessions[4];
    static uint16_t order[4], group_of[4], next[4], tags[8], frames[4];
    static uint16_t picks[4], rejects[4], live[4], targets[4];
    for (unsigned i = 0; i < 4; ++i)
        drag_entries[i] = (struct FM_PlaybackEntry){
            .key = i + 1, .file_number = 200 + i, .captured = 86400 + 100 * (i + 1),
            .kind = i == 3 ? FM_PB_MOVIE : FM_PB_JPEG, .width = 720, .height = 480,
        };
    const struct FM_PlaybackStorage storage = {
        .entries = drag_entries, .groups = groups, .items = items, .order = order,
        .group_of = group_of, .next = next, .capacity = 4, .index = index, .rows = rows,
        .sessions = sessions, .tags = tags, .frames = frames, .pick_order = picks,
        .reject_order = rejects, .live_order = live, .job_targets = targets,
    };
    const struct FM_PlaybackEngine engine = {
        .catalog_start = catalog_start, .catalog_poll = drag_poll,
        .catalog_cancel = catalog_cancel,
    };
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, storage));
    assert(m.count == 4 && m.items == 4 && m.groups == 0);
    uint16_t movie = FM_PB_NONE, jpeg = FM_PB_NONE;
    for (uint16_t i = 0; i < m.count; ++i) {
        if (drag_entries[i].kind == FM_PB_MOVIE) movie = i;
        else jpeg = i;
    }
    assert(movie != FM_PB_NONE && jpeg != FM_PB_NONE);

    /* A double tap's zoom: x2 about the point, clamped to the window's limit. */
    unsigned span = 65535u / 2, margin = span / 2, right = 65535u - span + margin;
    m.view = FM_PB_SINGLE;
    m.entry = movie;
    assert(!FM_Playback_zoomAt(&m, 2, 40000, 20000));
    assert(m.view == FM_PB_SINGLE && m.zoom == 0);
    m.entry = jpeg;
    assert(FM_Playback_zoomAt(&m, 2, 40000, 20000));
    assert(m.view == FM_PB_ZOOM_VIEW && m.zoom == 2);
    assert(m.pan.x == 40000 && m.pan.y == 20000);
    assert(FM_Playback_zoomAt(&m, 2, 0, 65535));
    assert(m.pan.x == margin && m.pan.y == right);

    /* The zoom view's drag: the window moves by the finger's share of it. */
    struct FM_PlaybackPan start = {.x = 32768, .y = 32768};
    assert(FM_Playback_drag(&m, start.x, start.y, -120, 0, 720, 480));
    assert(m.pan.x == start.x + (int)(120u * span / 720));
    assert(m.pan.y == start.y);
    m.pan = start;
    assert(FM_Playback_drag(&m, start.x, start.y, 0, -240, 720, 480));
    assert(m.pan.y == start.y + (int)(240u * span / 480));
    assert(m.pan.x == start.x);
    /* Far drags stop at the window's limits, and other views take none. */
    assert(FM_Playback_drag(&m, start.x, start.y, 5000, -5000, 720, 480));
    assert(m.pan.x == margin && m.pan.y == right);
    m.view = FM_PB_SINGLE;
    assert(!FM_Playback_drag(&m, start.x, start.y, 10, 10, 720, 480));
    assert(!FM_Playback_drag(&m, start.x, start.y, 10, 10, 0, 0));

    /* Compare: at fit a drag is refused; at x2 it moves the linked window. */
    m.view = FM_PB_SINGLE;
    m.entry = jpeg;
    assert(FM_Playback_key(&m, FM_PB_AEL) && m.view == FM_PB_COMPARE);
    assert(!FM_Playback_compareDrag(&m, start.x, start.y, -120, 0, 720, 480));
    assert(FM_Playback_key(&m, FM_PB_REAR_IN) && m.compare.zoom == 2);
    assert(FM_Playback_compareDrag(&m, start.x, start.y, -120, 0, 720, 480));
    assert(m.compare.pan[0].x == start.x + (int)(120u * span / 720));
    /* Unlinked, the active side's own pan moves. */
    assert(FM_Playback_key(&m, FM_PB_AEL) && !m.compare.linked);
    m.compare.pan[1] = start;
    assert(FM_Playback_compareDrag(&m, start.x, start.y, 0, 240, 720, 480));
    assert(m.compare.pan[m.compare.active].y == start.y - (int)(240u * span / 480));
    assert(m.compare.pan[0].x == start.x + (int)(120u * span / 720));
    puts("touch entry points: zoom at a point and the zoom and compare drags");
}

static void check_provisional_changes(void)
{
    check_changes_group();
    check_changes_order();
    check_changes_flags();
    check_changes_skip();
    check_changes_batches();
    check_changes_job();
    check_job_targets_group();
    check_job_targets_skip();
    check_rating_strip();
    check_job_targets_rejects();
    check_review_rejects();
    check_erase_replaced();
    check_changes_want();
    check_changes_absent();
    puts("provisional catalogue changes applied once per batch");
}

/* A frame's reject mark must not remove it from the single view's step order.
 * The page steps through the model's items (capture order), so one cycle meets
 * every frame exactly once, rejected or not. Capture times here are deliberately
 * out of directory order, which is what made a probe that compared directory
 * slots to the page's entry report a "skip". */
static struct FM_PlaybackEntry cycle_entries[5];
static int cycle_entry(void *context, uint32_t index, struct FM_PlaybackEntry *out)
{
    (void)context;
    *out = cycle_entries[index];
    return 1;
}
static enum FM_PlaybackPoll cycle_poll(void *context, uint32_t id,
    struct FM_PlaybackEntry *out, uint8_t capacity, uint8_t *written)
{
    assert(id == 1);
    return read_catalog(context, 5, cycle_entry, out, capacity, written);
}

static void check_reject_step_visits_every_frame(void)
{
    static struct FM_PlaybackGroup groups[5];
    static struct FM_PlaybackItem items[5];
    static struct FM_PlaybackIndex index[5];
    static struct FM_PlaybackRowIndex rows[10];
    static struct FM_PlaybackSession sessions[5];
    static uint16_t order[5], group_of[5], next[5], tags[10], frames[5];
    static uint16_t picks[5], rejects[5], live[5], targets[5];
    const uint32_t captured[5] = {86400 + 500, 86400 + 100, 86400 + 300, 86400 + 400,
                                  86400 + 200};
    for (unsigned i = 0; i < 5; ++i)
        cycle_entries[i] = (struct FM_PlaybackEntry){
            .key = i + 1, .file_number = 100 + i, .captured = captured[i]};
    const struct FM_PlaybackStorage storage = {
        .entries = cycle_entries, .groups = groups, .items = items, .order = order,
        .group_of = group_of, .next = next, .capacity = 5, .index = index, .rows = rows,
        .sessions = sessions, .tags = tags, .frames = frames, .pick_order = picks,
        .reject_order = rejects, .live_order = live, .job_targets = targets,
    };
    const struct FM_PlaybackEngine engine = {
        .catalog_start = catalog_start, .catalog_poll = cycle_poll,
        .catalog_cancel = catalog_cancel,
    };
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, storage));
    assert(m.count == 5 && m.items == 5 && m.groups == 0);
    assert(FM_Playback_key(&m, FM_PB_PLAY) && m.view == FM_PB_SINGLE);
    /* Mark the middle item's frame reject through the quick menu, as the page does. */
    uint16_t target = items[1].entry;
    for (unsigned i = 0; i < 5 && m.entry != target; ++i) assert(FM_Playback_key(&m, FM_PB_RIGHT));
    assert(m.entry == target);
    assert(FM_Playback_key(&m, FM_PB_Q) && m.view == FM_PB_QUICK);
    assert(FM_Playback_action(&m, FM_PB_ROW_REJECT, 0, 0));
    assert(cycle_entries[target].flags & FM_PB_REJECT);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_SINGLE);
    /* One cycle right visits every frame once, in item order, rejected frame included. */
    uint16_t seen[5];
    for (unsigned i = 0; i < 5; ++i) {
        seen[i] = m.entry;
        assert(FM_Playback_key(&m, FM_PB_RIGHT));
    }
    assert(m.entry == seen[0]);
    for (unsigned i = 0; i < 5; ++i)
        for (unsigned j = i + 1; j < 5; ++j) assert(seen[i] != seen[j]);
    int has_reject = 0;
    for (unsigned i = 0; i < 5; ++i) has_reject |= seen[i] == target;
    assert(has_reject);
    /* And the rejected frame still steps forward and back from itself. */
    while (m.entry != target) assert(FM_Playback_key(&m, FM_PB_RIGHT));
    assert(FM_Playback_key(&m, FM_PB_RIGHT) && m.entry != target);
    assert(FM_Playback_key(&m, FM_PB_LEFT) && m.entry == target);
    puts("reject does not leave a gap in the single view's step order");
}

static void check_hud_order(void)
{
    struct FM_PlaybackSettings s = FM_Playback_defaults();
    assert(FM_Playback_hudOrderValid(s.hud_order) && FM_Playback_hudOrderDefault(&s));
    /* Top right holds the rating, then the quality: down swaps them, up undoes it. */
    assert(!FM_Playback_hudMove(&s, FM_PB_HUD_MARKS, FM_PB_UP));
    assert(FM_Playback_hudMove(&s, FM_PB_HUD_MARKS, FM_PB_DOWN));
    assert(s.hud_order[FM_PB_HUD_MARKS] == FM_PB_HUD_FORMAT && s.hud_order[FM_PB_HUD_FORMAT] == FM_PB_HUD_MARKS);
    assert(s.hud_pos[FM_PB_HUD_MARKS] == FM_PB_CORNER_TR && !FM_Playback_hudOrderDefault(&s));
    assert(FM_Playback_hudMove(&s, FM_PB_HUD_MARKS, FM_PB_UP) && FM_Playback_hudOrderDefault(&s));
    /* Past the last line it goes to the bottom zone, above what is there, and
     * on down to the screen's edge. The date is the last line top left, under
     * the frame number; bottom left holds the exposure. */
    assert(FM_Playback_hudMove(&s, FM_PB_HUD_DATE, FM_PB_DOWN));
    assert(s.hud_pos[FM_PB_HUD_DATE] == FM_PB_CORNER_BL);
    assert(s.hud_order[FM_PB_HUD_ITEMS - 1] == FM_PB_HUD_DATE && FM_Playback_hudOrderValid(s.hud_order));
    assert(FM_Playback_hudMove(&s, FM_PB_HUD_DATE, FM_PB_DOWN));
    assert(!FM_Playback_hudMove(&s, FM_PB_HUD_DATE, FM_PB_DOWN));
    /* All the way up again: two lines of the bottom zone, then the top. */
    for (unsigned k = 0; k < 2; ++k) assert(FM_Playback_hudMove(&s, FM_PB_HUD_DATE, FM_PB_UP));
    assert(s.hud_pos[FM_PB_HUD_DATE] == FM_PB_CORNER_TL && FM_Playback_hudOrderValid(s.hud_order));
    /* Sideways keeps the order and stops at the edges; a hidden item stays. */
    assert(FM_Playback_hudMove(&s, FM_PB_HUD_FRAME, FM_PB_RIGHT));
    assert(s.hud_pos[FM_PB_HUD_FRAME] == FM_PB_CORNER_TC);
    assert(FM_Playback_hudMove(&s, FM_PB_HUD_FRAME, FM_PB_LEFT));
    assert(!FM_Playback_hudMove(&s, FM_PB_HUD_FRAME, FM_PB_LEFT));
    assert(!FM_Playback_hudMove(&s, FM_PB_HUD_WB, FM_PB_DOWN));
    s.hud_order[0] = s.hud_order[1];
    assert(!FM_Playback_hudOrderValid(s.hud_order) && !FM_Playback_hudMove(&s, FM_PB_HUD_FRAME, FM_PB_DOWN));
}


/* Compare choose mode and promotion, and the compare tap rules. */
enum { CC_COUNT = 9 };
static struct FM_PlaybackEntry cc_entries[CC_COUNT];
static int cc_entry(void *context, uint32_t index, struct FM_PlaybackEntry *out)
{
    (void)context;
    *out = cc_entries[index];
    return 1;
}
static enum FM_PlaybackPoll cc_poll(void *context, uint32_t id,
    struct FM_PlaybackEntry *out, uint8_t capacity, uint8_t *written)
{
    (void)context;
    assert(id == 1);
    return read_catalog(context, CC_COUNT, cc_entry, out, capacity, written);
}
static void check_compare_choose(void)
{
    static struct FM_PlaybackGroup groups[CC_COUNT];
    static struct FM_PlaybackItem items[CC_COUNT];
    static struct FM_PlaybackIndex index[CC_COUNT];
    static struct FM_PlaybackRowIndex rows[2 * CC_COUNT];
    static struct FM_PlaybackSession sessions[CC_COUNT];
    static uint16_t order[CC_COUNT], group_of[CC_COUNT], next[CC_COUNT], tags[2 * CC_COUNT];
    static uint16_t frames[CC_COUNT], picks[CC_COUNT], rejects[CC_COUNT], live[CC_COUNT], targets[CC_COUNT];
    for (unsigned i = 0; i < CC_COUNT; ++i) {
        cc_entries[i] = (struct FM_PlaybackEntry){
            .key = i + 1, .file_number = 400 + i, .captured = 10000 + i * 10,
            .kind = FM_PB_JPEG, .bytes = 1000000,
        };
        if (i >= 2 && i <= 4)
            cc_entries[i].group_tag = 0x41, cc_entries[i].group_kind = FM_PB_BURST,
            cc_entries[i].group_index = i - 2;
        if (i >= 5 && i <= 6)
            cc_entries[i].group_tag = 0x42, cc_entries[i].group_kind = FM_PB_FILM_BRACKET,
            cc_entries[i].group_index = i - 5;
    }
    const struct FM_PlaybackStorage storage = {
        .entries = cc_entries, .groups = groups, .items = items, .order = order,
        .group_of = group_of, .next = next, .capacity = CC_COUNT, .index = index, .rows = rows,
        .sessions = sessions, .tags = tags, .frames = frames, .pick_order = picks,
        .reject_order = rejects, .live_order = live, .job_targets = targets,
    };
    const struct FM_PlaybackEngine engine = {
        .catalog_start = catalog_start, .catalog_poll = cc_poll,
        .catalog_cancel = catalog_cancel,
    };
    struct FM_PlaybackModel m;
    assert(FM_Playback_open(&m, &engine, storage));
    assert(m.count == CC_COUNT && m.items == 6 && m.groups == 2);
    assert(m.entry == 8 && m.view == FM_PB_SINGLE);
    /* Group A is entries 2,3,4 (cover 2); group B entries 5,6 (cover 5). */
    uint16_t ga = m.storage.group_of[2], gb = m.storage.group_of[5];
    assert(ga != FM_PB_NONE && gb != FM_PB_NONE && ga != gb);
    assert(m.storage.group_of[3] == ga && m.storage.group_of[4] == ga);
    assert(m.storage.group_of[6] == gb && m.storage.group_of[0] == FM_PB_NONE);
    assert(m.storage.items[0].entry == 0 && m.storage.items[1].entry == 1 &&
           m.storage.items[2].entry == 2 && m.storage.items[3].entry == 5 &&
           m.storage.items[4].entry == 7 && m.storage.items[5].entry == 8);
    assert(m.compare_hinted == 0);

    /* Tap AE-L from a single: e | next library item; last goes to previous. */
    m.view = FM_PB_SINGLE; m.entry = 0; m.group = FM_PB_NONE;
    assert(FM_Playback_key(&m, FM_PB_AEL) && m.view == FM_PB_COMPARE);
    assert(m.compare.entry[0] == 0 && m.compare.entry[1] == 1 && m.compare.group == FM_PB_NONE);
    assert(m.compare.active == 1 && m.compare.linked == 1 && m.compare.zoom == 1 &&
           m.compare.picks_only == 0 && m.compare_back == FM_PB_SINGLE);
    assert(m.compare.pan[0].x == 32768 && m.compare.pan[0].y == 32768 &&
           m.compare.pan[1].x == 32768 && m.compare.pan[1].y == 32768);
    assert(m.notice == FM_PB_NOTICE_HOLD_AEL && m.compare_hinted == 1);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_SINGLE);
    m.notice = FM_PB_NOTICE_NONE;
    assert(FM_Playback_key(&m, FM_PB_AEL) && m.notice == FM_PB_NOTICE_NONE);
    assert(FM_Playback_key(&m, FM_PB_BACK));
    m.entry = 8;
    assert(FM_Playback_key(&m, FM_PB_AEL));
    assert(m.compare.entry[0] == 8 && m.compare.entry[1] == 7 && m.compare.group == FM_PB_NONE);
    assert(FM_Playback_key(&m, FM_PB_BACK));
    /* Tap AE-L inside compare still links and unlinks. */
    m.entry = 0;
    assert(FM_Playback_key(&m, FM_PB_AEL));
    assert(FM_Playback_key(&m, FM_PB_AEL) && !m.compare.linked);
    assert(FM_Playback_key(&m, FM_PB_AEL) && m.compare.linked);
    assert(FM_Playback_key(&m, FM_PB_BACK));
    /* Tap AE-L on a group frame keeps today's pair, cover | e, and its group. */
    m.entry = 3;
    assert(FM_Playback_key(&m, FM_PB_AEL));
    assert(m.compare.entry[0] == 2 && m.compare.entry[1] == 3 && m.compare.group == ga);
    assert(FM_Playback_key(&m, FM_PB_BACK));
    m.entry = 2;
    assert(FM_Playback_key(&m, FM_PB_AEL));
    assert(m.compare.entry[0] == 2 && m.compare.entry[1] == 3 && m.compare.group == ga);
    assert(FM_Playback_key(&m, FM_PB_BACK));

    /* Promote walks the stepping set, skips picks when picks_only, swaps
       when alone, and changes only m->compare. */
    m.entry = 3;
    assert(FM_Playback_key(&m, FM_PB_AEL));
    uint8_t flags_before[CC_COUNT];
    for (unsigned i = 0; i < CC_COUNT; ++i) flags_before[i] = m.storage.entries[i].flags;
    uint16_t entry_before = m.entry, group_before = m.group, item_before = m.library_item;
    uint8_t tab_before = m.library_tab, columns_before = m.columns;
    assert(FM_Playback_key(&m, FM_PB_OK));
    assert(m.compare.entry[0] == 3 && m.compare.entry[1] == 4 && m.compare.active == 1);
    assert(m.entry == entry_before && m.group == group_before && m.library_item == item_before &&
           m.library_tab == tab_before && m.columns == columns_before);
    for (unsigned i = 0; i < CC_COUNT; ++i)
        assert(m.storage.entries[i].flags == flags_before[i]);
    assert(FM_Playback_key(&m, FM_PB_OK));
    assert(m.compare.entry[0] == 4 && m.compare.entry[1] == 2);
    assert(FM_Playback_key(&m, FM_PB_OK));
    assert(m.compare.entry[0] == 2 && m.compare.entry[1] == 3);
    assert(FM_Playback_key(&m, FM_PB_BACK));
    /* A two-frame group swaps on promote. */
    m.entry = 5;
    assert(FM_Playback_key(&m, FM_PB_AEL) && m.compare.group == gb);
    assert(m.compare.entry[0] == 5 && m.compare.entry[1] == 6);
    assert(FM_Playback_key(&m, FM_PB_OK));
    assert(m.compare.entry[0] == 6 && m.compare.entry[1] == 5 && m.compare.active == 1);
    assert(FM_Playback_key(&m, FM_PB_BACK));
    /* picks_only skips non-picks in the stepping set. */
    m.storage.entries[2].flags |= FM_PB_PICK;
    m.storage.entries[3].flags |= FM_PB_PICK;
    FM_Playback_rebuild(&m);
    m.view = FM_PB_SINGLE; m.entry = 3; m.group = FM_PB_NONE;
    assert(FM_Playback_key(&m, FM_PB_Q) && m.view == FM_PB_ACTIONS);
    assert(FM_Playback_action(&m, FM_PB_ROW_COMPARE, 0, 0) && m.view == FM_PB_COMPARE);
    assert(m.compare.picks_only == 1 && m.compare.entry[0] == 2 && m.compare.entry[1] == 3);
    assert(FM_Playback_key(&m, FM_PB_OK));
    assert(m.compare.entry[0] == 3 && m.compare.entry[1] == 2 && m.compare.active == 1);
    assert(FM_Playback_key(&m, FM_PB_BACK));
    m.storage.entries[2].flags &= ~FM_PB_PICK;
    m.storage.entries[3].flags &= ~FM_PB_PICK;
    FM_Playback_rebuild(&m);
    /* picks_only with no other pick: the old reference is the candidate. */
    m.storage.entries[6].flags |= FM_PB_PICK;
    FM_Playback_rebuild(&m);
    m.compare = (struct FM_PlaybackCompare){.entry = {5, 6}, .group = gb,
        .pan = {{32768, 32768}, {32768, 32768}}, .zoom = 1, .linked = 1, .active = 1,
        .picks_only = 1};
    m.view = FM_PB_COMPARE; m.compare_back = FM_PB_SINGLE;
    assert(FM_Playback_key(&m, FM_PB_OK));
    assert(m.compare.entry[0] == 6 && m.compare.entry[1] == 5 && m.compare.active == 1);
    m.storage.entries[6].flags &= ~FM_PB_PICK;
    FM_Playback_rebuild(&m);
    /* Unlinked promote takes the old candidate's pan. */
    m.compare = (struct FM_PlaybackCompare){.entry = {5, 6}, .group = gb,
        .pan = {{100, 200}, {300, 400}}, .zoom = 2, .linked = 0, .active = 0,
        .picks_only = 0};
    m.view = FM_PB_COMPARE; m.compare_back = FM_PB_SINGLE;
    assert(FM_Playback_key(&m, FM_PB_OK));
    assert(m.compare.entry[0] == 6 && m.compare.entry[1] == 5);
    assert(m.compare.pan[0].x == 300 && m.compare.pan[0].y == 400 &&
           m.compare.pan[1].x == 300 && m.compare.pan[1].y == 400);
    assert(m.compare.zoom == 2 && !m.compare.linked && m.compare.active == 1);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_SINGLE);

    /* Choose mode from single: grid on ALL, cursor on reference, only the
       allowed keys act, BACK restores the exact state it started from. */
    struct FM_PlaybackCompare keep = {.entry = {7, 8}, .group = FM_PB_NONE,
        .pan = {{111, 222}, {333, 444}}, .zoom = 2, .linked = 0, .active = 0,
        .picks_only = 0};
    m.compare = keep;
    m.view = FM_PB_SINGLE; m.entry = 0; m.group = FM_PB_NONE;
    m.library_item = 1; m.library_tab = FM_PB_LIBRARY_ALL;
    m.stack_group = m.stack_frame = FM_PB_NONE; m.stack_back = FM_PB_SINGLE;
    m.notice = FM_PB_NOTICE_NONE;
    assert(FM_Playback_key(&m, FM_PB_AEL_HELD));
    assert(m.choose_active && m.view == FM_PB_LIBRARY && m.library_tab == FM_PB_LIBRARY_ALL);
    assert(m.choose_ref == 0 && m.choose_back == FM_PB_SINGLE);
    assert(m.library_item == FM_Playback_library_item_for(&m, 0));
    assert(!memcmp(&m.compare, &keep, sizeof keep));
    for (unsigned i = 0; i < CC_COUNT; ++i) flags_before[i] = m.storage.entries[i].flags;
    uint8_t grouped_before = m.settings.grouped;
    {
        static const enum FM_PlaybackKey swallowed[] = {
            FM_PB_AFL, FM_PB_AEL, FM_PB_AEL_HELD, FM_PB_Q, FM_PB_FN,
            FM_PB_DELETE, FM_PB_DELETE_HELD, FM_PB_FRONT_LEFT, FM_PB_FRONT_RIGHT,
            FM_PB_REAR_PUSH, FM_PB_PLAY,
        };
        for (unsigned i = 0; i < sizeof swallowed / sizeof *swallowed; ++i) {
            assert(FM_Playback_key(&m, swallowed[i]));
            assert(m.choose_active && m.view == FM_PB_LIBRARY &&
                   m.library_tab == FM_PB_LIBRARY_ALL && !m.job_active);
            assert(m.settings.grouped == grouped_before);
            for (unsigned j = 0; j < CC_COUNT; ++j)
                assert(m.storage.entries[j].flags == flags_before[j]);
        }
    }
    /* Arrows are left to the page focus, resizing acts, REAR_IN at the
       setting's density stays in choose mode instead of going to single. */
    assert(!FM_Playback_key(&m, FM_PB_LEFT) && !FM_Playback_key(&m, FM_PB_RIGHT) &&
           !FM_Playback_key(&m, FM_PB_UP) && !FM_Playback_key(&m, FM_PB_DOWN));
    uint8_t columns_start = m.columns;
    assert(FM_Playback_key(&m, FM_PB_REAR_OUT) && m.columns > columns_start &&
           m.choose_active && m.view == FM_PB_LIBRARY);
    assert(FM_Playback_key(&m, FM_PB_REAR_IN) && m.columns == columns_start &&
           m.choose_active && m.view == FM_PB_LIBRARY);
    assert(FM_Playback_key(&m, FM_PB_REAR_IN) && m.columns == columns_start &&
           m.choose_active && m.view == FM_PB_LIBRARY);
    /* Choosing the reference is refused with the notice. */
    FM_Playback_focus(&m, FM_Playback_library_item_for(&m, 0));
    assert(FM_Playback_key(&m, FM_PB_OK));
    assert(m.choose_active && m.view == FM_PB_LIBRARY &&
           m.notice == FM_PB_NOTICE_CHOOSE_OTHER);
    assert(!memcmp(&m.compare, &keep, sizeof keep));
    /* Enter a group stack inside choose, swallow keys there, BACK to grid. */
    FM_Playback_focus(&m, FM_Playback_library_item_for(&m, 2));
    assert(FM_Playback_key(&m, FM_PB_OK) && m.view == FM_PB_STACK &&
           m.choose_active && m.stack_group == ga);
    {
        static const enum FM_PlaybackKey stack_swallowed[] = {
            FM_PB_AFL, FM_PB_AEL, FM_PB_AEL_HELD, FM_PB_Q, FM_PB_FN,
            FM_PB_DELETE, FM_PB_DELETE_HELD, FM_PB_FRONT_LEFT, FM_PB_FRONT_RIGHT,
            FM_PB_REAR_IN, FM_PB_REAR_OUT, FM_PB_REAR_PUSH, FM_PB_PLAY,
        };
        for (unsigned i = 0; i < sizeof stack_swallowed / sizeof *stack_swallowed; ++i) {
            assert(FM_Playback_key(&m, stack_swallowed[i]));
            assert(m.choose_active && m.view == FM_PB_STACK && !m.job_active);
            for (unsigned j = 0; j < CC_COUNT; ++j)
                assert(m.storage.entries[j].flags == flags_before[j]);
        }
    }
    assert(!FM_Playback_key(&m, FM_PB_LEFT) && !FM_Playback_key(&m, FM_PB_RIGHT));
    /* Choosing the reference frame inside the stack is refused too. */
    m.stack_frame = m.choose_ref;
    m.notice = FM_PB_NOTICE_NONE;
    assert(FM_Playback_key(&m, FM_PB_OK) && m.notice == FM_PB_NOTICE_CHOOSE_OTHER &&
           m.choose_active && m.view == FM_PB_STACK);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_LIBRARY && m.choose_active);
    assert(FM_Playback_key(&m, FM_PB_BACK));
    assert(!m.choose_active && m.view == FM_PB_SINGLE && m.entry == 0 &&
           m.group == FM_PB_NONE && m.library_item == 1 &&
           m.library_tab == FM_PB_LIBRARY_ALL);
    assert(!memcmp(&m.compare, &keep, sizeof keep));
    assert(m.stack_group == FM_PB_NONE && m.stack_frame == FM_PB_NONE);

    /* Choose a single from single view: compare results with chosen's group. */
    assert(FM_Playback_key(&m, FM_PB_AEL_HELD));
    FM_Playback_focus(&m, FM_Playback_library_item_for(&m, 7));
    assert(FM_Playback_key(&m, FM_PB_OK) && !m.choose_active && m.view == FM_PB_COMPARE);
    assert(m.compare.entry[0] == 0 && m.compare.entry[1] == 7 && m.compare.group == FM_PB_NONE);
    assert(m.compare.active == 1 && m.compare.linked == 1 && m.compare.zoom == 1 &&
           m.compare.picks_only == 0 && m.compare_back == FM_PB_SINGLE);
    assert(m.compare.pan[0].x == 32768 && m.compare.pan[1].y == 32768);
    assert(m.entry == 0 && m.group == FM_PB_NONE && m.library_item == 1);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_SINGLE);

    /* Choose a group frame: the group is the chosen frame's group and
       stepping then stays in that group. */
    assert(FM_Playback_key(&m, FM_PB_AEL_HELD));
    FM_Playback_focus(&m, FM_Playback_library_item_for(&m, 2));
    assert(FM_Playback_key(&m, FM_PB_OK) && m.view == FM_PB_STACK && m.choose_active);
    FM_Playback_focus(&m, 2);
    assert(m.stack_frame == 4);
    assert(FM_Playback_key(&m, FM_PB_OK) && !m.choose_active && m.view == FM_PB_COMPARE);
    assert(m.compare.entry[0] == 0 && m.compare.entry[1] == 4 && m.compare.group == ga);
    assert(m.compare.active == 1 && m.compare.linked == 1 && m.compare.zoom == 1 &&
           m.compare.picks_only == 0 && m.compare_back == FM_PB_SINGLE);
    assert(FM_Playback_key(&m, FM_PB_RIGHT) && m.compare.entry[1] == 2 &&
           m.storage.group_of[m.compare.entry[1]] == ga);
    assert(FM_Playback_key(&m, FM_PB_RIGHT) && m.compare.entry[1] == 3 &&
           m.storage.group_of[m.compare.entry[1]] == ga);
    assert(FM_Playback_key(&m, FM_PB_RIGHT) && m.compare.entry[1] == 4 &&
           m.storage.group_of[m.compare.entry[1]] == ga);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_SINGLE);

    /* Choose from compare changes only candidate and group there; zoom,
       link, pans, active, picks_only and compare_back stay. */
    m.compare = (struct FM_PlaybackCompare){.entry = {0, 1}, .group = FM_PB_NONE,
        .pan = {{123, 456}, {789, 1011}}, .zoom = 4, .linked = 0, .active = 0,
        .picks_only = 0};
    m.view = FM_PB_COMPARE; m.compare_back = FM_PB_SINGLE;
    m.library_item = 3; m.library_tab = FM_PB_LIBRARY_DAYS;
    assert(FM_Playback_key(&m, FM_PB_AEL_HELD));
    assert(m.choose_active && m.choose_ref == 0 && m.choose_back == FM_PB_COMPARE &&
           m.view == FM_PB_LIBRARY && m.library_tab == FM_PB_LIBRARY_ALL);
    FM_Playback_focus(&m, FM_Playback_library_item_for(&m, 2));
    assert(FM_Playback_key(&m, FM_PB_OK) && m.view == FM_PB_STACK && m.choose_active);
    FM_Playback_focus(&m, 2);
    assert(FM_Playback_key(&m, FM_PB_OK) && !m.choose_active && m.view == FM_PB_COMPARE);
    assert(m.compare.entry[0] == 0 && m.compare.entry[1] == 4 && m.compare.group == ga);
    assert(m.compare.zoom == 4 && m.compare.linked == 0 && m.compare.active == 0 &&
           m.compare.picks_only == 0 && m.compare_back == FM_PB_SINGLE);
    assert(m.compare.pan[0].x == 123 && m.compare.pan[0].y == 456 &&
           m.compare.pan[1].x == 789 && m.compare.pan[1].y == 1011);
    assert(m.library_item == 3 && m.library_tab == FM_PB_LIBRARY_DAYS);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_SINGLE);

    /* Choose from grid ALL and PICKS: the reference is the selected frame;
       BACK restores the tab and cursor. */
    m.view = FM_PB_LIBRARY; m.library_tab = FM_PB_LIBRARY_ALL;
    m.library_item = FM_Playback_library_item_for(&m, 7);
    uint16_t item_g = m.library_item;
    m.compare = keep;
    assert(FM_Playback_key(&m, FM_PB_AEL_HELD));
    assert(m.choose_active && m.choose_ref == 7 && m.choose_back == FM_PB_LIBRARY &&
           m.library_tab == FM_PB_LIBRARY_ALL);
    FM_Playback_focus(&m, FM_Playback_library_item_for(&m, 0));
    assert(FM_Playback_key(&m, FM_PB_BACK));
    assert(!m.choose_active && m.view == FM_PB_LIBRARY &&
           m.library_tab == FM_PB_LIBRARY_ALL && m.library_item == item_g);
    assert(!memcmp(&m.compare, &keep, sizeof keep));
    m.storage.entries[7].flags |= FM_PB_PICK;
    m.storage.entries[8].flags |= FM_PB_PICK;
    FM_Playback_rebuild(&m);
    m.view = FM_PB_LIBRARY; m.library_tab = FM_PB_LIBRARY_PICKS;
    m.library_item = 5; m.picks_item = 1;
    uint16_t pick_ref = FM_Playback_pick_entry(&m, m.picks_item);
    assert(pick_ref != FM_PB_NONE);
    assert(FM_Playback_key(&m, FM_PB_AEL_HELD));
    assert(m.choose_active && m.choose_ref == pick_ref &&
           m.choose_back == FM_PB_LIBRARY && m.view == FM_PB_LIBRARY &&
           m.library_tab == FM_PB_LIBRARY_ALL);
    assert(FM_Playback_key(&m, FM_PB_BACK));
    assert(!m.choose_active && m.view == FM_PB_LIBRARY &&
           m.library_tab == FM_PB_LIBRARY_PICKS && m.library_item == 5);
    m.storage.entries[7].flags &= ~FM_PB_PICK;
    m.storage.entries[8].flags &= ~FM_PB_PICK;
    FM_Playback_rebuild(&m);

    /* Choose from stack: the reference is the shown stack frame; BACK in a
       browsed stack returns to the choose grid, BACK there restores stack. */
    m.view = FM_PB_STACK; m.stack_group = ga; m.stack_frame = 3;
    m.stack_back = FM_PB_LIBRARY; m.library_item = 0;
    m.library_tab = FM_PB_LIBRARY_ALL; m.compare = keep;
    assert(FM_Playback_key(&m, FM_PB_AEL_HELD));
    assert(m.choose_active && m.choose_ref == 3 && m.choose_back == FM_PB_STACK &&
           m.view == FM_PB_LIBRARY);
    FM_Playback_focus(&m, FM_Playback_library_item_for(&m, 5));
    assert(FM_Playback_key(&m, FM_PB_OK) && m.view == FM_PB_STACK &&
           m.choose_active && m.stack_group == gb);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_LIBRARY && m.choose_active);
    assert(FM_Playback_key(&m, FM_PB_BACK));
    assert(!m.choose_active && m.view == FM_PB_STACK && m.stack_group == ga &&
           m.stack_frame == 3 && m.stack_back == FM_PB_LIBRARY);
    assert(m.library_item == 0 && m.library_tab == FM_PB_LIBRARY_ALL);
    assert(!memcmp(&m.compare, &keep, sizeof keep));

    /* Choose result from grid: the compare returns to that grid and restores
       its cursor. Tap AE-L from grid and stack still makes today's pair. */
    m.view = FM_PB_LIBRARY; m.library_tab = FM_PB_LIBRARY_ALL;
    uint16_t grid_item = FM_Playback_library_item_for(&m, 7);
    m.library_item = grid_item;
    assert(FM_Playback_key(&m, FM_PB_AEL) && m.view == FM_PB_COMPARE);
    assert(m.compare.entry[0] == 7 && m.compare.entry[1] == 8 &&
           m.compare.group == FM_PB_NONE);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_LIBRARY);
    m.library_item = grid_item;
    assert(FM_Playback_key(&m, FM_PB_AEL_HELD));
    FM_Playback_focus(&m, FM_Playback_library_item_for(&m, 1));
    assert(FM_Playback_key(&m, FM_PB_OK) && !m.choose_active && m.view == FM_PB_COMPARE);
    assert(m.compare.entry[0] == 7 && m.compare.entry[1] == 1 &&
           m.compare.group == FM_PB_NONE && m.compare_back == FM_PB_LIBRARY);
    assert(m.compare.active == 1 && m.compare.linked == 1 && m.compare.zoom == 1 &&
           m.compare.picks_only == 0);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_LIBRARY);
    assert(m.library_item == grid_item && m.library_tab == FM_PB_LIBRARY_ALL);

    /* Choose result from stack: comparing from the restored stack, BACK
       goes back to the stack. */
    m.view = FM_PB_STACK; m.stack_group = ga; m.stack_frame = 3;
    m.stack_back = FM_PB_LIBRARY; m.library_item = 0;
    m.library_tab = FM_PB_LIBRARY_ALL;
    assert(FM_Playback_key(&m, FM_PB_AEL) && m.view == FM_PB_COMPARE);
    assert(m.compare.entry[0] == 2 && m.compare.entry[1] == 3 &&
           m.compare.group == ga && m.compare_back == FM_PB_STACK);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_STACK);
    m.stack_frame = 3;
    assert(FM_Playback_key(&m, FM_PB_AEL_HELD));
    assert(m.choose_active && m.choose_ref == 3 && m.choose_back == FM_PB_STACK);
    assert(FM_Playback_key(&m, FM_PB_OK) && m.view == FM_PB_STACK && m.choose_active);
    FM_Playback_focus(&m, 2);
    assert(FM_Playback_key(&m, FM_PB_OK) && !m.choose_active && m.view == FM_PB_COMPARE);
    assert(m.compare.entry[0] == 3 && m.compare.entry[1] == 4 &&
           m.compare.group == ga && m.compare_back == FM_PB_STACK);
    assert(m.compare.active == 1 && m.compare.linked == 1 && m.compare.zoom == 1 &&
           m.compare.picks_only == 0);
    assert(m.stack_group == ga && m.stack_frame == 3 && m.stack_back == FM_PB_LIBRARY);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_STACK);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_LIBRARY);

    /* repair_compare and valid_view: the reference only has to be live; the
       reference may be outside compare.group and the candidate stays in it. */
    m.compare = (struct FM_PlaybackCompare){.entry = {0, 4}, .group = ga,
        .pan = {{32768, 32768}, {32768, 32768}}, .zoom = 1, .linked = 1,
        .active = 1, .picks_only = 0};
    m.view = FM_PB_COMPARE; m.compare_back = FM_PB_SINGLE;
    FM_Playback_revalidate(&m);
    assert(m.view == FM_PB_COMPARE && m.compare.entry[0] == 0 &&
           m.compare.entry[1] == 4 && m.compare.group == ga);
    m.storage.entries[4].flags |= FM_PB_ERASED;
    FM_Playback_rebuild(&m);
    assert(m.view == FM_PB_COMPARE && m.compare.entry[0] == 0 &&
           m.compare.entry[1] != FM_PB_NONE && m.compare.entry[1] != 4 &&
           m.storage.group_of[m.compare.entry[1]] == ga);
    m.storage.entries[4].flags &= ~FM_PB_ERASED;
    FM_Playback_rebuild(&m);
    m.view = FM_PB_SINGLE; m.entry = 3; m.group = FM_PB_NONE;

    /* COMPARE PICKS -> held AE-L -> choose a non-pick: choosing clears
       picks_only, so compare stays open with that candidate. */
    m.storage.entries[2].flags |= FM_PB_PICK;
    m.storage.entries[3].flags |= FM_PB_PICK;
    FM_Playback_rebuild(&m);
    m.view = FM_PB_SINGLE; m.entry = 3; m.group = FM_PB_NONE;
    assert(FM_Playback_key(&m, FM_PB_Q) && m.view == FM_PB_ACTIONS);
    assert(FM_Playback_action(&m, FM_PB_ROW_COMPARE, 0, 0) && m.view == FM_PB_COMPARE);
    assert(m.compare.picks_only == 1 && m.compare.entry[0] == 2 && m.compare.entry[1] == 3);
    assert(FM_Playback_key(&m, FM_PB_AEL_HELD));
    assert(m.choose_active && m.choose_ref == 2 && m.choose_back == FM_PB_COMPARE);
    assert(FM_Playback_key(&m, FM_PB_OK) && m.view == FM_PB_STACK && m.choose_active);
    FM_Playback_focus(&m, 2);
    assert(FM_Playback_key(&m, FM_PB_OK) && !m.choose_active);
    assert(m.view == FM_PB_COMPARE && m.compare.entry[0] == 2 &&
           m.compare.entry[1] == 4 && m.compare.group == ga && m.compare.picks_only == 0);
    FM_Playback_revalidate(&m);
    assert(m.view == FM_PB_COMPARE && m.compare.entry[0] == 2 &&
           m.compare.entry[1] == 4 && !m.compare.picks_only);
    m.storage.entries[2].flags &= ~FM_PB_PICK;
    m.storage.entries[3].flags &= ~FM_PB_PICK;
    FM_Playback_rebuild(&m);

    /* Reference erased during choose ends choose mode and falls back as
       valid_view does, restoring the saved library state. */
    m.view = FM_PB_SINGLE; m.entry = 0; m.group = FM_PB_NONE;
    m.library_item = 1; m.library_tab = FM_PB_LIBRARY_DAYS;
    m.stack_group = m.stack_frame = FM_PB_NONE;
    assert(FM_Playback_key(&m, FM_PB_AEL_HELD));
    assert(m.choose_active && m.choose_ref == 0 && m.view == FM_PB_LIBRARY);
    m.storage.entries[0].flags |= FM_PB_ERASED;
    FM_Playback_rebuild(&m);
    assert(!m.choose_active && m.view == FM_PB_SINGLE);
    assert(m.library_tab == FM_PB_LIBRARY_DAYS && m.library_item == 1);
    assert(m.entry != 0 && !(m.storage.entries[m.entry].flags & FM_PB_ERASED));
    m.storage.entries[0].flags &= ~FM_PB_ERASED;
    FM_Playback_rebuild(&m);

    /* Held AE-L elsewhere does nothing. */
    m.view = FM_PB_LIBRARY; m.library_tab = FM_PB_LIBRARY_DAYS;
    m.choose_active = 0;
    assert(FM_Playback_key(&m, FM_PB_AEL_HELD));
    assert(!m.choose_active && m.view == FM_PB_LIBRARY && m.library_tab == FM_PB_LIBRARY_DAYS);
    m.library_tab = FM_PB_LIBRARY_MENU;
    assert(FM_Playback_key(&m, FM_PB_AEL_HELD));
    assert(!m.choose_active && m.view == FM_PB_LIBRARY && m.library_tab == FM_PB_LIBRARY_MENU);
    /* In the zoom view both AE-L presses compare at the zoom's level and
     * place, and BACK returns to the zoom as it was left. */
    m.view = FM_PB_ZOOM_VIEW;
    m.group = FM_PB_NONE;
    m.entry = m.storage.items[0].entry;
    m.zoom = 4;
    m.zoom_scale = 0;
    m.pan = (struct FM_PlaybackPan){20000, 40000};
    const uint8_t was_rated = m.storage.entries[m.entry].rating;
    assert(FM_Playback_key(&m, FM_PB_AEL) && m.view == FM_PB_COMPARE);
    assert(m.compare.zoom == 4 && m.compare.linked && !m.job_active);
    assert(m.compare.pan[0].x == 20000 && m.compare.pan[0].y == 40000);
    assert(m.compare.pan[1].x == 20000 && m.compare.pan[1].y == 40000);
    assert(FM_Playback_key(&m, FM_PB_REAR_OUT) && m.compare.zoom == 2);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_ZOOM_VIEW);
    assert(m.zoom == 4 && m.pan.x == 20000 && m.pan.y == 40000);
    assert(m.storage.entries[m.entry].rating == was_rated);
    /* A pinch stopped between the levels: the nearest one. */
    m.zoom_scale = 700;
    assert(FM_Playback_key(&m, FM_PB_AEL) && m.compare.zoom == 2);
    assert(FM_Playback_key(&m, FM_PB_BACK));
    m.zoom_scale = 0;
    assert(FM_Playback_key(&m, FM_PB_AEL_HELD));
    assert(m.choose_active && m.choose_ref == m.entry && m.view == FM_PB_LIBRARY);
    assert(FM_Playback_key(&m, FM_PB_BACK));
    assert(!m.choose_active && m.view == FM_PB_ZOOM_VIEW && m.zoom == 4);
    /* The front dial steps photos in the single view, as LEFT and RIGHT do. */
    m.view = FM_PB_SINGLE;
    for (unsigned i = 0; i < m.items; ++i) {
        const uint16_t from = m.entry;
        assert(FM_Playback_key(&m, FM_PB_RIGHT));
        const uint16_t next = m.entry;
        m.entry = from;
        assert(FM_Playback_key(&m, FM_PB_FRONT_RIGHT) && m.entry == next);
        assert(FM_Playback_key(&m, FM_PB_FRONT_LEFT) && m.entry == from);
        m.entry = next;
    }
    m.view = FM_PB_REJECTS;
    assert(FM_Playback_key(&m, FM_PB_AEL_HELD));
    assert(!m.choose_active && m.view == FM_PB_REJECTS);
    /* A fresh page open clears the hint flag again. */
    m.compare_hinted = 1;
    assert(FM_Playback_open(&m, &engine, storage));
    assert(m.compare_hinted == 0 && !m.choose_active);
    puts("compare choose mode, promote, pick hint and tap rules");
}

int main(void)
{
    check_hud_order();
    motion_budget();
    check_large_catalogue();
    check_catalog_omitted();
    check_truncated_keeps_marks();
    check_provisional_frame();
    check_provisional_key();
    check_provisional_changes();
    check_burst_copy();
    check_edits_group();
    check_file_order();
    check_reject_step_visits_every_frame();
    check_touch_entry_points();
    check_compare_choose();
    struct FM_PlaybackEntry entries[CAPACITY];
    struct FM_PlaybackGroup groups[CAPACITY];
    struct FM_PlaybackItem items[CAPACITY];
    uint16_t order[CAPACITY], group_of[CAPACITY], next[CAPACITY];
    static struct FM_PlaybackIndex index[CAPACITY];
    static struct FM_PlaybackRowIndex rows[2 * CAPACITY];
    static struct FM_PlaybackSession sessions[CAPACITY];
    static uint16_t tags[2 * CAPACITY], frames[CAPACITY], picks[CAPACITY], rejects[CAPACITY], live[CAPACITY];
    static uint16_t targets[CAPACITY];
    const struct FM_PlaybackStorage storage = {
        .entries = entries, .groups = groups, .items = items,
        .order = order, .group_of = group_of, .next = next, .capacity = CAPACITY,
        .index = index, .rows = rows, .sessions = sessions, .tags = tags, .frames = frames,
        .pick_order = picks, .reject_order = rejects, .live_order = live,
        .job_targets = targets,
    };
    struct test_backend backend = {0};
    const struct FM_PlaybackEngine engine = {
        .capabilities = FM_PB_CAN_ERASE | FM_PB_CAN_RATE, .context = &backend, .catalog_start = catalog_start, .catalog_poll = catalog_poll,
        .catalog_cancel = catalog_cancel, .submit = submit, .job = job,
        .detail_start = detail_start, .detail_poll = detail_poll,
        .cancel_job = cancel_job,
    };
    struct FM_PlaybackModel m;
    assert(sizeof(*entries) == 32);
    assert(FM_Playback_open(&m, &engine, storage));
    assert(m.count == 10 && m.groups == 3 && m.items == 6);
    assert(m.entry == 9 && m.view == FM_PB_SINGLE);
    assert(groups[0].cover == 2 && groups[0].count == 3);
    assert(groups[1].count == 2 && groups[2].count == 2);
    check_group_opens(&m);
    assert(FM_Playback_open(&m, &engine, storage));
    assert(m.count == 10 && m.groups == 3 && m.items == 6);
    assert(FM_Playback_group_entry(&m, 0, 2) == 3);
    assert(items[0].entry == 2 && items[0].group == 0);
    assert(items[4].session == 1 && items[5].session == 2);
    struct FM_PlaybackRow row;
    assert(FM_Playback_grid_rows(&m) == 6);
    assert(FM_Playback_grid_row(&m, 0, &row) && row.header);
    assert(FM_Playback_grid_row(&m, 1, &row) && row.first == 0 && row.count == 3);
    assert(FM_Playback_grid_row_for(&m, 5) == 5);
    struct FM_PlaybackBox box = FM_Playback_grid_box(720, 4, 0, FM_PB_TIGHT, 3);
    assert(box.x == 541 && box.width == 175 && box.height == 116);
    assert(FM_Playback_grid_box(720, 4, 1, FM_PB_TIGHT, 0).height == 175);
    check_grid_settings(&m);
    check_library_tabs(&m);

    struct FM_PlaybackSettings settings = m.settings;
    settings.cover = FM_PB_FIRST;
    settings.newest_top = 1;
    FM_Playback_settings(&m, settings);
    assert(items[0].entry == 9 && items[5].entry == 1);
    settings.cover = FM_PB_MIDDLE;
    settings.newest_top = 0;
    FM_Playback_settings(&m, settings);
    use_overview(&m);
    assert(groups[0].cover == 2 && groups[2].cover == 7);

    assert(FM_Playback_key(&m, FM_PB_REAR_OUT) && m.view == FM_PB_LIBRARY);
    FM_Playback_focus(&m, 0);
    assert(FM_Playback_key(&m, FM_PB_OK) && m.view == FM_PB_STACK && m.stack_frame == 1);
    FM_Playback_focus(&m, 1);
    assert(FM_Playback_key(&m, FM_PB_OK) && m.view == FM_PB_SINGLE && m.group == 0);
    assert(FM_Playback_key(&m, FM_PB_LEFT) && m.entry == 1);
    assert(FM_Playback_key(&m, FM_PB_LEFT) && m.entry == 1 && m.notice == FM_PB_NOTICE_FIRST);
    assert(FM_Playback_key(&m, FM_PB_AEL) && m.view == FM_PB_COMPARE);
    assert(m.compare.active == 1 && m.compare.linked && m.compare.zoom == 1);
    assert(m.compare.entry[0] == 2 && m.compare.entry[1] == 1);
    assert(FM_Playback_key(&m, FM_PB_REAR_IN) && m.compare.zoom == 2);
    assert(FM_Playback_key(&m, FM_PB_LEFT) && m.compare.pan[0].x < 32768);
    assert(FM_Playback_key(&m, FM_PB_AEL) && !m.compare.linked);
    assert(m.compare.pan[1].x == m.compare.pan[0].x);
    assert(FM_Playback_key(&m, FM_PB_RIGHT) && m.compare.pan[1].x > m.compare.pan[0].x);
    assert(FM_Playback_key(&m, FM_PB_OK) && m.compare.active == 1);
    assert(m.compare.entry[0] == 1 && m.compare.entry[1] == 2);
    assert(m.compare.pan[0].x == m.compare.pan[1].x);
    struct FM_PlaybackWindow window = FM_Playback_window((struct FM_PlaybackPan){0, 65535}, 2);
    assert(window.x == 0 && window.y + window.height == 65535);
    assert(FM_Playback_key(&m, FM_PB_BACK));
    assert(FM_Playback_key(&m, FM_PB_REAR_PUSH) && m.zoom == 8);
    assert(FM_Playback_key(&m, FM_PB_REAR_OUT) && m.zoom == 4);
    assert(FM_Playback_key(&m, FM_PB_BACK) && m.view == FM_PB_SINGLE);

    assert(FM_Playback_key(&m, FM_PB_Q) && m.view == FM_PB_ACTIONS);
    assert(FM_Playback_action(&m, FM_PB_ROW_MARK_OTHERS, 0, 0));
    assert(FM_Playback_reject_count(&m) == 2);
    assert(FM_Playback_action(&m, FM_PB_ROW_RATE, 0, 0));
    assert(!FM_Playback_tick(&m) && backend.last.key == 3 && entries[2].rating == 0);
    drain(&m);
    assert(entries[2].rating == 1 && entries[3].rating == 0);
    assert(FM_Playback_key(&m, FM_PB_PLAY));
    assert(FM_Playback_key(&m, FM_PB_REAR_OUT));
    assert(FM_Playback_key(&m, FM_PB_DELETE_HELD) && m.view == FM_PB_ERASE_VIEW);
    assert(FM_Playback_action(&m, FM_PB_ROW_PURGE, 0, 0) && m.view == FM_PB_PURGE);
    assert(FM_Playback_action(&m, FM_PB_ROW_REJECT, 0, 0) && m.view == FM_PB_REJECTS);
    assert(FM_Playback_key(&m, FM_PB_DELETE) && FM_Playback_reject_count(&m) == 1);
    assert(FM_Playback_key(&m, FM_PB_Q) && m.view == FM_PB_PURGE);
    assert(FM_Playback_action(&m, FM_PB_ROW_ERASE_REJECTS, 0, 0));
    backend.fail = 1;
    drain(&m);
    assert(FM_Playback_reject_count(&m) == 1 && m.notice == FM_PB_NOTICE_BATCH_RESULT);
    backend.fail = 0;
    assert(FM_Playback_key(&m, FM_PB_Q) && m.view == FM_PB_PURGE);
    assert(FM_Playback_action(&m, FM_PB_ROW_ERASE_REJECTS, 0, 0));
    drain(&m);
    assert(!FM_Playback_reject_count(&m) && entries[3].flags & FM_PB_ERASED);
    assert(!(entries[9].flags & FM_PB_ERASED) && m.view == FM_PB_LIBRARY);
    check_cancel_and_empty(&m, &backend);
    assert(FM_Playback_open(&m, &engine, storage));
    check_stack_mask(&m);
    assert(FM_Playback_open(&m, &engine, storage));
    check_ungroup(&m);
    catalog_paused = 1;
    assert(FM_Playback_open(&m, &engine, storage));
    assert(m.catalog_id && m.view == FM_PB_LIBRARY && m.entry == FM_PB_NONE);
    assert(!FM_Playback_tick(&m) && !FM_Playback_key(&m, FM_PB_BACK));
    assert(FM_Playback_key(&m, FM_PB_REAR_IN) && m.entry == FM_PB_NONE);
    FM_Playback_cancelCatalog(&m);
    assert(catalog_canceled == 1 && !m.catalog_id);
    assert(FM_Playback_open(&m, &engine, storage));
    catalog_paused = 0;
    assert(FM_Playback_tick(&m) && m.entry == 9 && m.count == 10);
    struct FM_PlaybackDetail detail;
    assert(FM_Playback_detail(&m, m.entry, &detail) == FM_PB_PENDING && !detail.recipe[0]);
    detail_status = FM_PB_READY;
    assert(FM_Playback_detail(&m, m.entry, &detail) == FM_PB_READY && !strcmp(detail.recipe, "Fixture"));
    struct FM_PlaybackEngine handoff_engine = engine;
    handoff_engine.capabilities |= FM_PB_CAN_HANDOFF_RAW | FM_PB_CAN_HANDOFF_CROP | FM_PB_CAN_PLAY_MOVIE;
    assert(FM_Playback_open(&m, &handoff_engine, storage));
    check_movie(&m);
    assert(FM_Playback_open(&m, &handoff_engine, storage));
    check_handoff(&m);
    assert(FM_Playback_open(&m, &engine, storage));
    check_handoff_absent(&m);
    puts("handoff: Q, EDIT and CROP leave a request only with the capabilities");
    return 0;
}
