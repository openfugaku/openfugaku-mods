#ifndef FM_PLAYBACK_H
#define FM_PLAYBACK_H

#include "fm_playback_engine.h"

#define FM_PB_NONE UINT16_MAX

enum FM_PlaybackView {
    FM_PB_SINGLE, FM_PB_ZOOM_VIEW, FM_PB_LIBRARY, FM_PB_STACK, FM_PB_COMPARE,
    FM_PB_QUICK, FM_PB_ACTIONS, FM_PB_SLOT, FM_PB_ERASE_VIEW, FM_PB_REJECTS, FM_PB_PURGE,
    FM_PB_PICKER, FM_PB_HUD_EDITOR
};
enum FM_PlaybackKey {
    FM_PB_UP, FM_PB_DOWN, FM_PB_LEFT, FM_PB_RIGHT, FM_PB_OK, FM_PB_BACK,
    FM_PB_REAR_OUT, FM_PB_REAR_IN, FM_PB_REAR_PUSH, FM_PB_FRONT_LEFT, FM_PB_FRONT_RIGHT,
    FM_PB_Q, FM_PB_AEL, FM_PB_AFL, FM_PB_DELETE, FM_PB_DELETE_HELD, FM_PB_PLAY, FM_PB_FN,
    FM_PB_AEL_HELD,
    /* AF-L held opens the star strip; AFL_UP is that hold's release. */
    FM_PB_AFL_HELD, FM_PB_AFL_UP
};
enum FM_PlaybackCover { FM_PB_FIRST_PICK, FM_PB_FIRST, FM_PB_MIDDLE };
enum FM_PlaybackLibraryTab {
    FM_PB_LIBRARY_ALL, FM_PB_LIBRARY_PICKS, FM_PB_LIBRARY_DAYS, FM_PB_LIBRARY_MENU,
    FM_PB_LIBRARY_TABS
};
/* Playback-session state. Backend entry snapshots do not set this bit. */
enum { FM_PB_PICK_HELD = 64 };
enum FM_PlaybackRowAction {
    FM_PB_ROW_RATE, FM_PB_ROW_PROTECT, FM_PB_ROW_PICK, FM_PB_ROW_REJECT,
    FM_PB_ROW_KEY, FM_PB_ROW_COMPARE, FM_PB_ROW_MARK_OTHERS, FM_PB_ROW_UNGROUP,
    FM_PB_ROW_GROUPED, FM_PB_ROW_RECIPE, FM_PB_ROW_SETTINGS, FM_PB_ROW_DISABLED,
    FM_PB_ROW_CANCEL, FM_PB_ROW_ERASE, FM_PB_ROW_ERASE_JPEG, FM_PB_ROW_ERASE_RAW,
    FM_PB_ROW_ERASE_REJECTS, FM_PB_ROW_SLOT, FM_PB_ROW_PURGE,
    /* Hand the frame to the camera's own screen: RAW CONVERSION, CROP, RESIZE or its whole menu. */
    FM_PB_ROW_HANDOFF_RAW, FM_PB_ROW_HANDOFF_CROP, FM_PB_ROW_HANDOFF_RESIZE, FM_PB_ROW_HANDOFF_MENU
};
/* The stock screen a handoff asks for; FM_PB_HANDOFF_NONE is no request. */
enum FM_PlaybackHandoff { FM_PB_HANDOFF_NONE, FM_PB_HANDOFF_RAW, FM_PB_HANDOFF_CROP, FM_PB_HANDOFF_MOVIE,
    FM_PB_HANDOFF_RESIZE, FM_PB_HANDOFF_MENU };
/* A clip playing in the single view. UP starts, pauses and resumes it, DOWN and
 * BACK stop it; LEFT and RIGHT are the host's (held: REWIND and FORWARD); every
 * other key waits until it ends. OPENING and CLOSING are the
 * engine's own time before the first picture and after a stop. */
