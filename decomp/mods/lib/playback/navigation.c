#include "fm_playback.h"

enum { JOB_ONE, JOB_GROUP, JOB_REJECTS, JOB_GROUP_KEPT, JOB_REPLACED };

static int live(const struct FM_PlaybackModel *m, uint16_t e)
{
    return e < m->count && !(m->storage.entries[e].flags & FM_PB_ERASED);
}

static uint16_t group_of(const struct FM_PlaybackModel *m, uint16_t e)
{
    return live(m, e) ? m->storage.group_of[e] : FM_PB_NONE;
}

static void marks_remember(struct FM_PlaybackModel *m, const struct FM_PlaybackEntry *entry)
{
    if (m->mark_hooks && m->mark_hooks->remember)
        m->mark_hooks->remember(m->mark_hooks->context, entry);
}

static void marks_forget(struct FM_PlaybackModel *m, uint16_t directory, uint16_t file_number)
{
    if (m->mark_hooks && m->mark_hooks->forget)
        m->mark_hooks->forget(m->mark_hooks->context, directory, file_number);
}

static uint16_t active_group(const struct FM_PlaybackModel *m, uint16_t e)
{
    uint16_t g = group_of(m, e);
    if (g == FM_PB_NONE || !m->settings.grouped || m->storage.groups[g].count < 2)
        return FM_PB_NONE;
    const struct FM_PlaybackEntry *first = &m->storage.entries[m->storage.groups[g].first];
    return (m->settings.group_mask & (1u << first->group_kind)) &&
        !(first->flags & FM_PB_UNGROUPED) ? g : FM_PB_NONE;
}

int FM_Playback_ungrouped(const struct FM_PlaybackModel *m, uint16_t g)
{
    if (g >= m->groups || !m->settings.grouped || m->storage.groups[g].count < 2) return 0;
    const struct FM_PlaybackEntry *first = &m->storage.entries[m->storage.groups[g].first];
    return (m->settings.group_mask & (1u << first->group_kind)) &&
        (first->flags & FM_PB_UNGROUPED) != 0;
}

/* The group whose menu Q opens for a frame: its stack, or the stack the user
 * took apart, so that the same key leads back. */
static uint16_t menu_group(const struct FM_PlaybackModel *m, uint16_t e)
{
    uint16_t g = group_of(m, e);
    return FM_Playback_ungrouped(m, g) ? g : active_group(m, e);
}

static void set_ungrouped(struct FM_PlaybackModel *m, uint16_t g, int ungrouped)
{
    for (uint16_t i = m->storage.groups[g].first; i != FM_PB_NONE; i = m->storage.next[i]) {
        struct FM_PlaybackEntry *entry = &m->storage.entries[i];
        uint8_t flags = entry->flags & (uint8_t)~FM_PB_UNGROUPED;
        if (ungrouped && i == m->storage.groups[g].first) flags |= FM_PB_UNGROUPED;
        if (flags == entry->flags) continue;
        entry->flags = flags;
        marks_remember(m, entry);
    }
    FM_Playback_rebuild(m);
}

static uint16_t selected(const struct FM_PlaybackModel *m)
{
    switch (m->view) {
    case FM_PB_LIBRARY:
        if (m->library_tab == FM_PB_LIBRARY_PICKS) return FM_Playback_pick_entry(m, m->picks_item);
        if (m->library_tab != FM_PB_LIBRARY_ALL) return FM_PB_NONE;
        return m->library_item < m->items ? m->storage.items[m->library_item].entry : FM_PB_NONE;
    case FM_PB_STACK: return m->stack_frame;
    case FM_PB_REJECTS: return FM_Playback_reject_entry(m, m->reject_item);
    case FM_PB_COMPARE: return m->compare.entry[m->compare.active];
    case FM_PB_QUICK:
    case FM_PB_ACTIONS: return m->action_entry;
    default: return m->entry;
    }
}

static uint16_t frame_index(const struct FM_PlaybackModel *m, uint16_t group, uint16_t entry)
{
    return group_of(m, entry) == group && group < m->groups ? m->storage.index[entry].frame : 0;
}

void FM_Playback_focus(struct FM_PlaybackModel *m, uint16_t index)
{
    switch (m->view) {
    case FM_PB_LIBRARY:
        if (m->library_tab == FM_PB_LIBRARY_PICKS) {
            if (index < FM_Playback_pick_count(m, 1)) m->picks_item = index;
        } else if (m->library_tab == FM_PB_LIBRARY_ALL && index < m->items) {
            m->library_item = index;
        }
        break;
    case FM_PB_STACK: {
        uint16_t entry = FM_Playback_group_entry(m, m->stack_group, index);
        if (entry != FM_PB_NONE) m->stack_frame = entry;
        break;
    }
    case FM_PB_REJECTS:
        if (index < FM_Playback_reject_count(m)) m->reject_item = index;
        break;
    default: break;
    }
}

static void release_held_picks(struct FM_PlaybackModel *m)
{
    for (uint16_t i = 0; i < m->count; ++i) m->storage.entries[i].flags &= ~FM_PB_PICK_HELD;
    if (m->held_picks) FM_Playback_rebuild(m);
}

void FM_Playback_library_tab(struct FM_PlaybackModel *m, enum FM_PlaybackLibraryTab tab)
{
    if ((unsigned)tab >= FM_PB_LIBRARY_TABS || m->library_tab == tab) return;
    if (m->library_tab == FM_PB_LIBRARY_PICKS) release_held_picks(m);
    m->library_tab = tab;
    ++m->revision;
}

static void open_library(struct FM_PlaybackModel *m, uint16_t e)
{
    m->reviewing = 0;
    FM_Playback_library_tab(m, FM_PB_LIBRARY_ALL);
    m->view = FM_PB_LIBRARY;
    m->library_item = FM_Playback_library_item_for(m, e);
    if (!m->library_tip) {
        m->library_tip = 1;
        m->notice = FM_PB_NOTICE_LIBRARY_TIP;
    }
}

static void open_stack(struct FM_PlaybackModel *m, uint16_t g, uint16_t frame, uint8_t from)
{
    if (g >= m->groups) return;
    m->setting_key = 0;
    m->stack_group = g;
    m->stack_frame = live(m, frame) && group_of(m, frame) == g ? frame : m->storage.groups[g].first;
    m->stack_back = from;
    m->view = FM_PB_STACK;
}

/* The group tile opens the group's cover frame in the single view, with the
 * group strip, as choosing the cover in the group overview does. */
static void open_group_cover(struct FM_PlaybackModel *m, uint16_t g)
{
    if (g >= m->groups) return;
    uint16_t frame = m->storage.groups[g].cover;
    if (!live(m, frame) || group_of(m, frame) != g) frame = m->storage.groups[g].first;
    if (!live(m, frame)) return;
    m->setting_key = 0;
    m->stack_group = g;
    m->stack_frame = frame;
    m->stack_back = FM_PB_LIBRARY;
    m->entry = frame;
    m->group = active_group(m, frame);
    m->info = 0;
    m->group_back_library = 1;
    m->view = FM_PB_SINGLE;
}

static void open_quick(struct FM_PlaybackModel *m, uint16_t e)
{
    if (!live(m, e)) return;
    m->quick_back = m->view;
    m->action_entry = e;
    m->action_group = group_of(m, e);
    m->view = FM_PB_QUICK;
}

void FM_Playback_openMenu(struct FM_PlaybackModel *m)
{
    if (m->view == FM_PB_SINGLE || m->view == FM_PB_LIBRARY) open_quick(m, m->entry);
}

uint16_t FM_Playback_rawTarget(const struct FM_PlaybackModel *m, uint16_t e)
{
    if (!live(m, e)) return FM_PB_NONE;
    uint8_t kind = m->storage.entries[e].kind;
    if (kind == FM_PB_RAW || kind == FM_PB_JPEG_RAW) return e;
    uint16_t g = m->storage.group_of[e];
    if (g >= m->groups) return FM_PB_NONE;
    const struct FM_PlaybackGroup *grp = &m->storage.groups[g];
    if (!grp->count) return FM_PB_NONE;
    /* In a burst only the frame the copy was developed from has its index. */
    const struct FM_PlaybackEntry *copy = &m->storage.entries[e];
    int burst = copy->group_kind == FM_PB_BURST && copy->group_tag && copy->group_index &&
                copy->group_index != FM_PB_INDEX_LOOSE;
    if (!burst && copy->group_kind != FM_PB_EDITS) return FM_PB_NONE;
    for (uint16_t i = 0; i < grp->count; ++i) {
        uint16_t at = m->storage.frames[grp->offset + i];
        if (!live(m, at)) continue;
        if (burst && m->storage.entries[at].group_index != copy->group_index) continue;
        uint8_t k = m->storage.entries[at].kind;
        if (k == FM_PB_RAW || k == FM_PB_JPEG_RAW) return at;
    }
    return FM_PB_NONE;
}

/* The frame goes to the camera's own screen instead of a page view. A RAW
 * handoff needs a frame with a RAW component (or a group with the RAW it was developed from);
 * a JPEG-only frame asks for nothing, as the stock screen has nothing to work on. */
static int start_handoff(struct FM_PlaybackModel *m, uint16_t e, uint8_t kind)
{
    if (!live(m, e)) return 0;
    uint8_t entry_kind = m->storage.entries[e].kind;
    uint16_t target = e;
    if (kind == FM_PB_HANDOFF_RAW) {
        target = FM_Playback_rawTarget(m, e);
        if (target == FM_PB_NONE) return 0;
    }
    /* Stock's CROP and RESIZE work on a JPEG; on a RAW-only frame they do nothing. */
    if ((kind == FM_PB_HANDOFF_CROP || kind == FM_PB_HANDOFF_RESIZE) &&
        (entry_kind == FM_PB_RAW || entry_kind == FM_PB_MOVIE)) return 0;
    m->handoff_source = e;
    m->handoff_entry = target;
    m->handoff_kind = kind;
    return 1;
}

static uint8_t row_handoff(enum FM_PlaybackRowAction action)
{
    switch (action) {
    case FM_PB_ROW_HANDOFF_RAW: return FM_PB_HANDOFF_RAW;
    case FM_PB_ROW_HANDOFF_CROP: return FM_PB_HANDOFF_CROP;
    case FM_PB_ROW_HANDOFF_RESIZE: return FM_PB_HANDOFF_RESIZE;
    case FM_PB_ROW_HANDOFF_MENU: return FM_PB_HANDOFF_MENU;
    default: return FM_PB_HANDOFF_NONE;
    }
}