enum FM_PlaybackMovieState {
    FM_PB_MOVIE_OFF, FM_PB_MOVIE_OPENING, FM_PB_MOVIE_PLAYING, FM_PB_MOVIE_PAUSED, FM_PB_MOVIE_CLOSING,
    FM_PB_MOVIE_FORWARD, FM_PB_MOVIE_REWIND
};
/* The star strip over the single view and the grids. HELD: AF-L is still down,
 * and its release saves once a dial turned. OPEN: released unturned, the strip
 * waits for OK (save) or BACK (cancel). */
enum FM_PlaybackRatingState { FM_PB_RATING_OFF, FM_PB_RATING_HELD, FM_PB_RATING_OPEN };
struct FM_PlaybackRating {
    uint16_t entry;
    uint8_t state, value, turned;
    uint8_t group; /* every frame of the entry's group that is not a reject */
};
enum FM_PlaybackMovieCommand { FM_PB_MOVIE_NO_COMMAND, FM_PB_MOVIE_TOGGLE, FM_PB_MOVIE_STOP };
struct FM_PlaybackMovie {
    uint32_t at_ms, length_ms; /* length 0: not known */
    uint8_t state, command;
};
enum FM_PlaybackNotice {
    FM_PB_NOTICE_NONE, FM_PB_NOTICE_PICK_TWO, FM_PB_NOTICE_JOB_FAILED,
    FM_PB_NOTICE_PROTECTED, FM_PB_NOTICE_RECIPE_SAVED, FM_PB_NOTICE_ERASED,
    FM_PB_NOTICE_FIRST, FM_PB_NOTICE_LAST, FM_PB_NOTICE_NO_RECIPE, FM_PB_NOTICE_LIBRARY_TIP,
    FM_PB_NOTICE_LIBRARY_ORDER, FM_PB_NOTICE_TRUNCATED, FM_PB_NOTICE_BUSY, FM_PB_NOTICE_BATCH_RESULT, FM_PB_NOTICE_LOADING,
    FM_PB_NOTICE_NO_GROUP, FM_PB_NOTICE_NO_RAW,
    FM_PB_NOTICE_HANDOFF_FAILED, FM_PB_NOTICE_CHOOSE_OTHER, FM_PB_NOTICE_HOLD_AEL,
    FM_PB_NOTICE_UNGROUPED
};

enum FM_PlaybackSpacing { FM_PB_TIGHT, FM_PB_WIDE, FM_PB_NO_SPACING };
enum FM_PlaybackThumbInfo { FM_PB_INFO_ALL, FM_PB_INFO_MARKS, FM_PB_INFO_OFF };
enum FM_PlaybackHeaders { FM_PB_BY_SESSION, FM_PB_BY_DAY, FM_PB_NO_HEADERS };
enum FM_PlaybackTextSize { FM_PB_TEXT_SMALL, FM_PB_TEXT_NORMAL, FM_PB_TEXT_LARGE };
enum FM_PlaybackTransitions { FM_PB_TRANS_HERO, FM_PB_TRANS_GRID_ZOOM, FM_PB_TRANS_OFF };
enum FM_PlaybackHistogramMode { FM_PB_HIST_COMBINED, FM_PB_HIST_SPLIT, FM_PB_HIST_LUMA };
enum FM_PlaybackInfoStyle { FM_PB_INFO_CARDS, FM_PB_INFO_COMPACT };
enum FM_PlaybackHudCorner {
    FM_PB_CORNER_OFF,
    FM_PB_CORNER_TL, FM_PB_CORNER_TC, FM_PB_CORNER_TR,
    FM_PB_CORNER_BL, FM_PB_CORNER_BC, FM_PB_CORNER_BR,
    FM_PB_CORNERS
};
enum FM_PlaybackHudItem {
    FM_PB_HUD_FRAME, FM_PB_HUD_MARKS, FM_PB_HUD_DATE, FM_PB_HUD_EXPOSURE,
    FM_PB_HUD_LENS, FM_PB_HUD_FILM, FM_PB_HUD_WB, FM_PB_HUD_DR,
    FM_PB_HUD_MODE_AF, FM_PB_HUD_TONE, FM_PB_HUD_FORMAT,
    /* The luminance histogram; the two below show the colour channels. */
    FM_PB_HUD_HISTOGRAM,
    FM_PB_HUD_HIST_RGB, FM_PB_HUD_HIST_SPLIT, FM_PB_HUD_CLIPPING,
    FM_PB_HUD_GRAIN, FM_PB_HUD_DETAIL, FM_PB_HUD_SHUTTER, FM_PB_HUD_EQUIV,
    FM_PB_HUD_EV, FM_PB_HUD_LIGHT, FM_PB_HUD_FILE, FM_PB_HUD_SIZE, FM_PB_HUD_SIZES,
    FM_PB_HUD_MOVIE, FM_PB_HUD_POSITION, FM_PB_HUD_GROUP, FM_PB_HUD_DAY,
    FM_PB_HUD_ITEMS
};
/* The first items, the ones older settings files list. */
enum { FM_PB_HUD_ITEMS_V1 = FM_PB_HUD_HIST_RGB };
/* A HUD item's size; NORMAL is 0, so it is the default. */
enum FM_PlaybackHudSize { FM_PB_HUD_NORMAL, FM_PB_HUD_SMALL, FM_PB_HUD_LARGE, FM_PB_HUD_SIZES_COUNT };

/* Where activating a group tile in the library grid goes: the group's
 * overview (the default) or its cover frame in the single view. */
enum FM_PlaybackGroupOpens { FM_PB_GROUP_OVERVIEW, FM_PB_GROUP_KEY_FRAME };
/* Whether a RAW frame's pick/reject/rating changes also write its XMP
 * sidecar beside the RAF (the default is ON). */
enum FM_PlaybackXmpSidecars { FM_PB_XMP_OFF, FM_PB_XMP_ON };
/* The library's tab bar: it hides a few seconds after a change (the default),
 * never, or always, showing only for a tab switch or while the tabs have focus. */
enum FM_PlaybackTabBar { FM_PB_TABS_AUTO, FM_PB_TABS_SHOWN, FM_PB_TABS_HIDDEN };
/* How the HUD's text stands off the photo. */
enum FM_PlaybackHudText { FM_PB_HUD_TEXT_SHADOW, FM_PB_HUD_TEXT_OUTLINE, FM_PB_HUD_TEXT_BOX, FM_PB_HUD_TEXTS };

struct FM_PlaybackSettings {
    uint16_t session_gap_minutes, group_gap_seconds;
    uint8_t grouped, group_mask, cover, columns, square, newest_top, headers, spacing, thumb_info;
    uint8_t group_opens;
    uint8_t xmp_sidecars;
    uint8_t text_size, transitions, histogram_mode, hud_histogram_mode, info_style;
    uint8_t blinkies, hud_autohide, af_point, reduced_motion;
    /* When the library's tab bar slides away (enum FM_PlaybackTabBar). */
    uint8_t tab_bar;
    /* The HUD text style (enum FM_PlaybackHudText). */
    uint8_t hud_text;
    uint8_t hud_pos[FM_PB_HUD_ITEMS];
    /* The order the HUD's items stack in inside their zone: a permutation of
     * the items. A top zone lists them downwards from the screen's edge, a
     * bottom zone upwards. */
    uint8_t hud_order[FM_PB_HUD_ITEMS];
    /* Each item's size (enum FM_PlaybackHudSize). */
    uint8_t hud_size[FM_PB_HUD_ITEMS];
};
/* The information view's pages; OK steps through them. The compact style has
 * the facts on one page and the keys on the other. */