/* Q is the camera's RAW CONVERSION key wherever a frame is chosen: a frame
 * with a RAW goes to the stock screen, one without says so. Without the
 * handoff the key keeps opening the page's own menus. */
static int raw_key(struct FM_PlaybackModel *m, uint16_t e)
{
    if (!FM_Playback_can(m, FM_PB_CAN_HANDOFF_RAW)) return 0;
    if (!start_handoff(m, e, FM_PB_HANDOFF_RAW) && live(m, e)) m->notice = FM_PB_NOTICE_NO_RAW;
    return 1;
}

int FM_Playback_takeHandoff(struct FM_PlaybackModel *m, uint16_t *entry, uint8_t *kind)
{
    if (!m->handoff_kind) return 0;
    if (entry) *entry = m->handoff_entry;
    if (kind) *kind = m->handoff_kind;
    m->handoff_entry = FM_PB_NONE;
    m->handoff_source = FM_PB_NONE;
    m->handoff_kind = FM_PB_HANDOFF_NONE;
    return 1;
}

int FM_Playback_canPlay(const struct FM_PlaybackModel *m)
{
    return live(m, m->entry) && m->storage.entries[m->entry].kind == FM_PB_MOVIE &&
        FM_Playback_can(m, FM_PB_CAN_PLAY_MOVIE);
}

static int movie_start(struct FM_PlaybackModel *m, uint16_t e)
{
    if (!FM_Playback_canPlay(m) || !start_handoff(m, e, FM_PB_HANDOFF_MOVIE)) return 0;
    m->movie = (struct FM_PlaybackMovie){.state = FM_PB_MOVIE_OPENING};
    m->info = m->histogram = 0;
    return 1;
}

static int movie_key(struct FM_PlaybackModel *m, enum FM_PlaybackKey key)
{
    struct FM_PlaybackMovie *movie = &m->movie;
    if (key == FM_PB_DOWN || key == FM_PB_BACK) movie->command = FM_PB_MOVIE_STOP;
    else if ((key == FM_PB_UP || key == FM_PB_OK) && movie->command != FM_PB_MOVIE_STOP &&
             (movie->state == FM_PB_MOVIE_PLAYING || movie->state == FM_PB_MOVIE_PAUSED ||
              movie->state == FM_PB_MOVIE_FORWARD || movie->state == FM_PB_MOVIE_REWIND))
        movie->command = FM_PB_MOVIE_TOGGLE;
    else return 0;
    return 1;
}

enum FM_PlaybackMovieCommand FM_Playback_takeMovieCommand(struct FM_PlaybackModel *m)
{
    const uint8_t command = m->movie.command;
    m->movie.command = FM_PB_MOVIE_NO_COMMAND;
    return (enum FM_PlaybackMovieCommand)command;
}

int FM_Playback_movieReport(struct FM_PlaybackModel *m, enum FM_PlaybackMovieState state,
                            uint32_t at_ms, uint32_t length_ms)
{
    struct FM_PlaybackMovie *movie = &m->movie;
    if (length_ms && at_ms > length_ms) at_ms = length_ms;
    const int changed = movie->state != state || movie->length_ms != length_ms ||
        movie->at_ms / 1000u != at_ms / 1000u;
    if (state == FM_PB_MOVIE_OFF) *movie = (struct FM_PlaybackMovie){0};
    else {
        movie->state = (uint8_t)state;
        movie->at_ms = at_ms;
        movie->length_ms = length_ms;
    }
    if (changed) ++m->revision;
    return changed;
}

static void open_actions(struct FM_PlaybackModel *m, uint16_t e, uint8_t from)
{
    uint16_t g = group_of(m, e);
    if (g == FM_PB_NONE || m->storage.groups[g].count < 2) return;
    m->action_entry = e;
    m->action_group = g;
    m->actions_back = from;
    m->view = FM_PB_ACTIONS;
}

static void open_erase(struct FM_PlaybackModel *m, uint16_t e, uint16_t group)
{
    if (!FM_Playback_can(m, FM_PB_CAN_ERASE) &&
        !(live(m, e) && m->storage.entries[e].kind == FM_PB_JPEG_RAW &&
          (m->engine->capabilities & (FM_PB_CAN_ERASE_JPEG | FM_PB_CAN_ERASE_RAW)))) return;
    if (!live(m, e) && group == FM_PB_NONE && m->view != FM_PB_LIBRARY) return;
    m->erase_entry = e;
    if (live(m, e) && m->view == FM_PB_SINGLE) m->library_item = FM_Playback_library_item_for(m, e);
    m->erase_group = group;
    m->erase_back = m->view;
    m->view = FM_PB_ERASE_VIEW;
}

/* Opening it again keeps the view to go back to: a dialog that leads back to
 * itself never closes. */
static void open_purge(struct FM_PlaybackModel *m)
{
    if (m->view == FM_PB_PURGE) return;
    m->purge_back = m->view;
    m->view = FM_PB_PURGE;
}

static uint16_t clamp_pan(int value, unsigned zoom);
static unsigned zoom_scale(const struct FM_PlaybackModel *m);

/* Compare opened from the zoom view shows both photos where the zoom was: its
 * nearest level (a pinch can stop between them) and the same centre, linked. */
static void compare_from_zoom(struct FM_PlaybackModel *m)
{
    const unsigned scale = zoom_scale(m);
    m->compare.zoom = scale < 362u ? 1 : scale < 724u ? 2 : scale < 1448u ? 4 : 8;
    m->compare.pan[0] = m->compare.pan[1] = (struct FM_PlaybackPan){
        clamp_pan(m->pan.x, m->compare.zoom), clamp_pan(m->pan.y, m->compare.zoom)};
}

static int open_compare(struct FM_PlaybackModel *m, uint16_t e, int picks)
{
    if (!live(m, e)) return 0;
    uint16_t g = group_of(m, e), a = FM_PB_NONE, b = FM_PB_NONE;
    if (g != FM_PB_NONE) {
        const struct FM_PlaybackGroup *group = &m->storage.groups[g];
        if (!picks) {
            a = group->cover;
            if (e != a) b = e;
            else if (group->count > 1)
                b = m->storage.next[a] != FM_PB_NONE ? m->storage.next[a] : group->first;
        } else {
            for (uint16_t i = group->first; i != FM_PB_NONE; i = m->storage.next[i]) {
                if (!(m->storage.entries[i].flags & FM_PB_PICK)) continue;
                if (a == FM_PB_NONE) a = i;
                else {
                    b = i;
                    break;
                }
            }
        }
    } else if (!picks && m->items > 1) {
        /* After the last library item, step back to the previous one (no wrap). */
        int i = FM_Playback_library_item_for(m, e);
        a = e;
        b = m->storage.items[i + 1 < m->items ? i + 1 : i - 1].entry;
    }
    if (a == FM_PB_NONE || b == FM_PB_NONE) {
        m->notice = FM_PB_NOTICE_PICK_TWO;
        return 0;
    }
    m->compare = (struct FM_PlaybackCompare){
        .entry = {a, b}, .group = g, .pan = {{32768, 32768}, {32768, 32768}},
        .zoom = 1, .linked = 1, .active = 1, .picks_only = picks,
    };
    m->compare_back = m->view;
    if (m->view == FM_PB_ZOOM_VIEW) compare_from_zoom(m);
    m->view = FM_PB_COMPARE;
    if (!picks && !m->compare_hinted) {
        m->compare_hinted = 1;
        m->notice = FM_PB_NOTICE_HOLD_AEL;
    }
    return 1;
}

static void open_zoom(struct FM_PlaybackModel *m, uint8_t zoom)
{
    if (!live(m, m->entry) || m->storage.entries[m->entry].kind == FM_PB_MOVIE) return;
    m->zoom = zoom;
    m->pan = (struct FM_PlaybackPan){32768, 32768};
    m->view = FM_PB_ZOOM_VIEW;
}

static void flip_pick(struct FM_PlaybackModel *m, uint16_t e)
{
    if (!live(m, e)) return;
    struct FM_PlaybackEntry *entry = &m->storage.entries[e];
    if (m->view == FM_PB_LIBRARY && m->library_tab == FM_PB_LIBRARY_PICKS &&
        (entry->flags & FM_PB_PICK))
        entry->flags |= FM_PB_PICK_HELD;
    entry->flags ^= FM_PB_PICK;
    if (entry->flags & FM_PB_PICK) entry->flags &= ~FM_PB_REJECT;
    marks_remember(m, entry);
    uint16_t previous = selected(m);
    FM_Playback_rebuild(m);
    if (m->view == FM_PB_LIBRARY && m->library_tab == FM_PB_LIBRARY_ALL)
        m->library_item = FM_Playback_library_item_for(m, previous);
}

static void flip_reject(struct FM_PlaybackModel *m, uint16_t e)
{
    if (!live(m, e)) return;
    struct FM_PlaybackEntry *entry = &m->storage.entries[e];
    if (entry->flags & FM_PB_PROTECTED) {
        m->notice = FM_PB_NOTICE_PROTECTED;
        return;
    }
    entry->flags ^= FM_PB_REJECT;
    if (entry->flags & FM_PB_REJECT) {
        if (m->view == FM_PB_LIBRARY && m->library_tab == FM_PB_LIBRARY_PICKS &&
            (entry->flags & FM_PB_PICK))
            entry->flags |= FM_PB_PICK_HELD;
        entry->flags &= ~FM_PB_PICK;
    }
    marks_remember(m, entry);
    uint16_t previous = selected(m);
    FM_Playback_rebuild(m);
    if (m->view == FM_PB_LIBRARY && m->library_tab == FM_PB_LIBRARY_ALL)
        m->library_item = FM_Playback_library_item_for(m, previous);
}

static void set_key(struct FM_PlaybackModel *m, uint16_t e)
{
    uint16_t g = group_of(m, e);
    if (g == FM_PB_NONE) return;
    for (uint16_t i = m->storage.groups[g].first; i != FM_PB_NONE; i = m->storage.next[i])
        m->storage.entries[i].flags &= ~FM_PB_KEY;
    m->storage.entries[e].flags |= FM_PB_KEY;
    FM_Playback_rebuild(m);
}

static int wrap(int index, int delta, int count)
{
    int r = (index + delta) % count;
    return r < 0 ? r + count : r;
}

/* A reject opened from the rejects view steps through the rejects only. From a
 * frame whose mark was just taken off, the next one is the reject now in its place. */
static uint16_t reviewed_neighbour(const struct FM_PlaybackModel *m, int delta)
{
    if (!m->rejects) return FM_PB_NONE;
    if (FM_Playback_reject_entry(m, m->reject_item) != m->entry && delta > 0) delta = 0;
    return FM_Playback_reject_entry(m, wrap(m->reject_item, delta, m->rejects));
}