enum { FM_PB_INFO_FILE = 2, FM_PB_INFO_KEYS = 3, FM_PB_INFO_PAGES = 4 };
struct FM_PlaybackGroup { uint16_t first, last, count, cover, anchor, offset; };
struct FM_PlaybackItem { uint16_t entry, group, session, row; };
struct FM_PlaybackSession {
    uint32_t start, end;
    uint16_t first, last, frames;
};
struct FM_PlaybackRowIndex { uint16_t first, headings; };
struct FM_PlaybackIndex {
    uint16_t library, rank, frame, pick, reject;
};
struct FM_PlaybackRow { uint16_t first, session; uint8_t count, header; };
struct FM_PlaybackBox { int16_t x, y; uint16_t width, height; };
struct FM_PlaybackPan { uint16_t x, y; };
struct FM_PlaybackCompare {
    uint16_t entry[2], group;
    struct FM_PlaybackPan pan[2];
    uint8_t active, linked, zoom, picks_only;
};

/* All arrays have capacity entries and belong to the host. Groups refer to
 * catalog indexes; next links are ordered by capture time/group index. A
 * rows and tags each have twice capacity. The remaining indexes have capacity entries.
 * job_targets holds the entry slots of a job, filled when the job is
 * confirmed and walked afterwards, so a catalogue change cannot move a
 * running job to other entries. */
struct FM_PlaybackStorage {
    struct FM_PlaybackEntry *entries;
    struct FM_PlaybackGroup *groups;
    struct FM_PlaybackItem *items;
    uint16_t *order, *group_of, *next;
    uint16_t capacity;
    struct FM_PlaybackIndex *index;
    struct FM_PlaybackRowIndex *rows;
    struct FM_PlaybackSession *sessions;
    uint16_t *tags, *frames, *pick_order, *reject_order, *live_order, *job_targets;
};

/* Persisted picks, rejects and ungrouped groups, owned by the host. apply fills an arriving or
 * changed record's marks from the store; remember saves a record after the
 * user marked or unmarked it; forget drops one frame's record when erased;
 * retain trims records for frames not present in a complete traversal. */
struct FM_PlaybackMarkHooks {
    void *context;
    void (*apply)(void *context, struct FM_PlaybackEntry *entry);
    void (*remember)(void *context, const struct FM_PlaybackEntry *entry);
    void (*forget)(void *context, uint16_t directory, uint16_t file_number);
    void (*retain)(void *context, const struct FM_PlaybackEntry *entries, uint16_t count);
};