uint16_t FM_Playback_neighbour(const struct FM_PlaybackModel *m, int delta)
{
    if (!m->items || m->entry >= m->count) return FM_PB_NONE;
    if (m->reviewing) return reviewed_neighbour(m, delta);
    if (m->group >= m->groups)
        return m->storage.items[wrap(FM_Playback_library_item_for(m, m->entry), delta, m->items)].entry;
    int index = frame_index(m, m->group, m->entry) + delta;
    if (index < 0 || index >= (int)m->storage.groups[m->group].count) return FM_PB_NONE;
    return FM_Playback_group_entry(m, m->group, index);
}

static void step(struct FM_PlaybackModel *m, int delta, int wrap_group)
{
    if (!m->items) return;
    if (m->reviewing) {
        const uint16_t next = reviewed_neighbour(m, delta);
        if (next == FM_PB_NONE) return;
        m->entry = next;
        for (uint16_t i = 0; i < m->rejects; ++i)
            if (FM_Playback_reject_entry(m, i) == next) m->reject_item = i;
        return;
    }
    if (m->group >= m->groups) {
        int i = FM_Playback_library_item_for(m, m->entry);
        m->entry = m->storage.items[wrap(i, delta, m->items)].entry;
        return;
    }
    int index = frame_index(m, m->group, m->entry);
    int count = m->storage.groups[m->group].count;
    if (wrap_group) index = wrap(index, delta, count);
    else {
        index += delta;
        if (index < 0 || index >= count) {
            m->notice = index < 0 ? FM_PB_NOTICE_FIRST : FM_PB_NOTICE_LAST;
            return;
        }
    }
    m->entry = FM_Playback_group_entry(m, m->group, index);
}

static uint16_t clamp_pan(int value, unsigned zoom)
{
    unsigned size = 65535u / zoom, margin = size / 2;
    unsigned right = 65535u - size + margin;
    if (value < (int)margin) return margin;
    if (value > (int)right) return right;
    return value;
}

struct FM_PlaybackWindow FM_Playback_window(struct FM_PlaybackPan pan, uint8_t zoom)
{
    if (zoom <= 1) return (struct FM_PlaybackWindow){0, 0, 65535, 65535};
    uint16_t size = 65535u / zoom;
    return (struct FM_PlaybackWindow){clamp_pan(pan.x, zoom) - size / 2,
                                      clamp_pan(pan.y, zoom) - size / 2, size, size};
}

/* The window's two sides in 65536ths of the photo, at 256 = the photo fills the
 * screen; more than the photo where bars are left. */
static void zoom_span(const struct FM_PlaybackModel *m, unsigned scale, unsigned *x, unsigned *y)
{
    const unsigned span = 65535u * 256u / (scale ? scale : 256u);
    *x = *y = span;
    if (m->entry >= m->count || !m->screen_width || !m->screen_height) return;
    const struct FM_PlaybackEntry *e = &m->storage.entries[m->entry];
    const float across = (float)e->width * m->screen_height, down = (float)e->height * m->screen_width;
    if (across < 1 || down < 1) return;
    if (across > down) *x = (unsigned)((float)span * down / across);
    else if (down > across) *y = (unsigned)((float)span * across / down);
}

static uint16_t clamp_span(int value, unsigned span)
{
    if (span >= 65535u) return 32767u;
    const int margin = (int)(span / 2u), far = 65535 - (int)span + margin;
    return (uint16_t)(value < margin ? margin : value > far ? far : value);
}

static unsigned zoom_scale(const struct FM_PlaybackModel *m)
{
    return m->zoom_scale ? m->zoom_scale : m->zoom > 1 ? m->zoom * 256u : FM_Playback_fitScale(m);
}

uint16_t FM_Playback_fitScale(const struct FM_PlaybackModel *m)
{
    unsigned x, y;
    zoom_span(m, 256u, &x, &y);
    const unsigned least = x < y ? x : y;
    const unsigned scale = (least * 256u + 32767u) / 65535u;
    return (uint16_t)(scale < 16u ? 16u : scale);
}

struct FM_PlaybackWindow FM_Playback_zoomWindow(const struct FM_PlaybackModel *m, uint8_t *bars)
{
    unsigned x, y;
    zoom_span(m, zoom_scale(m), &x, &y);
    if (bars) *bars = x > 65535u || y > 65535u;
    if (x > 65535u) x = 65535u;
    if (y > 65535u) y = 65535u;
    return (struct FM_PlaybackWindow){(uint16_t)(clamp_span(m->pan.x, x) - x / 2u),
                                      (uint16_t)(clamp_span(m->pan.y, y) - y / 2u),
                                      (uint16_t)x, (uint16_t)y};
}

void FM_Playback_zoomPan(struct FM_PlaybackModel *m, struct FM_PlaybackPan start, int dx, int dy)
{
    unsigned x, y;
    zoom_span(m, zoom_scale(m), &x, &y);
    const int width = m->screen_width ? m->screen_width : 720;
    const int height = m->screen_height ? m->screen_height : 480;
    m->pan.x = clamp_span((int)clamp_span(start.x, x) - (int)((float)dx * (float)x / width), x);
    m->pan.y = clamp_span((int)clamp_span(start.y, y) - (int)((float)dy * (float)y / height), y);
}

static void move_pan(struct FM_PlaybackPan *pan, unsigned zoom, enum FM_PlaybackKey key)
{
    int step = 16384 / zoom, x = pan->x, y = pan->y;
    if (key == FM_PB_LEFT) x -= step;
    if (key == FM_PB_RIGHT) x += step;
    if (key == FM_PB_UP) y -= step;
    if (key == FM_PB_DOWN) y += step;
    pan->x = clamp_pan(x, zoom);
    pan->y = clamp_pan(y, zoom);
}

int FM_Playback_zoomAt(struct FM_PlaybackModel *m, uint8_t zoom, uint16_t x, uint16_t y)
{
    if (!live(m, m->entry) || m->storage.entries[m->entry].kind == FM_PB_MOVIE) return 0;
    if (zoom < 2) zoom = 2;
    m->zoom = zoom;
    m->zoom_scale = 0;
    m->pan = (struct FM_PlaybackPan){x, y};
    FM_Playback_zoomPan(m, m->pan, 0, 0);
    m->view = FM_PB_ZOOM_VIEW;
    ++m->revision;
    return 1;
}

/* The screen drag of a window of `span` 65536ths: the window's top-left
 * corner, the finger's translation taken out of it. */
static void drag_window(struct FM_PlaybackPan start, unsigned zoom, int dx, int dy,
                        uint16_t screen_width, uint16_t screen_height, struct FM_PlaybackPan *pan)
{
    unsigned span = 65535u / zoom;
    int half = (int)(span / 2);
    int x = (int)clamp_pan(start.x, zoom) - half;
    int y = (int)clamp_pan(start.y, zoom) - half;
    if (screen_width) x -= dx * (int)span / (int)screen_width;
    if (screen_height) y -= dy * (int)span / (int)screen_height;
    pan->x = clamp_pan(x + half, zoom);
    pan->y = clamp_pan(y + half, zoom);
}

int FM_Playback_drag(struct FM_PlaybackModel *m, uint16_t start_x, uint16_t start_y,
                     int dx, int dy, uint16_t screen_width, uint16_t screen_height)
{
    if (m->view != FM_PB_ZOOM_VIEW || m->zoom <= 1 || !screen_width || !screen_height) return 0;
    if (m->screen_width)
        FM_Playback_zoomPan(m, (struct FM_PlaybackPan){start_x, start_y}, dx, dy);
    else
        drag_window((struct FM_PlaybackPan){start_x, start_y}, m->zoom, dx, dy,
                    screen_width, screen_height, &m->pan);
    ++m->revision;
    return 1;
}

int FM_Playback_compareDrag(struct FM_PlaybackModel *m, uint16_t start_x, uint16_t start_y,
                            int dx, int dy, uint16_t screen_width, uint16_t screen_height)
{
    struct FM_PlaybackCompare *c = &m->compare;
    if (m->view != FM_PB_COMPARE || c->zoom <= 1 || !screen_width || !screen_height) return 0;
    drag_window((struct FM_PlaybackPan){start_x, start_y}, c->zoom, dx, dy,
                screen_width, screen_height, &c->pan[c->linked ? 0 : c->active]);
    ++m->revision;
    return 1;
}

static void compare_step(struct FM_PlaybackModel *m, int delta)
{
    struct FM_PlaybackCompare *c = &m->compare;
    uint16_t e = c->entry[c->active], other = c->entry[!c->active];
    uint16_t count = c->group < m->groups ? m->storage.groups[c->group].count : m->items;
    if (count < 2) return;
    int i = c->group < m->groups ? frame_index(m, c->group, e) : FM_Playback_library_item_for(m, e);
    for (uint16_t n = 0; n < count; ++n) {
        i = wrap(i, delta, count);
        uint16_t at = c->group < m->groups ? FM_Playback_group_entry(m, c->group, i) :
            m->storage.items[i].entry;
        if (at != other && (!c->picks_only || (m->storage.entries[at].flags & FM_PB_PICK))) {
            c->entry[c->active] = at;
            break;
        }
    }
}

/* OK in compare promotes the candidate to reference: the next frame after
 * it in the stepping set becomes the candidate (wrapping, skipping the new
 * reference and non-picks when picks_only), or the old reference on a swap.
 * Only m->compare changes. */
static void compare_promote(struct FM_PlaybackModel *m)
{
    struct FM_PlaybackCompare *c = &m->compare;
    uint16_t old = c->entry[0], cand = c->entry[1], next = FM_PB_NONE;
    if (!live(m, old) || !live(m, cand)) return;
    c->entry[0] = cand;
    uint16_t count = c->group < m->groups ? m->storage.groups[c->group].count : m->items;
    if (count > 1) {
        int i = c->group < m->groups ? frame_index(m, c->group, cand) :
            FM_Playback_library_item_for(m, cand);
        for (uint16_t n = 1; n < count; ++n) {
            i = wrap(i, 1, count);
            uint16_t at = c->group < m->groups ? FM_Playback_group_entry(m, c->group, i) :
                m->storage.items[i].entry;
            if (at == cand) continue;
            if (c->picks_only && !(m->storage.entries[at].flags & FM_PB_PICK)) continue;
            next = at;
            break;
        }
    }
    c->entry[1] = next != FM_PB_NONE ? next : old;
    c->active = 1;
    if (!c->linked) c->pan[0] = c->pan[1];
}