struct FM_PlaybackModel {
    const struct FM_PlaybackEngine *engine;
    const struct FM_PlaybackMarkHooks *mark_hooks;
    struct FM_PlaybackStorage storage;
    struct FM_PlaybackSettings settings;
    struct FM_PlaybackCompare compare;
    struct FM_PlaybackPan pan;
    /* The screen the single zoom view fills (0: square windows), and a zoom
     * between the steps, in 256ths of the one that fills it (0: `zoom`). */
    uint16_t screen_width, screen_height, zoom_scale;
    struct FM_PlaybackJob pending;
    uint32_t job_id, revision, library_day, omitted, reject_mb, catalog_id;
    uint16_t count, groups, items, entry, group, stack_group, stack_frame, library_item, reject_item;
    uint16_t action_group, action_entry, erase_entry, erase_group, slot_entry, picks_item;
    uint16_t want_entry;
    /* A provisional entry: the frame the host names before the catalogue
     * exists, such as the frame the camera's own screens are already showing.
     * While it is set and the traversal runs, the single view shows this record
     * (FM_Playback_shown maps the unset entry to it) and every key but the
     * exits (BACK, PLAY) is consumed, so no key acts on a frame the model does
     * not have yet; only steps to another photo are kept, in early_steps. When
     * the traversal finishes, the model selects the catalogue entry with the
     * same directory and file number, or keeps the newest item when the
     * catalogue has no such frame, clears this and takes the kept steps. */
    struct FM_PlaybackEntry provisional;
    uint8_t provisional_valid;
    /* Steps pressed during the traversal: right counts up, left down. */
    int8_t early_steps;
    /* While set, FM_Playback_tick leaves the backend's catalogue changes
     * queued: a host holds them while a gesture shows frames the current
     * order put side by side (a finger swipe), so the frame it lands on is
     * the one it showed. */
    uint8_t changes_held;
    /* A frame the host should hand to the camera's editing screens
     * (FM_PB_ROW_HANDOFF_* and Q). The host polls and clears it.
     * handoff_source is the frame the user pressed Edit on (differs from
     * handoff_entry when opening a developed JPEG of an EDITS group). */
    uint16_t handoff_entry, handoff_source;
    uint8_t handoff_kind;
    struct FM_PlaybackMovie movie;
    struct FM_PlaybackRating rating;
    uint16_t live_frames, picks, held_picks, rejects, rows, headings;
    uint16_t job_cursor, job_group, job_entry, job_total, job_done;
    uint8_t view, stack_back, actions_back, quick_back, compare_back, erase_back;
    uint8_t reject_back, purge_back, slot_back, info, info_page, histogram, zoom, strip;
    uint8_t picker_setting, library_tab, library_tip;
    /* BACK from a group cover opened straight from its library tile returns
     * to the grid at that tile. */
    uint8_t group_back_library;
    /* The single or zoom view shows a reject opened from the rejects view: it
     * steps through the rejects, and BACK returns to them. */
    uint8_t reviewing;
    uint8_t columns, job_active, job_scope, job_failed, notice, setting_key, job_canceled, job_erase, catalog_failed;
    /* Compare choose mode: the reference frame, the view to return to and
     * the library/stack state it replaces while choosing. */
    uint16_t choose_ref, choose_item;
    uint16_t choose_stack_group, choose_stack_frame;
    uint8_t choose_active, choose_back, choose_tab, choose_stack_back, choose_setting_key;
    /* The tap-to-compare hint has been shown on this page visit. */
    uint8_t compare_hinted;
    /* The first frame of the group just ungrouped: Q stacks it again while
     * FM_PB_NOTICE_UNGROUPED is on screen. Any key the model takes ends it, and
     * the page ends it with the notice. FM_PB_NONE otherwise. */
    uint16_t undo_ungroup;
};

struct FM_PlaybackSettings FM_Playback_defaults(void);
/* Whether `order` is a permutation of the HUD's items. */
int FM_Playback_hudOrderValid(const uint8_t *order);
/* Whether every zone stacks its items in their own (enum) order. */
int FM_Playback_hudOrderDefault(const struct FM_PlaybackSettings *settings);
/* Move a placed HUD item one step (FM_PB_UP/DOWN/LEFT/RIGHT): up and down
 * pass one neighbour of its zone, and past the last one go to the zone above
 * or below; left and right change the zone. Returns nonzero when it moved. */
int FM_Playback_hudMove(struct FM_PlaybackSettings *settings, uint8_t item,
                        enum FM_PlaybackKey direction);
/* The frames the open star strip rates. */
uint16_t FM_Playback_ratingCount(const struct FM_PlaybackModel *model);
/* Set the open star strip to `stars` (0..5); OK saves it. */
int FM_Playback_ratingSet(struct FM_PlaybackModel *model, uint8_t stars);
int FM_Playback_open(struct FM_PlaybackModel *model, const struct FM_PlaybackEngine *engine,
                     struct FM_PlaybackStorage storage);
int FM_Playback_pollCatalog(struct FM_PlaybackModel *model);
int FM_Playback_pollChanges(struct FM_PlaybackModel *model);
/* Name the frame to show before the catalogue exists. directory and
 * file_number are the catalogue's numbering ("100", 1092); kind is the frame's
 * FM_PlaybackKind when the host can tell it and 0xff when it cannot. Returns 1
 * when the model took it (valid numbers and a running or finished traversal).
 * With the traversal still running the single view shows it; with the
 * catalogue already there the matching entry is selected instead. */
int FM_Playback_provisional(struct FM_PlaybackModel *model, uint16_t directory,
                            uint16_t file_number, uint8_t kind);
/* Nonzero while the single view shows the provisional entry. */
int FM_Playback_isProvisional(const struct FM_PlaybackModel *model);
/* The record an entry index names: the catalogue's record, or the provisional
 * one for FM_PB_NONE while it is shown. NULL when there is neither. */