static int compare_key(struct FM_PlaybackModel *m, enum FM_PlaybackKey key)
{
    struct FM_PlaybackCompare *c = &m->compare;
    if (key == FM_PB_BACK) m->view = m->compare_back;
    else if (key == FM_PB_OK) compare_promote(m);
    else if (key == FM_PB_AEL) {
        c->linked ^= 1;
        if (c->linked) c->pan[0] = c->pan[c->active];
        else c->pan[1] = c->pan[0];
    } else if (key == FM_PB_REAR_IN && c->zoom < 8) c->zoom *= 2;
    else if (key == FM_PB_REAR_OUT && c->zoom > 1) c->zoom /= 2;
    else if (key == FM_PB_REAR_PUSH) c->zoom = c->zoom == 8 ? 1 : 8;
    else if (key == FM_PB_FRONT_LEFT || key == FM_PB_FRONT_RIGHT ||
             (c->zoom == 1 && (key == FM_PB_LEFT || key == FM_PB_RIGHT)))
        compare_step(m, key == FM_PB_FRONT_LEFT || key == FM_PB_LEFT ? -1 : 1);
    else if (key <= FM_PB_RIGHT) move_pan(&c->pan[c->linked ? 0 : c->active], c->zoom, key);
    else return 0;
    return 1;
}

static void columns(struct FM_PlaybackModel *m, int delta)
{
    const uint8_t levels[] = {3, 4, 6, 9};
    unsigned i = 0;
    while (i + 1 < sizeof(levels) && levels[i] != m->columns) ++i;
    if ((delta > 0 && i + 1 == sizeof(levels)) || (delta < 0 && i == 0)) return;
    uint16_t e = selected(m);
    m->columns = levels[i + delta];
    FM_Playback_rebuild(m);
    if (m->library_tab == FM_PB_LIBRARY_ALL)
        m->library_item = FM_Playback_library_item_for(m, e);
}

/* Choose mode keeps the existing library/stack views and adds this state.
 * The reference frame stays fixed; the cursor picks the new candidate. */
static void choose_restore(struct FM_PlaybackModel *m)
{
    m->library_item = m->choose_item;
    m->library_tab = m->choose_tab;
    m->stack_group = m->choose_stack_group;
    m->stack_frame = m->choose_stack_frame;
    m->stack_back = m->choose_stack_back;
    m->setting_key = m->choose_setting_key;
    m->choose_active = 0;
}

static int open_choose(struct FM_PlaybackModel *m, uint16_t ref, uint8_t from)
{
    if (!live(m, ref)) return 0;
    m->choose_active = 1;
    m->choose_ref = ref;
    m->choose_back = from;
    m->choose_item = m->library_item;
    m->choose_tab = m->library_tab;
    m->choose_stack_group = m->stack_group;
    m->choose_stack_frame = m->stack_frame;
    m->choose_stack_back = m->stack_back;
    m->choose_setting_key = m->setting_key;
    m->setting_key = 0;
    m->library_tab = FM_PB_LIBRARY_ALL;
    m->library_item = FM_Playback_library_item_for(m, ref);
    m->view = FM_PB_LIBRARY;
    return 1;
}

static void choose_cancel(struct FM_PlaybackModel *m)
{
    uint8_t back = m->choose_back;
    choose_restore(m);
    m->view = back;
}

static void choose_pick(struct FM_PlaybackModel *m, uint16_t chosen)
{
    uint8_t back = m->choose_back;
    uint16_t ref = m->choose_ref, g = group_of(m, chosen);
    if (back == FM_PB_COMPARE) {
        m->compare.entry[1] = chosen;
        m->compare.group = g;
    } else {
        m->compare = (struct FM_PlaybackCompare){
            .entry = {ref, chosen}, .group = g,
            .pan = {{32768, 32768}, {32768, 32768}},
            .zoom = 1, .linked = 1, .active = 1, .picks_only = 0,
        };
        m->compare_back = back;
        if (back == FM_PB_ZOOM_VIEW) compare_from_zoom(m);
    }
    /* A candidate chosen anywhere is no longer bound by COMPARE PICKS. */
    m->compare.picks_only = 0;
    choose_restore(m);
    m->view = FM_PB_COMPARE;
}

static int choose_key(struct FM_PlaybackModel *m, enum FM_PlaybackKey key, uint16_t e)
{
    if (m->view == FM_PB_LIBRARY) {
        uint16_t g = active_group(m, e);
        if (key == FM_PB_OK) {
            if (g != FM_PB_NONE) {
                open_stack(m, g, FM_PB_NONE, FM_PB_LIBRARY);
                return 1;
            }
            if (!live(m, e)) return 1;
            if (e == m->choose_ref) {
                m->notice = FM_PB_NOTICE_CHOOSE_OTHER;
                return 1;
            }
            choose_pick(m, e);
            return 1;
        }
        if (key == FM_PB_BACK) {
            choose_cancel(m);
            return 1;
        }
        if (key == FM_PB_REAR_OUT) {
            columns(m, 1);
            return 1;
        }
        if (key == FM_PB_REAR_IN) {
            if (m->columns > m->settings.columns) columns(m, -1);
            return 1;
        }
        if (key <= FM_PB_RIGHT) return 0;
        return 1;
    }
    if (m->view == FM_PB_STACK) {
        if (key == FM_PB_OK) {
            if (!live(m, e)) return 1;
            if (e == m->choose_ref) {
                m->notice = FM_PB_NOTICE_CHOOSE_OTHER;
                return 1;
            }
            choose_pick(m, e);
            return 1;
        }
        if (key == FM_PB_BACK) {
            m->setting_key = 0;
            m->view = m->stack_back;
            return 1;
        }
        if (key <= FM_PB_RIGHT) return 0;
        return 1;
    }
    return 1;
}

static void grouped(struct FM_PlaybackModel *m, uint16_t e)
{
    m->settings.grouped ^= 1;
    m->group = FM_PB_NONE;
    FM_Playback_rebuild(m);
    m->library_item = FM_Playback_library_item_for(m, e);
}

static int single_key(struct FM_PlaybackModel *m, enum FM_PlaybackKey key, uint16_t e)
{
    uint16_t g = active_group(m, e);
    if (m->reviewing) {
        /* The rejects are not grouped here: the keys for a group do nothing. */
        if (key == FM_PB_BACK || key == FM_PB_REAR_OUT) {
            m->reviewing = 0;
            m->view = m->rejects ? FM_PB_REJECTS : m->reject_back;
            return 1;
        }
        if (key == FM_PB_FN || (key == FM_PB_UP && !FM_Playback_canPlay(m))) return 0;
        g = FM_PB_NONE;
    }
    if (key == FM_PB_BACK && m->group_back_library && m->group != FM_PB_NONE) {
        m->group_back_library = 0;
        m->group = FM_PB_NONE;
        m->info = 0;
        m->view = FM_PB_LIBRARY;
        return 1;
    }
    if (key == FM_PB_LEFT || key == FM_PB_RIGHT || key == FM_PB_FRONT_LEFT || key == FM_PB_FRONT_RIGHT)
        step(m, key == FM_PB_LEFT || key == FM_PB_FRONT_LEFT ? -1 : 1, 0);
    else if (key == FM_PB_UP && movie_start(m, e)) {}
    else if (key == FM_PB_UP && m->group != FM_PB_NONE) {
        m->group_back_library = 0;
        open_stack(m, m->group, e, FM_PB_SINGLE);
    }
    else if (key == FM_PB_UP && g != FM_PB_NONE) m->group = g;
    else if (key == FM_PB_UP) m->notice = FM_PB_NOTICE_NO_GROUP;
    else if ((key == FM_PB_DOWN || key == FM_PB_BACK) && m->group != FM_PB_NONE) {
        m->group_back_library = 0;
        m->group = FM_PB_NONE;
    }
    else if (key == FM_PB_DOWN && m->info != 2) m->histogram ^= 1;
    else if (key == FM_PB_BACK && m->histogram) m->histogram = 0;
    else if (key == FM_PB_BACK) {
        m->info = (m->info + 1) % 3;
        if (m->info == 1) m->histogram = 0;
    }
    else if (key == FM_PB_REAR_OUT && m->group != FM_PB_NONE) {
        m->group_back_library = 0;
        open_stack(m, m->group, e, FM_PB_SINGLE);
    }
    else if (key == FM_PB_REAR_OUT) open_library(m, e);
    else if (key == FM_PB_REAR_IN || key == FM_PB_REAR_PUSH)
        open_zoom(m, key == FM_PB_REAR_IN ? 2 : 8);
    else if (key == FM_PB_OK && m->info == 2)
        m->info_page = m->settings.info_style != FM_PB_INFO_COMPACT ?
            (m->info_page + 1) % FM_PB_INFO_PAGES :
            m->info_page == FM_PB_INFO_KEYS ? 0 : FM_PB_INFO_KEYS;
    else if (key == FM_PB_OK) open_quick(m, e);
    else if (key == FM_PB_Q && raw_key(m, e)) {}
    else if (key == FM_PB_Q && menu_group(m, e) != FM_PB_NONE) open_actions(m, e, FM_PB_SINGLE);
    else if (key == FM_PB_Q) open_quick(m, e);
    else if (key == FM_PB_AEL) open_compare(m, e, 0);
    else if (key == FM_PB_DELETE_HELD)
        open_erase(m, m->group == FM_PB_NONE && g != FM_PB_NONE ? FM_PB_NONE : e, g);
    else if (key == FM_PB_FN && m->group != FM_PB_NONE) set_key(m, e);
    else if (key == FM_PB_FN) grouped(m, e);
    else return 0;
    return 1;
}

static int grid_key(struct FM_PlaybackModel *m, enum FM_PlaybackKey key, uint16_t e)
{
    if (m->view == FM_PB_LIBRARY) {
        if (key == FM_PB_FRONT_LEFT || key == FM_PB_FRONT_RIGHT) {
            FM_Playback_library_tab(m, wrap(m->library_tab, key == FM_PB_FRONT_LEFT ? -1 : 1,
                                            FM_PB_LIBRARY_TABS));
            return 1;
        }
        if (m->library_tab == FM_PB_LIBRARY_DAYS) {
            if (key == FM_PB_OK) {
                uint16_t item = FM_Playback_library_item_on_day(m, m->library_day);
                if (item != FM_PB_NONE) {
                    m->library_item = item;
                    FM_Playback_library_tab(m, FM_PB_LIBRARY_ALL);
                }
            } else if (key == FM_PB_BACK || key == FM_PB_REAR_IN) m->view = FM_PB_SINGLE;
            else if (key == FM_PB_DELETE_HELD) open_erase(m, FM_PB_NONE, FM_PB_NONE);
            else return 0;
            return 1;
        }
        if (m->library_tab == FM_PB_LIBRARY_MENU) {
            if (key == FM_PB_BACK || key == FM_PB_REAR_IN) m->view = FM_PB_SINGLE;
            else if (key == FM_PB_DELETE_HELD) open_erase(m, FM_PB_NONE, FM_PB_NONE);
            else return 0;
            return 1;
        }
        int picks = m->library_tab == FM_PB_LIBRARY_PICKS;
        uint16_t g = picks ? FM_PB_NONE : active_group(m, e);
        if (key == FM_PB_OK && g != FM_PB_NONE) {
            if (m->settings.group_opens == FM_PB_GROUP_KEY_FRAME) open_group_cover(m, g);
            else open_stack(m, g, FM_PB_NONE, FM_PB_LIBRARY);
        }
        else if (key == FM_PB_OK && live(m, e)) {
            if (picks) release_held_picks(m);
            m->entry = e;
            m->group = FM_PB_NONE;
            m->info = 0;
            m->view = FM_PB_SINGLE;
        } else if (key == FM_PB_BACK || (key == FM_PB_REAR_IN && m->columns <= m->settings.columns)) {
            if (picks) release_held_picks(m);
            if (live(m, e)) m->entry = e;
            m->group = FM_PB_NONE;
            m->view = FM_PB_SINGLE;
        } else if (key == FM_PB_REAR_OUT || key == FM_PB_REAR_IN)
            columns(m, key == FM_PB_REAR_OUT ? 1 : -1);
        else if (key == FM_PB_Q && raw_key(m, e)) {}
        else if (key == FM_PB_Q && menu_group(m, e) != FM_PB_NONE) open_actions(m, e, FM_PB_LIBRARY);
        else if (key == FM_PB_Q) open_quick(m, e);
        else if (key == FM_PB_AEL) open_compare(m, e, 0);
        else if (key == FM_PB_DELETE_HELD) open_erase(m, g == FM_PB_NONE ? e : FM_PB_NONE, g);
        else if (key == FM_PB_FN && !picks) grouped(m, e);
        else return 0;
        return 1;
    }
    if (m->view == FM_PB_REJECTS) {
        if (key == FM_PB_BACK) m->view = m->reject_back;
        else if (key == FM_PB_Q || key == FM_PB_DELETE_HELD) open_purge(m);
        else if (key == FM_PB_OK && live(m, e)) {
            m->entry = e;
            m->group = FM_PB_NONE;
            m->reviewing = 1;
            m->info = 0;
            m->view = FM_PB_SINGLE;
        } else return 0;
        return 1;
    }
    if (m->setting_key && (key == FM_PB_OK || key == FM_PB_FN)) {
        set_key(m, e);
        m->setting_key = 0;
    } else if (key == FM_PB_OK || key == FM_PB_REAR_IN || key == FM_PB_REAR_PUSH) {
        m->entry = e;
        m->group = active_group(m, e);
        m->info = 0;
        m->view = FM_PB_SINGLE;
        if (key == FM_PB_REAR_PUSH) open_zoom(m, 8);
    } else if (key == FM_PB_REAR_OUT) open_library(m, e);
    else if (key == FM_PB_BACK) {
        m->setting_key = 0;
        m->view = m->stack_back;
    }
    else if (key == FM_PB_AEL) open_compare(m, e, 0);
    else if (key == FM_PB_Q && raw_key(m, e)) {}
    else if (key == FM_PB_Q) open_actions(m, e, FM_PB_STACK);
    else if (key == FM_PB_FN) set_key(m, e);
    else if (key == FM_PB_DELETE_HELD) open_erase(m, e, m->stack_group);
    else if (key == FM_PB_FRONT_LEFT || key == FM_PB_FRONT_RIGHT) {
        if (!m->groups) return 0;
        uint16_t g = m->stack_group;
        for (uint16_t i = 0; i < m->groups; ++i) {
            g = wrap(g, key == FM_PB_FRONT_LEFT ? -1 : 1, m->groups);
            if (active_group(m, m->storage.groups[g].first) == g) {
                open_stack(m, g, FM_PB_NONE, m->stack_back);
                break;
            }
        }
    } else return 0;
    return 1;
}

static int zoom_key(struct FM_PlaybackModel *m, enum FM_PlaybackKey key)
{
    if (key <= FM_PB_RIGHT && m->screen_width)
        /* A quarter of the screen. */
        FM_Playback_zoomPan(m, m->pan,
                            key == FM_PB_LEFT ? m->screen_width / 4 :
                            key == FM_PB_RIGHT ? -(m->screen_width / 4) : 0,
                            key == FM_PB_UP ? m->screen_height / 4 :
                            key == FM_PB_DOWN ? -(m->screen_height / 4) : 0);
    else if (key <= FM_PB_RIGHT) move_pan(&m->pan, m->zoom, key);
    else if (key == FM_PB_REAR_IN && m->zoom < 8) m->zoom *= 2;
    else if (key == FM_PB_REAR_OUT && m->zoom > 2) m->zoom /= 2;
    else if (key == FM_PB_REAR_OUT || key == FM_PB_REAR_PUSH || key == FM_PB_OK || key == FM_PB_BACK)
        m->view = FM_PB_SINGLE;
    else if (key == FM_PB_FRONT_LEFT || key == FM_PB_FRONT_RIGHT) {
        step(m, key == FM_PB_FRONT_LEFT ? -1 : 1, 1);
        if (!live(m, m->entry) || m->storage.entries[m->entry].kind == FM_PB_MOVIE) m->view = FM_PB_SINGLE;
    } else if (key == FM_PB_DELETE_HELD) open_erase(m, m->entry, FM_PB_NONE);
    else if (key == FM_PB_Q && raw_key(m, m->entry)) {}
    else if (key == FM_PB_AEL) open_compare(m, m->entry, 0);
    else if (key == FM_PB_FN && m->group != FM_PB_NONE) set_key(m, m->entry);
    else return 0;
    return 1;
}

static void start_job(struct FM_PlaybackModel *m, uint8_t kind, uint8_t value, uint8_t scope,
                      uint16_t entry, uint16_t group);

uint16_t FM_Playback_ratingCount(const struct FM_PlaybackModel *m)
{
    if (!m->rating.state) return 0;
    if (!m->rating.group) return 1;
    const uint16_t g = group_of(m, m->rating.entry);
    uint16_t n = 0;
    if (g == FM_PB_NONE) return 0;
    for (uint16_t i = m->storage.groups[g].first; i != FM_PB_NONE; i = m->storage.next[i])
        n += live(m, i) && !(m->storage.entries[i].flags & FM_PB_REJECT);
    return n;
}

/* The best rating among the strip's frames, as the group menu shows it. */
static uint8_t rating_now(const struct FM_PlaybackModel *m)
{
    uint8_t best = 0;
    const uint16_t g = group_of(m, m->rating.entry);
    if (!m->rating.group || g == FM_PB_NONE) return m->storage.entries[m->rating.entry].rating;
    for (uint16_t i = m->storage.groups[g].first; i != FM_PB_NONE; i = m->storage.next[i]) {
        const struct FM_PlaybackEntry *entry = &m->storage.entries[i];
        if (live(m, i) && !(entry->flags & FM_PB_REJECT) && entry->rating > best) best = entry->rating;
    }
    return best;
}

/* A closed group is rated as a whole, like the group menu's row does. */
static int rating_open(struct FM_PlaybackModel *m, uint16_t e)
{
    const int single = m->view == FM_PB_SINGLE;
    /* The zoom rates the frame it shows, as the single view does, without its
     * group (owner, 2026-12-18: "af-l hold to rate should also work in zoom"). */
    if (!single && m->view != FM_PB_STACK && m->view != FM_PB_ZOOM_VIEW &&
        !(m->view == FM_PB_LIBRARY && m->library_tab <= FM_PB_LIBRARY_PICKS)) return 0;
    if (!live(m, e) || !FM_Playback_can(m, FM_PB_CAN_RATE)) return 0;
    m->rating = (struct FM_PlaybackRating){.entry = e, .state = FM_PB_RATING_HELD};
    m->rating.group = active_group(m, e) != FM_PB_NONE &&
        ((single && m->group == FM_PB_NONE) ||
         (m->view == FM_PB_LIBRARY && m->library_tab == FM_PB_LIBRARY_ALL));
    if (!FM_Playback_ratingCount(m)) m->rating.group = 0; /* all rejects: the cover alone */
    m->rating.value = rating_now(m);
    return 1;
}

static void rating_save(struct FM_PlaybackModel *m)
{
    const struct FM_PlaybackRating r = m->rating;
    m->rating.state = FM_PB_RATING_OFF;
    /* A group's frames can differ though the best one has the value already. */
    if (r.turned && live(m, r.entry) &&
        (r.group || r.value != m->storage.entries[r.entry].rating))
        start_job(m, FM_PB_RATE, r.value, r.group ? JOB_GROUP_KEPT : JOB_ONE, r.entry,
                  r.group ? group_of(m, r.entry) : FM_PB_NONE);
}

int FM_Playback_ratingSet(struct FM_PlaybackModel *m, uint8_t stars)
{
    if (!m->rating.state || stars > 5) return 0;
    m->rating.turned = 1;
    m->rating.value = stars;
    ++m->revision;
    return 1;
}

/* Every key is the strip's while it is up. */
static void rating_key(struct FM_PlaybackModel *m, enum FM_PlaybackKey key)
{
    struct FM_PlaybackRating *r = &m->rating;
    if (key == FM_PB_LEFT || key == FM_PB_FRONT_LEFT || key == FM_PB_REAR_OUT) {
        (void)FM_Playback_ratingSet(m, r->value ? r->value - 1 : 0);
    } else if (key == FM_PB_RIGHT || key == FM_PB_FRONT_RIGHT || key == FM_PB_REAR_IN)
        (void)FM_Playback_ratingSet(m, r->value < 5 ? r->value + 1 : 5);
    else if (key == FM_PB_BACK || key == FM_PB_PLAY) r->state = FM_PB_RATING_OFF;
    else if (key == FM_PB_OK) rating_save(m);
    else if (key == FM_PB_AFL_HELD) r->state = FM_PB_RATING_HELD;
    else if (key == FM_PB_AFL_UP && r->state == FM_PB_RATING_HELD) {
        if (r->turned) rating_save(m);
        else r->state = FM_PB_RATING_OPEN;
    }
}