const struct FM_PlaybackEntry *FM_Playback_shown(const struct FM_PlaybackModel *model,
                                                 uint16_t entry);
/* Nonzero while `group` would be stacked but the user ungrouped it. */
int FM_Playback_ungrouped(const struct FM_PlaybackModel *model, uint16_t group);
void FM_Playback_want(const struct FM_PlaybackModel *model, uint16_t entry);
void FM_Playback_cancelCatalog(struct FM_PlaybackModel *model);
enum FM_PlaybackPoll FM_Playback_detail(const struct FM_PlaybackModel *model,
                                       uint16_t entry, struct FM_PlaybackDetail *detail);
void FM_Playback_revalidate(struct FM_PlaybackModel *model);
void FM_Playback_rebuild(struct FM_PlaybackModel *model);
void FM_Playback_settings(struct FM_PlaybackModel *model, struct FM_PlaybackSettings settings);
uint16_t FM_Playback_library_item_for(const struct FM_PlaybackModel *model, uint16_t entry);
uint16_t FM_Playback_library_item_on_day(const struct FM_PlaybackModel *model, uint32_t day);
void FM_Playback_library_tab(struct FM_PlaybackModel *model, enum FM_PlaybackLibraryTab tab);
uint16_t FM_Playback_pick_count(const struct FM_PlaybackModel *model, int include_held);
uint16_t FM_Playback_pick_entry(const struct FM_PlaybackModel *model, uint16_t index);
uint16_t FM_Playback_group_entry(const struct FM_PlaybackModel *model, uint16_t group,
                                 uint16_t frame);
uint16_t FM_Playback_reject_count(const struct FM_PlaybackModel *model);
unsigned FM_Playback_reject_megabytes(const struct FM_PlaybackModel *model);
uint16_t FM_Playback_reject_entry(const struct FM_PlaybackModel *model, uint16_t index);
/* The frame one step of the single view before (-1) or after (1) the current
 * one, or FM_PB_NONE at a group's end. A host may prepare its picture. */
uint16_t FM_Playback_neighbour(const struct FM_PlaybackModel *model, int delta);
int FM_Playback_grid_next(const struct FM_PlaybackModel *model, struct FM_PlaybackRow *row);
unsigned FM_Playback_grid_scroll(unsigned offset, unsigned top, unsigned height,
                                  unsigned content, unsigned viewport);
unsigned FM_Playback_grid_anchor(unsigned top, int screen_y, unsigned content, unsigned viewport);
uint16_t FM_Playback_grid_headings_before(const struct FM_PlaybackModel *model, uint16_t row);
uint16_t FM_Playback_lower_day(const struct FM_PlaybackModel *model, uint32_t day);
uint32_t FM_Playback_latest_day(const struct FM_PlaybackModel *model);
uint16_t FM_Playback_day_summary(const struct FM_PlaybackModel *model, uint32_t day,
                                 uint16_t *last_entry);
int FM_Playback_step_day(const struct FM_PlaybackModel *model, uint32_t bound,
                         int direction, uint32_t *out_day);
uint16_t FM_Playback_grid_rows(const struct FM_PlaybackModel *model);
int FM_Playback_grid_row(const struct FM_PlaybackModel *model, uint16_t index,
                         struct FM_PlaybackRow *row);
uint16_t FM_Playback_grid_row_for(const struct FM_PlaybackModel *model, uint16_t item);
unsigned FM_Playback_grid_gap(uint8_t spacing);
struct FM_PlaybackBox FM_Playback_grid_box(uint16_t width, uint8_t columns, uint8_t square,
                                           uint8_t spacing, uint8_t column);
struct FM_PlaybackWindow FM_Playback_window(struct FM_PlaybackPan pan, uint8_t zoom);
/* What the single zoom view shows of the photo: the screen's shape, so every
 * edge of a portrait or a panorama can be reached. Under the scale that fills
 * the screen the window is the photo's whole width or height and smaller than
 * the screen; `bars` is then 1. */