static int navigate(struct FM_PlaybackModel *m, enum FM_PlaybackKey key)
{
    uint16_t e = selected(m);
    if (m->choose_active) return choose_key(m, key, e);
    if (key == FM_PB_AFL_HELD) {
        if (rating_open(m, e)) return 1;
        key = FM_PB_AFL; /* no strip here: a long press picks like a short one */
    }
    if (key == FM_PB_AEL_HELD) {
        if (m->view == FM_PB_SINGLE || m->view == FM_PB_ZOOM_VIEW || m->view == FM_PB_STACK ||
            m->view == FM_PB_COMPARE ||
            (m->view == FM_PB_LIBRARY && m->library_tab <= FM_PB_LIBRARY_PICKS)) {
            uint16_t ref = m->view == FM_PB_COMPARE ? m->compare.entry[0] : e;
            (void)open_choose(m, ref, m->view);
        }
        return 1;
    }
    if (key == FM_PB_PLAY) {
        if (m->library_tab == FM_PB_LIBRARY_PICKS) release_held_picks(m);
        m->group_back_library = 0;
        m->reviewing = 0;
        m->view = FM_PB_SINGLE;
        m->group = FM_PB_NONE;
        m->info = 0;
        if (m->items) m->entry = m->storage.items[m->settings.newest_top ? 0 : m->items - 1].entry;
        return 1;
    }
    if (key == FM_PB_AFL && (m->view <= FM_PB_ACTIONS || m->view == FM_PB_REJECTS)) {
        uint16_t g = active_group(m, e);
        if (m->view == FM_PB_SINGLE && !m->reviewing && m->group == FM_PB_NONE && g != FM_PB_NONE)
            m->group = g;
        else
            flip_pick(m, e);
        return 1;
    }
    if (key == FM_PB_DELETE && (m->view <= FM_PB_COMPARE || m->view == FM_PB_REJECTS)) {
        uint16_t g = active_group(m, e);
        if (m->view == FM_PB_SINGLE && !m->reviewing && m->group == FM_PB_NONE && g != FM_PB_NONE)
            m->group = g;
        else
            flip_reject(m, e);
        return 1;
    }
    switch (m->view) {
    case FM_PB_SINGLE: return single_key(m, key, e);
    case FM_PB_ZOOM_VIEW: return zoom_key(m, key);
    case FM_PB_LIBRARY:
    case FM_PB_STACK:
    case FM_PB_REJECTS: return grid_key(m, key, e);
    case FM_PB_COMPARE:
        if (key == FM_PB_DELETE_HELD) open_erase(m, e, m->compare.group);
        else if (key == FM_PB_FN) set_key(m, e);
        else if (key == FM_PB_Q) return raw_key(m, e);
        else return compare_key(m, key);
        return 1;
    case FM_PB_QUICK:
        if (key == FM_PB_BACK) m->view = m->quick_back;
        else if (key == FM_PB_FRONT_LEFT || key == FM_PB_FRONT_RIGHT ||
                 (key == FM_PB_Q && !FM_Playback_can(m, FM_PB_CAN_HANDOFF_RAW)))
            open_actions(m, e, m->quick_back);
        else if (key == FM_PB_Q) return raw_key(m, e);
        else return 0;
        return 1;
    case FM_PB_ACTIONS:
        if (key == FM_PB_BACK) m->view = m->actions_back;
        else if (key == FM_PB_FRONT_LEFT || key == FM_PB_FRONT_RIGHT ||
                 (key == FM_PB_Q && !FM_Playback_can(m, FM_PB_CAN_HANDOFF_RAW))) {
            m->quick_back = m->actions_back;
            m->view = FM_PB_QUICK;
        } else if (key == FM_PB_Q) {
            uint16_t g = active_group(m, e);
            uint16_t target = g != FM_PB_NONE ? m->storage.groups[g].cover : e;
            return raw_key(m, target);
        } else return 0;
        return 1;
    case FM_PB_SLOT:
        if (key != FM_PB_BACK && key != FM_PB_LEFT) return 0;
        m->view = m->slot_back;
        return 1;
    case FM_PB_ERASE_VIEW:
        if (key != FM_PB_BACK && key != FM_PB_LEFT && key != FM_PB_DELETE && key != FM_PB_DELETE_HELD) return 0;
        m->view = m->erase_back;
        return 1;
    case FM_PB_PICKER:
        if (key != FM_PB_BACK && key != FM_PB_LEFT) return 0;
        m->view = FM_PB_LIBRARY;
        return 1;
    case FM_PB_PURGE:
        if (key != FM_PB_BACK && key != FM_PB_LEFT && key != FM_PB_DELETE) return 0;
        m->view = m->purge_back;
        return 1;
    }
    return 0;
}

static void repair_compare(struct FM_PlaybackModel *m)
{
    struct FM_PlaybackCompare *c = &m->compare;
    uint16_t old_group = c->group;
    if (old_group != FM_PB_NONE) {
        if (live(m, c->entry[1])) c->group = group_of(m, c->entry[1]);
        else c->group = old_group;
    }
    for (unsigned i = 0; i < 2; ++i) {
        uint16_t e = c->entry[i], other = c->entry[!i];
        int valid = live(m, e) && e != other &&
            (!c->picks_only || (m->storage.entries[e].flags & FM_PB_PICK));
        if (valid && i == 1 && c->group != FM_PB_NONE)
            valid = group_of(m, e) == c->group;
        if (valid) continue;
        c->entry[i] = FM_PB_NONE;
        uint16_t count = c->group == FM_PB_NONE ? m->items : m->storage.groups[c->group].count;
        for (uint16_t j = 0; j < count; ++j) {
            uint16_t next = c->group == FM_PB_NONE ? m->storage.items[j].entry :
                FM_Playback_group_entry(m, c->group, j);
            if (next != other && live(m, next) &&
                (!c->picks_only || (m->storage.entries[next].flags & FM_PB_PICK))) {
                c->entry[i] = next;
                break;
            }
        }
    }
}

static uint8_t valid_view(const struct FM_PlaybackModel *m, uint8_t view)
{
    /* A modal's backdrop is part of the view state too. Unwrap invalid
     * destinations until both the foreground and its return path are safe. */
    for (unsigned i = 0; i <= FM_PB_PICKER; ++i) {
        switch (view) {
        case FM_PB_COMPARE: {
            const struct FM_PlaybackCompare *c = &m->compare;
            uint16_t a = c->entry[0], b = c->entry[1];
            if (live(m, a) && live(m, b) && a != b &&
                (!c->picks_only ||
                 ((m->storage.entries[a].flags & FM_PB_PICK) &&
                  (m->storage.entries[b].flags & FM_PB_PICK))) &&
                (c->group == FM_PB_NONE || group_of(m, b) == c->group))
                return view;
            view = m->compare_back;
            break;
        }
        case FM_PB_STACK: return m->stack_group != FM_PB_NONE ? view : FM_PB_LIBRARY;
        case FM_PB_QUICK:
            if (live(m, m->action_entry)) return view;
            view = m->quick_back;
            break;
        case FM_PB_ACTIONS:
            if (m->action_group != FM_PB_NONE && m->storage.groups[m->action_group].count > 1) return view;
            view = m->actions_back;
            break;
        case FM_PB_SLOT:
            if (live(m, m->slot_entry)) return view;
            view = m->slot_back;
            break;
        case FM_PB_ERASE_VIEW:
            if (live(m, m->erase_entry) || m->erase_group != FM_PB_NONE || m->rejects) return view;
            view = m->erase_back;
            break;
        case FM_PB_PURGE:
            if (m->rejects) return view;
            view = m->purge_back;
            break;
        case FM_PB_REJECTS: return m->rejects ? view : FM_PB_LIBRARY;
        case FM_PB_ZOOM_VIEW:
            return live(m, m->entry) && m->storage.entries[m->entry].kind != FM_PB_MOVIE ? view : FM_PB_SINGLE;
        default: return view;
        }
    }
    return FM_PB_LIBRARY;
}

void FM_Playback_revalidate(struct FM_PlaybackModel *m)
{
    if (m->choose_active && !live(m, m->choose_ref)) {
        uint8_t back = m->choose_back;
        choose_restore(m);
        m->view = back;
    }
    int had_entry = m->entry != FM_PB_NONE;
    if (m->library_item >= m->items) m->library_item = m->items ? m->items - 1 : 0;
    unsigned picks = FM_Playback_pick_count(m, 1);
    if (m->picks_item >= picks) m->picks_item = picks ? picks - 1 : 0;
    if (m->reject_item >= m->rejects) m->reject_item = m->rejects ? m->rejects - 1 : 0;
    if (m->reviewing && !live(m, m->entry)) {
        m->entry = FM_Playback_reject_entry(m, m->reject_item);
        if (m->entry == FM_PB_NONE) m->reviewing = 0;
    }
    if (!live(m, m->entry)) {
        m->entry = m->items ? m->storage.items[m->library_item].entry : FM_PB_NONE;
        if (m->view == FM_PB_ZOOM_VIEW) m->view = FM_PB_SINGLE;
        m->group = FM_PB_NONE;
    }
    if (m->group != FM_PB_NONE) m->group = active_group(m, m->entry);
    m->stack_group = active_group(m, m->stack_frame);
    if (m->stack_group == FM_PB_NONE) {
        m->stack_frame = FM_PB_NONE;
        m->setting_key = 0;
    }
    if (!live(m, m->action_entry)) m->action_entry = FM_PB_NONE;
    m->action_group = group_of(m, m->action_entry);
    if (m->handoff_kind && !live(m, m->handoff_entry)) {
        m->handoff_entry = FM_PB_NONE;
        m->handoff_source = FM_PB_NONE;
        m->handoff_kind = FM_PB_HANDOFF_NONE;
    }
    if (!live(m, m->slot_entry)) m->slot_entry = FM_PB_NONE;
    if (!live(m, m->erase_entry)) m->erase_entry = FM_PB_NONE;
    if (m->erase_group != FM_PB_NONE) {
        if (m->erase_entry != FM_PB_NONE)
            m->erase_group = group_of(m, m->erase_entry);
        else if (m->erase_group >= m->groups || m->storage.groups[m->erase_group].count == 0)
            m->erase_group = FM_PB_NONE;
    }
    if (m->rating.state && !FM_Playback_ratingCount(m)) m->rating.group = 0;
    if (m->rating.state && !live(m, m->rating.entry)) m->rating.state = FM_PB_RATING_OFF;
    if (m->view == FM_PB_COMPARE || m->erase_back == FM_PB_COMPARE)
        repair_compare(m);
    else {
        for (unsigned i = 0; i < 2; ++i)
            if (!live(m, m->compare.entry[i])) m->compare.entry[i] = FM_PB_NONE;
        if (m->compare.group != FM_PB_NONE) m->compare.group = group_of(m, m->compare.entry[1]);
    }

    m->stack_back = valid_view(m, m->stack_back);
    m->actions_back = valid_view(m, m->actions_back);
    m->quick_back = valid_view(m, m->quick_back);
    m->compare_back = valid_view(m, m->compare_back);
    m->erase_back = valid_view(m, m->erase_back);
    m->reject_back = valid_view(m, m->reject_back);
    m->purge_back = valid_view(m, m->purge_back);
    m->slot_back = valid_view(m, m->slot_back);
    if (m->group == FM_PB_NONE) m->group_back_library = 0;
    m->view = m->items || m->view == FM_PB_PICKER ? valid_view(m, m->view) : FM_PB_LIBRARY;
    if (!m->items) {
        m->info = m->info_page = m->histogram = m->strip = m->zoom = 0;
        if (had_entry) m->library_tab = FM_PB_LIBRARY_ALL;
    }
}