struct FM_PlaybackWindow FM_Playback_zoomWindow(const struct FM_PlaybackModel *m, uint8_t *bars);
/* The scale of the whole photo on the screen: 256 when it fills it. */
uint16_t FM_Playback_fitScale(const struct FM_PlaybackModel *m);
/* Moves the window by a screen translation from `start`. */
void FM_Playback_zoomPan(struct FM_PlaybackModel *m, struct FM_PlaybackPan start, int dx, int dy);
void FM_Playback_focus(struct FM_PlaybackModel *model, uint16_t index);
/* A touch's zoom: the zoom view at `zoom` centred on the normalized picture
 * point (x, y) in [0, 65535], clamped as far as the window allows. Returns
 * zero, changing nothing, for a frame the camera cannot zoom (a movie, an
 * empty slot). */
int FM_Playback_zoomAt(struct FM_PlaybackModel *model, uint8_t zoom,
                       uint16_t x, uint16_t y);
/* A drag in the zoom view: the picture moves with the finger, which started
 * at the model's pan (start_x, start_y). A finger translation of (dx, dy)
 * screen pixels moves the window by that share of its size, clamped so the
 * window stays inside the picture. Returns zero outside the zoom view. */
int FM_Playback_drag(struct FM_PlaybackModel *model, uint16_t start_x, uint16_t start_y,
                     int dx, int dy, uint16_t screen_width, uint16_t screen_height);
/* The same drag for the compare view at x2 and above: the active side's pan,
 * or the linked pan both sides share. */
int FM_Playback_compareDrag(struct FM_PlaybackModel *model, uint16_t start_x, uint16_t start_y,
                            int dx, int dy, uint16_t screen_width, uint16_t screen_height);
int FM_Playback_key(struct FM_PlaybackModel *model, enum FM_PlaybackKey key);
int FM_Playback_can(const struct FM_PlaybackModel *model, enum FM_PlaybackCapability capability);
/* Whether UP plays the shown frame: a clip, and a host that can play it. */
int FM_Playback_canPlay(const struct FM_PlaybackModel *model);
/* The host takes the last key's command, and reports what the engine does.
 * FM_PB_MOVIE_OFF ends the clip. Returns nonzero when the screen changes: a new
 * state, or a position in another second. */
enum FM_PlaybackMovieCommand FM_Playback_takeMovieCommand(struct FM_PlaybackModel *model);
int FM_Playback_movieReport(struct FM_PlaybackModel *model, enum FM_PlaybackMovieState state,
                            uint32_t at_ms, uint32_t length_ms);
/* Opens the menu of the current frame over the single view or the library, as MENU/OK does on a
 * photo: a host returns to it from a stock screen. */
void FM_Playback_openMenu(struct FM_PlaybackModel *model);
/* The frame with a RAW component that EDIT opens for `entry`: itself when it
 * has RAW, or the EDITS group's original RAF for a developed JPEG. */
uint16_t FM_Playback_rawTarget(const struct FM_PlaybackModel *model, uint16_t entry);
/* Erases one JPEG-only frame that a newer file replaces, as a job of its own: no view change and
 * no notice. 0, doing nothing, while a job runs or for a protected frame or one with a RAW. Once
 * job_active is 0 again the entry carries FM_PB_ERASED, or the erase failed and the file stays. */
int FM_Playback_eraseReplaced(struct FM_PlaybackModel *model, uint16_t entry);
/* Takes the pending handoff request, if any: its frame and the stock screen it
 * names, then clears it. Returns nonzero when a request was waiting. */
int FM_Playback_takeHandoff(struct FM_PlaybackModel *model, uint16_t *entry, uint8_t *kind);
int FM_Playback_action(struct FM_PlaybackModel *model, enum FM_PlaybackRowAction action,
                       int direction, uint8_t value);
int FM_Playback_tick(struct FM_PlaybackModel *model);

#endif