/* Stack a group the user took apart, with the shown frame inside it. */
static void stack_again(struct FM_PlaybackModel *m, uint16_t g)
{
    const uint16_t shown = selected(m);
    set_ungrouped(m, g, 0);
    if (m->notice == FM_PB_NOTICE_UNGROUPED) m->notice = FM_PB_NOTICE_NONE;
    if (m->view == FM_PB_SINGLE) m->group = active_group(m, m->entry);
    if (m->view == FM_PB_LIBRARY) m->library_item = FM_Playback_library_item_for(m, shown);
}

static int busy(struct FM_PlaybackModel *m, int cancel)
{
    if (cancel && m->job_scope != JOB_ONE && m->job_scope != JOB_REPLACED) {
        if (!m->job_canceled && m->job_id && m->engine->cancel_job)
            m->engine->cancel_job(m->engine->context, m->job_id);
        m->job_canceled = 1;
    }
    m->notice = FM_PB_NOTICE_BUSY;
    return 1;
}

int FM_Playback_can(const struct FM_PlaybackModel *m, enum FM_PlaybackCapability capability)
{
    return m->engine->submit && m->engine->job && (m->engine->capabilities & capability);
}

enum { EARLY_STEPS_MAX = 100 };

int FM_Playback_key(struct FM_PlaybackModel *m, enum FM_PlaybackKey key)
{
    if (m->job_active) return busy(m, key == FM_PB_BACK);
    if (m->movie.state) return movie_key(m, key);
    /* While the traversal runs, including with a provisional entry shown,
     * every key but the exits (BACK, PLAY; the host keeps PLAY, S1, S2 and
     * POWER for itself) is consumed: nothing may act on a frame the catalogue
     * has not delivered yet. Steps to another photo wait for its end, the
     * other keys are dropped. The exits return 0 so the caller lets them
     * through. */
    if (m->catalog_id) {
        const int right = key == FM_PB_RIGHT || key == FM_PB_FRONT_RIGHT;
        const int left = key == FM_PB_LEFT || key == FM_PB_FRONT_LEFT;
        if (right && m->early_steps < EARLY_STEPS_MAX) ++m->early_steps;
        if (left && m->early_steps > -EARLY_STEPS_MAX) --m->early_steps;
        return key != FM_PB_BACK && key != FM_PB_PLAY;
    }
    if (!m->items && m->view != FM_PB_PICKER) {
        if (key == FM_PB_BACK || key == FM_PB_PLAY) return 0;
        if (key != FM_PB_FRONT_LEFT && key != FM_PB_FRONT_RIGHT) return 1;
        m->view = FM_PB_LIBRARY;
    }
    if (m->rating.state) {
        rating_key(m, key);
        ++m->revision;
        return 1;
    }
    /* The release of a hold that BACK or OK already ended. */
    if (key == FM_PB_AFL_UP) return 1;
    const uint16_t undo = key == FM_PB_Q ? group_of(m, m->undo_ungroup) : FM_PB_NONE;
    if (undo != FM_PB_NONE) stack_again(m, undo);
    else if (!navigate(m, key)) return 0;
    m->undo_ungroup = FM_PB_NONE;
    ++m->revision;
    return 1;
}

static int eligible(const struct FM_PlaybackModel *m, uint16_t index);

static void start_job(struct FM_PlaybackModel *m, uint8_t kind, uint8_t value, uint8_t scope,
                      uint16_t entry, uint16_t group)
{
    m->pending = (struct FM_PlaybackJob){0, kind, value};
    m->job_active = 1;
    m->job_failed = 0;
    m->job_id = 0;
    m->job_scope = scope;
    m->job_entry = entry;
    m->job_group = group;
    m->job_cursor = 0;
    m->job_total = m->job_done = m->job_canceled = 0;
    m->job_erase = value;
    /* The job owns these slots until it ends; later batches may regroup the
     * catalogue, but they do not move the job to other entries. */
    for (uint16_t i = 0; i < m->count; ++i)
        if (eligible(m, i)) m->storage.job_targets[m->job_total++] = i;
}

static int eligible(const struct FM_PlaybackModel *m, uint16_t index)
{
    if (!live(m, index)) return 0;
    uint8_t flags = m->storage.entries[index].flags;
    if ((m->job_scope == JOB_REJECTS || m->job_scope == JOB_REPLACED) &&
        (flags & FM_PB_PROTECTED)) return 0;
    switch (m->job_scope) {
    case JOB_ONE: case JOB_REPLACED: return index == m->job_entry;
    case JOB_GROUP: return group_of(m, index) == m->job_group;
    case JOB_GROUP_KEPT:
        return group_of(m, index) == m->job_group && !(flags & FM_PB_REJECT);
    case JOB_REJECTS: return (flags & FM_PB_REJECT) != 0;
    }
    return 0;
}

static void apply_job(struct FM_PlaybackModel *m)
{
    struct FM_PlaybackEntry *entry =
        &m->storage.entries[m->storage.job_targets[m->job_cursor - 1]];
    switch (m->pending.kind) {
    case FM_PB_PROTECT:
        if (m->pending.value) {
            /* A protected frame is one to keep: its reject mark goes. */
            if (entry->flags & FM_PB_REJECT) {
                entry->flags &= ~FM_PB_REJECT;
                marks_remember(m, entry);
            }
            entry->flags |= FM_PB_PROTECTED;
        } else entry->flags &= ~FM_PB_PROTECTED;
        break;
    case FM_PB_RATE: entry->rating = m->pending.value; break;
    case FM_PB_ERASE:
        if (entry->kind == FM_PB_JPEG_RAW && m->pending.value != FM_PB_ERASE_FRAME)
            entry->kind = m->pending.value == FM_PB_ERASE_JPEG ? FM_PB_RAW : FM_PB_JPEG;
        else {
            entry->flags |= FM_PB_ERASED;
            marks_forget(m, entry->directory, entry->file_number);
            if (entry->flags & FM_PB_UNGROUPED) {
                /* The group's next frame becomes its first one. */
                uint16_t next = m->storage.next[entry - m->storage.entries];
                while (next != FM_PB_NONE && !live(m, next)) next = m->storage.next[next];
                if (next != FM_PB_NONE) {
                    m->storage.entries[next].flags |= FM_PB_UNGROUPED;
                    marks_remember(m, &m->storage.entries[next]);
                }
            }
        }
        break;
    case FM_PB_SAVE_RECIPE: break;
    }
}

static void finish_job(struct FM_PlaybackModel *m)
{
    m->job_active = 0;
    if (m->job_scope == JOB_REPLACED) {
        /* The user asked for none of it: the view and its notice stay. */
        if (m->notice == FM_PB_NOTICE_BUSY) m->notice = FM_PB_NOTICE_NONE;
        FM_Playback_rebuild(m);
        return;
    }
    m->notice = m->job_failed ? FM_PB_NOTICE_JOB_FAILED : FM_PB_NOTICE_NONE;
    if (m->pending.kind == FM_PB_ERASE) {
        uint16_t stack_group = m->stack_group;
        if (!live(m, m->stack_frame) && stack_group < m->groups) {
            for (uint16_t e = m->storage.groups[stack_group].first; e != FM_PB_NONE;
                 e = m->storage.next[e]) {
                if (live(m, e)) {
                    m->stack_frame = e;
                    break;
                }
            }
        }
        m->view = m->view == FM_PB_PURGE ? m->purge_back : m->erase_back;
        if (m->job_scope != JOB_ONE && (m->job_failed || m->job_canceled))
            m->notice = FM_PB_NOTICE_BATCH_RESULT;
        else if (!m->job_failed) m->notice = FM_PB_NOTICE_ERASED;
    } else if (m->pending.kind == FM_PB_SAVE_RECIPE && !m->job_failed) {
        m->view = m->slot_back;
        m->notice = FM_PB_NOTICE_RECIPE_SAVED;
    }
    FM_Playback_rebuild(m);
}

int FM_Playback_eraseReplaced(struct FM_PlaybackModel *m, uint16_t entry)
{
    if (m->job_active || m->catalog_id || !live(m, entry) || !FM_Playback_can(m, FM_PB_CAN_ERASE) ||
        m->storage.entries[entry].kind != FM_PB_JPEG ||
        (m->storage.entries[entry].flags & FM_PB_PROTECTED)) return 0;
    start_job(m, FM_PB_ERASE, FM_PB_ERASE_FRAME, JOB_REPLACED, entry, FM_PB_NONE);
    return 1;
}

int FM_Playback_tick(struct FM_PlaybackModel *m)
{
    if (m->catalog_id) return FM_Playback_pollCatalog(m);
    int changed = m->changes_held ? 0 : FM_Playback_pollChanges(m);
    uint16_t entry = selected(m);
    if (entry != m->want_entry) {
        m->want_entry = entry;
        FM_Playback_want(m, entry);
    }
    if (!m->job_active) return changed;
    const struct FM_PlaybackEngine *engine = m->engine;
    if (m->job_id) {
        enum FM_PlaybackPoll result = engine->job(engine->context, m->job_id);
        if (result == FM_PB_PENDING) return changed;
        m->job_id = 0;
        if (result == FM_PB_READY) {
            struct FM_PlaybackEntry *entry =
                &m->storage.entries[m->storage.job_targets[m->job_cursor - 1]];
            int halfway = m->pending.kind == FM_PB_ERASE && m->job_erase == FM_PB_ERASE_FRAME &&
                entry->kind == FM_PB_JPEG_RAW;
            apply_job(m);
            if (halfway) --m->job_cursor;
            else ++m->job_done;
        } else m->job_failed = 1;
    }
    while (!m->job_failed && !m->job_canceled && m->job_cursor < m->job_total) {
        uint16_t e = m->storage.job_targets[m->job_cursor];
        if (e >= m->count || !live(m, e)) {
            /* The target left the catalogue before its turn: drop it with its
             * share of the total, and keep the rest in their order. */
            --m->job_total;
            for (uint16_t i = m->job_cursor; i < m->job_total; ++i)
                m->storage.job_targets[i] = m->storage.job_targets[i + 1];
            continue;
        }
        ++m->job_cursor;
        const struct FM_PlaybackEntry *entry = &m->storage.entries[e];
        m->pending.key = entry->key;
        if (m->pending.kind == FM_PB_ERASE) {
            m->pending.value = m->job_erase;
            if (m->job_erase == FM_PB_ERASE_FRAME && entry->kind == FM_PB_JPEG_RAW)
                m->pending.value = FM_PB_ERASE_JPEG;
        }
        m->job_id = engine->submit(engine->context, &m->pending);
        if (m->job_id) return changed;
        m->job_failed = 1;
    }
    finish_job(m);
    return 1;
}

static int change_group(struct FM_PlaybackModel *m, enum FM_PlaybackRowAction action,
                        uint16_t g, uint16_t e, int direction)
{
    const struct FM_PlaybackGroup *group = &m->storage.groups[g];
    uint8_t rating = 0, protected = 1;
    for (uint16_t i = group->first; i != FM_PB_NONE; i = m->storage.next[i]) {
        struct FM_PlaybackEntry *entry = &m->storage.entries[i];
        if (!(entry->flags & FM_PB_REJECT) && entry->rating > rating) rating = entry->rating;
        protected &= (entry->flags & FM_PB_PROTECTED) != 0;
        if (action == FM_PB_ROW_MARK_OTHERS &&
            !(entry->flags & (FM_PB_PROTECTED | FM_PB_PICK)) &&
            !(entry->flags & FM_PB_REJECT)) {
            entry->flags |= FM_PB_REJECT;
            marks_remember(m, entry);
        }
    }
    switch (action) {
    case FM_PB_ROW_RATE:
        start_job(m, FM_PB_RATE, direction < 0 ? (rating ? rating - 1 : 0) :
                  (rating == 5 ? (direction == 0 ? 0 : 5) : rating + 1), JOB_GROUP_KEPT, e, g);
        break;
    case FM_PB_ROW_PROTECT:
        start_job(m, FM_PB_PROTECT, !protected, JOB_GROUP, e, g);
        break;
    case FM_PB_ROW_KEY:
        open_stack(m, g, group->cover,
                   m->actions_back == FM_PB_STACK ? m->stack_back : m->actions_back);
        m->setting_key = 1;
        break;
    case FM_PB_ROW_COMPARE: open_compare(m, e, 1); break;
    case FM_PB_ROW_MARK_OTHERS: FM_Playback_rebuild(m); break;
    case FM_PB_ROW_UNGROUP: {
        const uint8_t back = m->view == FM_PB_QUICK ? m->quick_back : m->actions_back;
        m->view = back == FM_PB_STACK ? FM_PB_LIBRARY : back;
        m->library_item = FM_Playback_library_item_for(m, e);
        if (m->storage.entries[group->first].flags & FM_PB_UNGROUPED) {
            stack_again(m, g);
            break;
        }
        m->undo_ungroup = group->first;
        m->notice = FM_PB_NOTICE_UNGROUPED;
        set_ungrouped(m, g, 1);
        m->group = FM_PB_NONE;
        m->library_item = FM_Playback_library_item_for(m, e);
        break;
    }
    default: return 0;
    }
    return 1;
}

static int perform_action(struct FM_PlaybackModel *m, enum FM_PlaybackRowAction action,
                           int direction, uint8_t value)
{
    uint16_t e = m->action_entry, g = m->action_group;
    if (action == FM_PB_ROW_CANCEL) return navigate(m, FM_PB_BACK);
    if (action == FM_PB_ROW_DISABLED) return 0;
    if (action == FM_PB_ROW_SETTINGS) {
        open_library(m, e);
        FM_Playback_library_tab(m, FM_PB_LIBRARY_MENU);
        return 1;
    }
    if (action == FM_PB_ROW_PURGE) {
        if (m->view == FM_PB_ERASE_VIEW) m->view = m->erase_back;
        open_purge(m);
        return 1;
    }
    if (m->view == FM_PB_ERASE_VIEW && action == FM_PB_ROW_MARK_OTHERS) {
        if (m->erase_group < m->groups)
            change_group(m, action, m->erase_group, m->erase_entry, 0);
        m->view = m->erase_back;
        return 1;
    }
    if (action == FM_PB_ROW_ERASE_REJECTS) {
        if (m->view != FM_PB_PURGE) return 0;
        if (FM_Playback_reject_count(m))
            start_job(m, FM_PB_ERASE, FM_PB_ERASE_FRAME, JOB_REJECTS, FM_PB_NONE, FM_PB_NONE);
        return 1;
    }
    if (action == FM_PB_ROW_ERASE || action == FM_PB_ROW_ERASE_JPEG || action == FM_PB_ROW_ERASE_RAW) {
        e = m->erase_entry;
        if (m->view != FM_PB_ERASE_VIEW || !live(m, e)) return 0;
        uint8_t kind = FM_PB_ERASE_FRAME;
        if (action == FM_PB_ROW_ERASE_JPEG) kind = FM_PB_ERASE_JPEG;
        if (action == FM_PB_ROW_ERASE_RAW) kind = FM_PB_ERASE_RAW;
        if (kind != FM_PB_ERASE_FRAME && m->storage.entries[e].kind != FM_PB_JPEG_RAW) return 0;
        if (!(m->storage.entries[e].flags & FM_PB_PROTECTED))
            start_job(m, FM_PB_ERASE, kind, JOB_ONE, e, FM_PB_NONE);
        else m->notice = FM_PB_NOTICE_PROTECTED;
        return 1;
    }
    if (action == FM_PB_ROW_SLOT && m->view == FM_PB_SLOT && value >= 1 && value <= 7) {
        start_job(m, FM_PB_SAVE_RECIPE, value, JOB_ONE, m->slot_entry, FM_PB_NONE);
        return 1;
    }
    if (m->view == FM_PB_PURGE && action == FM_PB_ROW_REJECT) {
        m->reject_back = m->purge_back;
        m->reject_item = 0;
        m->view = FM_PB_REJECTS;
        return 1;
    }
    if (!live(m, e)) return 0;
    const uint8_t handoff = row_handoff(action);
    if (handoff) {
        if (m->view == FM_PB_ACTIONS && g < m->groups) e = m->storage.groups[g].cover;
        return start_handoff(m, e, handoff);
    }
    if (action == FM_PB_ROW_GROUPED) {
        grouped(m, e);
        if (m->view == FM_PB_ACTIONS)
            m->view = m->actions_back == FM_PB_STACK ? FM_PB_SINGLE : m->actions_back;
        return 1;
    }
    if (action == FM_PB_ROW_RECIPE) {
        if (m->view == FM_PB_ACTIONS && g < m->groups) e = m->storage.groups[g].cover;
        struct FM_PlaybackDetail detail = {0};
        enum FM_PlaybackPoll status = FM_Playback_detail(m, e, &detail);
        if (status != FM_PB_READY || !detail.recipe[0]) {
            m->notice = status == FM_PB_PENDING ? FM_PB_NOTICE_LOADING : FM_PB_NOTICE_NO_RECIPE;
            return 1;
        }
        m->slot_entry = e;
        m->slot_back = m->view;
        m->view = FM_PB_SLOT;
        return 1;
    }
    if ((m->view == FM_PB_ACTIONS || action == FM_PB_ROW_UNGROUP) && g < m->groups)
        return change_group(m, action, g, e, direction);
    struct FM_PlaybackEntry *entry = &m->storage.entries[e];
    switch (action) {
    case FM_PB_ROW_PICK: flip_pick(m, e); break;
    case FM_PB_ROW_REJECT: flip_reject(m, e); break;
    case FM_PB_ROW_PROTECT:
        start_job(m, FM_PB_PROTECT, !(entry->flags & FM_PB_PROTECTED), JOB_ONE, e, FM_PB_NONE);
        break;
    case FM_PB_ROW_RATE: {
        uint8_t n = entry->rating;
        if (direction < 0) n = n ? n - 1 : 0;
        else if (n < 5) ++n;
        else if (direction == 0) n = 0;
        start_job(m, FM_PB_RATE, n, JOB_ONE, e, FM_PB_NONE);
        break;
    }
    default: return 0;
    }
    return 1;
}

static enum FM_PlaybackCapability action_capability(enum FM_PlaybackRowAction action)
{
    switch (action) {
    case FM_PB_ROW_ERASE: case FM_PB_ROW_ERASE_REJECTS: case FM_PB_ROW_PURGE: return FM_PB_CAN_ERASE;
    case FM_PB_ROW_ERASE_JPEG: return FM_PB_CAN_ERASE_JPEG;
    case FM_PB_ROW_ERASE_RAW: return FM_PB_CAN_ERASE_RAW;
    case FM_PB_ROW_PROTECT: return FM_PB_CAN_PROTECT;
    case FM_PB_ROW_RATE: return FM_PB_CAN_RATE;
    case FM_PB_ROW_RECIPE: case FM_PB_ROW_SLOT: return FM_PB_CAN_LOAD_RECIPE;
    case FM_PB_ROW_HANDOFF_RAW: return FM_PB_CAN_HANDOFF_RAW;
    case FM_PB_ROW_HANDOFF_CROP: return FM_PB_CAN_HANDOFF_CROP;
    case FM_PB_ROW_HANDOFF_RESIZE: return FM_PB_CAN_HANDOFF_RESIZE;
    case FM_PB_ROW_HANDOFF_MENU: return FM_PB_CAN_HANDOFF_MENU;
    default: return 0;
    }
}

int FM_Playback_action(struct FM_PlaybackModel *m, enum FM_PlaybackRowAction action,
                       int direction, uint8_t value)
{
    if (m->job_active) return busy(m, action == FM_PB_ROW_CANCEL);
    if (m->catalog_id) return 0;
    enum FM_PlaybackCapability capability = action_capability(action);
    if (capability && !FM_Playback_can(m, capability)) return 0;
    if (!perform_action(m, action, direction, value)) return 0;
    ++m->revision;
    return 1;
}
