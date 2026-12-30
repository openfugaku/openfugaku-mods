/* Film editor (editor-design.md, "Live view on every editor screen").
 *
 * FILM EDITOR is a custom lib/menu item on the shooting menu (lib/menu-
 * shooting): its page lists the card films and "+ NEW FILM". Choosing one
 * makes that film the camera's film (ui_apply_setting 0x19a, as the stock
 * picker does), gives lib/film-engine the working copy as a preview so processing of that
 * number uses the unsaved recipe, closes the menu and opens a lib/menu live-
 * view overlay. Every screen of the overlay leaves live view visible:
 *
 *   HOME    the film picker's layout: a column of the four zones plus ICON on
 *           the right, a translucent card for the highlighted one (source
 *           film or "edited", picture), LEFT/RIGHT copies that zone from the
 *           next/previous built-in film, OK opens its fine-tune panel
 *   CURVE, COLOUR, CHROMA, LUMA
 *           panels over the lower part of live view (tone curve handles,
 *           colour matrix with white lock, saturation/rotation, saturation by
 *           brightness)
 *   EXIT    BACK on HOME: SAVE / SAVE AS NEW / DISCARD / KEEP EDITING
 *
 * After every change the film setting is applied again so live view rebuilds
 * its parameters from the working copy. Saving goes through lib/films/files,
 * which reads the file back; discarding restores the saved recipe
 * (and, for an unsaved new film, the film the camera had before). */
#include "fm_work.h"
#include "film_plot.h"
#include <string.h>
#include "fm_features.h"
#include "api.h"
#include "x70mod.h"
#include "x70_lifetime.h"
#include "session_ui.h"
#include "x70_menu.h"
#include "x70_canvas.h"
#include "x70_canvas_host.h"
#include "x70_walkthrough_canvas.h"
#include "x70_picker.h"
#include "x70_text.h"
#include "x70_dialog.h"
#include "fm_films.h"
#include "target/fm_film_look.h"
#include "film_sims.h"
#include "fm_film_document.h"
#include "fm_film_edit.h"
#include "fm_film_built_ins.h"
#include "fm_film_files.h"
#include "fm_film_sources.h"
#include "film_editor.h"
#ifndef XPP_TARGET
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#endif

#ifdef XPP_TARGET
extern const struct x70_menu_item fujimod_page_item;
#else
extern struct x70_menu_node ui_shooting_menu_node;
#endif
extern unsigned char ov48b_palette[];
extern struct editor_object_list ov48b_object_lists[20];
extern void overlay_fill_pixel_rectangle(int, int, int, int, unsigned char, int, unsigned char);

#ifdef XPP_TARGET
#define EDITOR_KEY 1
#else
#define EDITOR_KEY 0x1a3
#endif
#define EDITOR_SETTING 0x710
#define SHOOTING_FILM (*(volatile unsigned int *)FILM_NATIVE_VALUE_ADDRESS)
#define BANK 1
#define WHITE 7
#define BLACK 0
#define ACCENT 6              /* stock red, as the film picker's column marker (0x39 draws near-black) */

/* OSD x 0..640, y 0..480. */
#define PANEL_Y0 228     /* the fine-tune panels' band */
#define PANEL_Y1 440

enum { KEY_OK = 1, KEY_UP = 2, KEY_DOWN = 3, KEY_LEFT = 4, KEY_RIGHT = 5, KEY_BACK = 9 };
enum { LIST, HOME, CURVE, COLOUR, CHROMA, LUMA, EXIT, SAVING };   /* LIST: the stock film picker */
#define PREVIEW_PENDING 0x5056        /* film_editor.item: preview the list film once the menu has closed */
#define APPLY_PENDING 0x4150          /* UI task owns the request and its acknowledgement */
#define CLOSE_WAITS 10                /* ticks (300 ms) to wait for the close */
enum { ROW_CURVE, ROW_COLOUR, ROW_CHROMA, ROW_LUMA, ROW_ICON, HOME_ROWS };
enum { EXIT_SAVE, EXIT_SAVE_AS, EXIT_DISCARD, EXIT_KEEP, EXIT_ROWS };

struct film_editor {
    int mode, selected, item, scroll;
    int slot;                           /* >= 0: editing a loaded film (found by id), -1: new */
    int dirty, message;
    struct film_user film;              /* working copy, previewed through FM_FilmEngine_preview */
    struct film_recipe saved;           /* restored on discard */
    int draws, keys, saves;
    unsigned int previous_film;         /* the camera's film before the editor opened */
    int overlay, applies, waits;
    int reselect;                    /* ticks left to highlight the saved film once reloaded */
    int notice_ticks;                /* ticks left of a message on the host's stock notice */
    int help_overflows;              /* key guides the stock help bar could not fit (drawn none) */
    int sources[FM_FILM_GROUPS];             /* explicit HOME choices; equal recipes retain their labels */
};
X70_SHARED struct film_editor film_editor;
const unsigned int film_editor_sources_offset
FM_WALKTHROUGH_LAYOUT = __builtin_offsetof(struct film_editor, sources);
static char save_source[13];

static const char *const message_text[] = {"", "SAVED", "SAVE FAILED", "NO FREE NUMBER (200-215)", "CARD BUSY"};
enum { MSG_NONE, MSG_SAVED, MSG_FAILED, MSG_FULL, MSG_BUSY };

/* The editor's tick runs as work: its actions schedule it, and a run
 * schedules the next TICK_MS later only while it waits on a preview, the
 * menu closing, a notice, the catalog or a save (film_editor_pending). */
#define TICK_MS 300
void film_editor_tick(void);
FM_WORK_DEFINE(film_editor_work, film_editor_tick, FM_PHASE_OVERLAYS);
static void film_editor_kick(void) { (void)FM_Work_schedule(&film_editor_work); }

extern const struct x70_menu_item film_editor_item;
static const struct x70_menu_item film_overlay_item;
static const struct x70_canvas_live_host editor_host;
#define SCREEN(mode) ((unsigned int)(mode) + 1)   /* host screen ids; 0 is no screen */
static void notice(int message, int then);

/* LIST is the stock film picker (lib/menu menu/picker) bound to the canvas
 * host: a snapshot of the card films, then NEW FILM. Rows map to film ids
 * (0: new); the snapshot is rebuilt only while unbound, after a reload. */
#define LIST_CAPACITY (FILM_USER_CAPACITY + 1)
static X70_SHARED struct x70_picker_entry list_entries[LIST_CAPACITY];
X70_PICKER_STORAGE(list_storage, list_entries);
static char list_descriptions[LIST_CAPACITY][97];
static unsigned int list_ids[LIST_CAPACITY];
static int entry_list_pending;
static void list_highlight(const struct x70_picker *picker, unsigned int row);
static X70_SHARED struct x70_picker list_picker = {
    .entries = list_entries, .storage = &list_storage, .highlighted = list_highlight,
};

/* ---- live preview ---- */

/* Re-apply the film setting: live view rebuilds its parameters, and the
 * film engine develops the working copy (FM_FilmEngine_preview). */
static unsigned int film_key(unsigned int value)
{
    /* Stored film value -> picker key / ui_apply_setting value (film_sims.h). */
    return value >= FILM_USER_FIRST ? FILM_USER_KEY(value) : value;
}

static unsigned int preview_value, preview_waiting;

/* The film live view develops in place of its file's: the engine keeps a copy, taken again at every change. */
static const struct film_user *previewed;
static void preview_copy(void)
{
    FM_FilmLook look;
    if (!previewed) return;
    (void)FM_Films_look(previewed->id, FM_FILM_LIVE_VIEW, &look);
    look.recipe = previewed->recipe;
    (void)FM_FilmEngine_preview(previewed->id, &look);
}
static void preview_of(const struct film_user *film)
{
    previewed = film;
    if (film) preview_copy();
    else FM_FilmEngine_endPreview();
}

static int apply_preview(unsigned int value, unsigned int unused)
{
    (void)unused;
    ui_apply_setting(FILM_NATIVE_SETTING, film_key(value));
    if (value >= FILM_USER_FIRST && value <= FILM_USER_LAST)
        (void)FM_FilmEngine_refresh(value);
    return ui_apply_record_params_after_avout();
}

static int preview_idle(void)
{
    return !preview_waiting && session_ui_mailbox.requested == session_ui_mailbox.completed &&
        !(FM_FilmEngine_refreshState(preview_value) == FM_FILM_REFRESH_PENDING);
}

static void flush_preview(void)
{
    if (!preview_waiting || session_ui_mailbox.requested != session_ui_mailbox.completed) return;
    session_ui_post_batch(apply_preview, preview_value, 0);
    if (!session_ui_mailbox.enqueue_status) preview_waiting = 0;
}

static void request_preview(unsigned int value)
{
    preview_copy();
    /* Timer callbacks must not acquire the UI's REC hold or overwrite its
     * saved input state. The shared executor services real acknowledgements
     * on the main UI task before accepting the next preview. */
    preview_value = value;
    preview_waiting = 1;
    film_editor.item = APPLY_PENDING;
    if (film_editor.overlay) x70_canvas_host_busy(&editor_host, 1);
    flush_preview();
    film_editor_kick();
}

static void refresh(void)
{
    film_editor.applies += 1;
    /* The UI transaction explicitly rebuilds same-ID recipe edits. */
    request_preview(film_editor.film.id);
}

static void preview_begin(void)
{
    preview_of(&film_editor.film);
    refresh();
}

/* Film list: live view shows the highlighted card film as saved (no working
 * copy yet); + NEW FILM shows the film the editor started from. */
static void preview_row(void)
{
    unsigned int id = film_editor.selected >= 0 && film_editor.selected < (int)list_picker.count &&
        list_ids[film_editor.selected] ? list_ids[film_editor.selected] : film_editor.previous_film;
    preview_of(0);
    if (SHOOTING_FILM != id) {
        request_preview(id);
    }
}

/* Keep the catalog harness's preview-restoration boundary callable. */
static __attribute__((noinline)) void preview_end(int restore_previous)
{
    preview_of(0);
    if (restore_previous)
        request_preview(film_editor.previous_film);
    else
        refresh();
}

/* ---- editing ---- */

/* The editor's own, writable view of a loaded film. */
static struct film_user *loaded_film(unsigned int id)
{
    const struct film_user *found = film_editor.slot >= 0 ? film_user_find(id) : 0;
    return found ? &film_users.films[found - film_users.films] : 0;
}

/* List row of the film being edited (its slot moves when a reload adds files). */
static int film_row(void)
{
    const struct film_user *loaded = film_editor.slot >= 0 ? film_user_find(film_editor.film.id) : 0;
    return loaded ? (int)(loaded - film_users.films) : 0;
}

static void changed(void)
{
    film_editor.dirty = 1;
    film_editor.message = MSG_NONE;
    refresh();
}

/* New films start from the film the camera is set to: its built-in source,
 * or a copy of the card film. */
static const struct film_recipe *current_film_recipe(void)
{
    static const unsigned char stock_order[] = {0, 3, 1, 13, 12, 11, 7, 9, 8, 10, 5};
    unsigned int value = SHOOTING_FILM, i;
    const struct film_user *card;
    for (i = 0; i < sizeof stock_order; i++)
        if (stock_order[i] == value)
            return &film_sources[i];
    if (value >= FILM_FIRST && value < FILM_FIRST + FILM_COUNT)
        return &film_sources[sizeof stock_order + value - FILM_FIRST];
    card = film_user_find(value);
    return card ? &card->recipe : &film_sources[0];
}

/* FILM EDITOR row action (MENU/OK or RIGHT on its shooting-menu row). The
 * page takes the key; x70_menu_close leaves the page and closes the shooting
 * list by stock's own path, display teardown included. The overlay opens
 * here and draws once the menu is gone. The film preview waits for the tick
 * after the menu has closed: applying a film (setting plus REC
 * set-parameter request) before the BACK reaches stock keeps the menu open,
 * and opening the overlay from the first tick after the close brought the
 * menu graphics back (RustBoard, 2026-10-12; editor-design.md "Entering the
 * editor"). */
/* Build the list snapshot from the loaded card films; 0 on success, -1 if a
 * description cannot fit the picker's three lines (the list is not shown
 * rather than cut). Joins a film's description lines with spaces. */
static int prepare_list(void)
{
    unsigned int n = film_users.count < FILM_USER_CAPACITY ? film_users.count : FILM_USER_CAPACITY, i, k, c;
    for (i = 0; i < n; i++) {
        const struct film_user *f = &film_users.films[i];
        char *d = list_descriptions[i];
        int len = 0;
        for (k = 0; k < f->line_count && k < 3; k++) {
            if (k && len < 96) d[len++] = ' ';
            for (c = 0; f->lines[k][c] && len < 96; c++) d[len++] = (char)f->lines[k][c];
            if (f->lines[k][c]) return -1;          /* longer than the picker holds */
        }
        d[len] = 0;
        list_entries[i] = (struct x70_picker_entry){f->icon_picker, f->name, d};
        list_ids[i] = f->id;
    }
    list_entries[n] = (struct x70_picker_entry){FILM_NEW_ICON_PICKER, "NEW FILM",
        "Starts a new film from the camera's current film"};
    list_ids[n] = 0;
    list_picker.count = n + 1;
    list_storage.capacity = n + 1;
    list_storage.prepared = 0;
    return 0;
}

static int bind_list(unsigned int row)
{
    if (prepare_list() || x70_picker_bind(&list_picker, &film_overlay_item, row)) return -1;
    return 0;
}

static void list_highlight(const struct x70_picker *picker, unsigned int row)
{
    (void)picker;
    film_editor.selected = (int)row;
    preview_row();
}

/* Mounts the editor's live-view host for the film list; 0 on success. The
 * row's command asks the menu to close for it afterwards. */
static int editor_open(void)
{
    film_editor.previous_film = SHOOTING_FILM;
    film_editor.mode = LIST;
    film_editor.selected = 0;
    film_editor.message = MSG_NONE;
    entry_list_pending = !FM_FilmFiles_ready();
    if (!entry_list_pending && bind_list(0)) return -1;
    film_editor.overlay = x70_canvas_open_host(film_editor_item, &editor_host, SCREEN(LIST)) == 0;
    if (!film_editor.overlay) {
        x70_picker_close(&list_picker);
        return -1;
    }
    x70_canvas_host_set_rows(&editor_host, SCREEN(LIST), entry_list_pending ? 1 : list_picker.count);
    x70_canvas_host_busy(&editor_host, 1);   /* until the first preview, after the menu closes */
    film_editor.item = PREVIEW_PENDING;
    film_editor.waits = 0;
    return 0;
}

static void editor_abandon(void)
{
    x70_canvas_host_close(&editor_host);
    film_editor.overlay = 0;
    x70_picker_close(&list_picker);
}

#ifdef XPP_TARGET
static int editor_activate(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event;
    if (editor_open()) return -1;
    if (x70_menu_close() != 0) {
        editor_abandon();
        return -1;
    }
    film_editor_kick();
    return 1;
}
#else
/* Its own screen takes the display, so the command closes the menu. */
static void editor_run(uint32_t item)
{
    (void)item;
    if (editor_open()) return;
    if (FM_Menu_close() == FM_Result_REJECTED) {
        editor_abandon();
        return;
    }
    film_editor_kick();
}
#endif

static void close_overlay(void)
{
    x70_canvas_host_close(&editor_host);
    film_editor.overlay = 0;
    film_editor.mode = LIST;
    film_editor.selected = film_row();
}

/* Screen changes go through the host, which owns rows and keys. */
static void go(int mode, int row)
{
    film_editor.mode = mode;
    film_editor.selected = row;
    x70_canvas_host_goto_row(&editor_host, SCREEN(mode), (unsigned int)row);
}

/* Back to the film list after a film was saved or discarded: a fresh
 * snapshot (once any reload has finished), at the edited film's row. */
static int list_pending;
enum { SAVE_RELOAD_NONE, SAVE_RELOAD_CATALOG, SAVE_RELOAD_PREVIEW };
static int save_reload_phase;
static void to_list(void)
{
    int row;
    if (!FM_FilmFiles_ready()) {
        /* Entry and successful saves wait; explicit DISCARD/Back can leave. */
        list_pending = 1;
        x70_canvas_host_busy(&editor_host, 1);
        film_editor_kick();
        return;
    }
    if (save_reload_phase == SAVE_RELOAD_CATALOG) {
        /* The catalog is complete. Rebuild from its saved recipe before
         * binding a replacement picker, keeping the saving screen busy
         * through the UI task's real acknowledgement. */
        save_reload_phase = SAVE_RELOAD_PREVIEW;
        preview_end(0);
    }
    if (save_reload_phase == SAVE_RELOAD_PREVIEW &&
        (film_editor.item || !preview_idle())) {
        list_pending = 1;
        x70_canvas_host_busy(&editor_host, 1);
        film_editor_kick();
        return;
    }
    save_reload_phase = SAVE_RELOAD_NONE;
    list_pending = 0;
    x70_canvas_host_busy(&editor_host, 0);
    row = film_row();
    if (bind_list((unsigned int)row)) { go(HOME, ROW_CURVE); return; }
    x70_canvas_host_set_rows(&editor_host, SCREEN(LIST), list_picker.count);
    go(LIST, row);
}

static int open_film(int slot)
{
    int group;
    film_editor.slot = slot;
    film_editor.dirty = 0;
    film_editor.message = MSG_NONE;
    if (slot >= 0) {
        film_editor.film = film_users.films[slot];
        /* Opening a film commits the selection; cancelling list browsing
         * still restores the film from before the editor was opened. */
        film_editor.previous_film = film_editor.film.id;
    } else {
        int id = FM_FilmFiles_newId();
        memset(&film_editor.film, 0, sizeof film_editor.film);
        if (id == FM_FILM_FILES_UNKNOWN) {   /* the list stays; OK again once loaded */
            notice(MSG_BUSY, -1);
            return 0;
        }
        if (id < 0) {
            notice(MSG_FULL, LIST);
            return 0;
        }
        film_editor.film.id = (unsigned int)id;
        FM_FilmDocument_parse(&film_editor.film, "{}", 2);  /* defaults: custom icon, name */
        film_editor.film.recipe = *current_film_recipe();
        film_editor.film.file[0] = 0;
        film_editor.dirty = 1;
    }
    /* A built-in has no card file to merge into: SAVE writes a new file under
     * its own number and name, which then overrides it (or is ignored when
     * unchanged). */
    strcpy(save_source,film_editor.film.builtin ? "" : film_editor.film.file);
    film_editor.saved = film_editor.film.recipe;
    for (group = 0; group < FM_FILM_GROUPS; group++)
        film_editor.sources[group] = FM_FilmSources_ofGroup(&film_editor.film.recipe, group);
    film_editor.mode = HOME;
    film_editor.selected = ROW_CURVE;
    preview_begin();
    return 1;
}

static void discard(void)
{
    film_editor.film.recipe = film_editor.saved;
    film_editor.dirty = 0;
    preview_end(film_editor.slot < 0);      /* an unsaved new film: back to the old film */
    if (!FM_FilmFiles_ready()) {
        /* DISCARD must not trap the owner behind a failed or removed card. */
        list_pending = 0;
        save_reload_phase = SAVE_RELOAD_NONE;
        close_overlay();
        return;
    }
    to_list();
}

static void cycle_source(int group, int step)
{
    int source = film_editor.sources[group], count = FM_FilmSources_count();
    if (source < 0)
        source = step > 0 ? -1 : 0;
    /* Every built-in film is a copy source, HIDE FILMS or not: copying a
     * group selects no film, and hiding only trims the film pickers. The
     * built-in card film (LEICA X) follows the 21 stock and added films. */
    source = (source + step + count) % count;
    FM_FilmEdit_copyGroup(&film_editor.film.recipe, FM_FilmSources_recipe(source), group);
    film_editor.sources[group] = source;
    changed();
}

static void cycle_icon(int step)
{
    int i, current = -1, count = FILM_ICON_NAMES + 1;   /* + custom */
    for (i = 0; i < FILM_ICON_NAMES; i++)
        if (film_icon_names[i].picker == film_editor.film.icon_picker)
            current = i;
    if (current < 0)
        current = FILM_ICON_NAMES;
    current = (current + step + count) % count;
    film_editor.film.icon_letters[0] = 0;
    if (current == FILM_ICON_NAMES) {
        film_editor.film.icon_picker = FILM_CUSTOM_ICON_PICKER;
        film_editor.film.icon_q = FILM_CUSTOM_ICON_Q;
    } else {
        film_editor.film.icon_picker = film_icon_names[current].picker;
        film_editor.film.icon_q = film_icon_names[current].q;
    }
    film_editor.dirty = 1;
}

static void save(int as_new)
{
    struct film_user *f = &film_editor.film;
    int id = FM_FilmFiles_saveId(f->id, as_new, save_source[0] || f->builtin);
    if (id == FM_FILM_FILES_UNKNOWN) {
        notice(MSG_BUSY, EXIT);
        return;
    }
    if (id < 0) {
        notice(MSG_FULL, EXIT);
        return;
    }
    if (as_new) {
        struct film_user *original = loaded_film(f->id);
        if (original)                    /* a copy: the original keeps its saved look */
            original->recipe = film_editor.saved;
        film_editor.slot = -1;
    }
    if (as_new || (unsigned int)id != f->id) {   /* a new file, never one in use */
        f->id = (unsigned int)id;
        f->file[0] = 0;
        f->builtin = 0;
    }
    if (!f->file[0]) (void)FM_FilmDocument_fileName(f, f->file);
    switch (FM_FilmFiles_save(f, save_source, FM_FilmDocument_format)) {
    case FM_FILM_FILES_WORKING: break;
    case FM_FILM_FILES_BUSY: notice(MSG_BUSY, EXIT); return;
    default: notice(MSG_FAILED, EXIT); return;
    }
    film_editor.mode = SAVING;
    x70_canvas_host_busy(&editor_host, 1);
    x70_canvas_host_notice(&editor_host, "SAVING...", X70_DIALOG_INFO);
    film_editor_kick();
}

/* The tick: finish a save, wait for the films, leave the overlay with the
 * saved film selected. */
#define NOTICE_TICKS 6               /* 1.8 s */

/* A message holds the host busy (every key consumed) with the stock live
 * notice for NOTICE_TICKS, then returns to after_notice; SAVING stays busy
 * until the card job finishes. */
static int after_notice = -1;
static void notice(int message, int then)
{
    film_editor.message = message;
    film_editor.notice_ticks = NOTICE_TICKS;
    after_notice = then;
    x70_canvas_host_busy(&editor_host, 1);
    x70_canvas_host_notice(&editor_host, message_text[message],     /* SAVED informs, failures warn */
                           message == MSG_SAVED ? X70_DIALOG_INFO : X70_DIALOG_WARNING);
    film_editor_kick();
}

static void notice_tick(void)
{
    if (!film_editor.notice_ticks || --film_editor.notice_ticks) return;
    film_editor.message = MSG_NONE;
    x70_canvas_host_busy(&editor_host, 0);          /* also clears the notice */
    if (after_notice == LIST) to_list();
    else if (after_notice >= 0) go(after_notice, film_editor.mode == EXIT ? film_editor.selected : 0);
}

static int film_editor_pending(void)
{
    return film_editor.item == APPLY_PENDING || film_editor.item == PREVIEW_PENDING ||
        film_editor.notice_ticks > 0 || list_pending || entry_list_pending ||
        preview_waiting || film_editor.mode == SAVING;
}

static void film_editor_step(void)
{
    flush_preview();
    if (film_editor.item == APPLY_PENDING && preview_idle()) {
        film_editor.item = 0;
        if (film_editor.overlay) x70_canvas_host_busy(&editor_host, 0);
    }
    notice_tick();
    if (list_pending && !film_editor.notice_ticks && FM_FilmFiles_ready())
        to_list();
    if (film_editor.item == PREVIEW_PENDING) {
        if (READ(menu_cursor.active_1368)) {
            if (++film_editor.waits >= CLOSE_WAITS) {   /* stock kept the menu */
                film_editor.item = 0;
                x70_picker_close(&list_picker);
                close_overlay();
            }
            return;
        }
        if (film_editor.waits >= 0) {    /* first tick closed: stock is still tearing down */
            film_editor.waits = -1;
            return;
        }
        if (entry_list_pending) {
            if (!FM_FilmFiles_ready()) return;
            if (bind_list(0)) {
                entry_list_pending = 0;
                film_editor.item = 0;
                close_overlay();
                return;
            }
            entry_list_pending = 0;
            x70_canvas_host_set_rows(&editor_host, SCREEN(LIST), list_picker.count);
        }
        /* The first highlight can enqueue its own UI preview. Keep input
         * owned until that request completes, and preserve its pending tag. */
        if (film_editor.overlay && film_editor.mode == LIST && x70_picker_ready() != 1)
            return;
        if (film_editor.item == PREVIEW_PENDING) {
            film_editor.item = 0;
            x70_canvas_host_busy(&editor_host, 0);
        }
        return;
    }
    if (film_editor.mode != SAVING) return;
    switch (FM_FilmFiles_result()) {
    case FM_FILM_FILES_WORKING: return;
    case FM_FILM_FILES_DONE:            /* saved and read back */
        film_editor.saves += 1;
        film_editor.saved = film_editor.film.recipe;
        film_editor.dirty = 0;
        film_editor.slot = 0;
        save_reload_phase = SAVE_RELOAD_CATALOG;
        film_editor.previous_film = film_editor.film.id; /* also when the list is left */
        film_editor.mode = LIST;
        notice(MSG_SAVED, LIST);
        return;
    case FM_FILM_FILES_BUSY:
        film_editor.mode = EXIT;
        notice(MSG_BUSY, EXIT);
        return;
    default:
        film_editor.mode = EXIT;
        notice(MSG_FAILED, EXIT);
    }
}

void film_editor_tick(void)
{
    film_editor_step();
    if (film_editor_pending()) (void)FM_Work_scheduleAfter(&film_editor_work, TICK_MS);
}

/* ---- keys ---- */


static int rows_of(int mode)
{
    switch (mode) {
    case LIST: return (int)film_users.count + 1;
    case HOME: return HOME_ROWS;
    case CURVE: return 10;
    case COLOUR: return 9;
    case CHROMA: return 2;
    case LUMA: return 14;              /* 5 boosts, 5 saturations, 4 edges */
    case EXIT: return EXIT_ROWS;
    }
    return 1;
}

static void adjust(int step)
{
    struct film_recipe *r = &film_editor.film.recipe;
    int s = film_editor.selected;
    switch (film_editor.mode) {
    case HOME:
        if (s <= ROW_LUMA)
            cycle_source(s, step);
        else
            cycle_icon(step);
        return;
    case CURVE:
        FM_FilmEdit_moveHandle(r, s, 96 * step);
        break;
    case COLOUR:
        FM_FilmEdit_matrixCell(r, s, 8 * step);
        break;
    case CHROMA:
        if (s == 0)
            FM_FilmEdit_saturation(r, 2 * step);
        else
            FM_FilmEdit_rotate(r, step);
        break;
    case LUMA:
        FM_FilmEdit_luma(r, s, step);
        break;
    default:
        return;
    }
    film_editor.sources[film_editor.mode - CURVE] = -1;
    changed();
}

/* ---- host callbacks (lib/menu canvas-host owns rows and keys) ---- */

#define STAY ((struct x70_host_action){X70_HOST_STAY, 0, 0})
#define CLOSE ((struct x70_host_action){X70_HOST_CLOSE, 0, 0})
static struct x70_host_action go_to(int mode, int row)
{
    film_editor.mode = mode;
    film_editor.selected = row;
    return (struct x70_host_action){X70_HOST_GOTO, SCREEN(mode), (unsigned int)row};
}

static struct x70_host_action on_highlight(const struct x70_host_event *e)
{
    film_editor.keys += 1;
    if (film_editor.mode == LIST)
        x70_picker_select(&list_picker, e->row);   /* list_highlight previews a changed row */
    else
        film_editor.selected = (int)e->row;
    return STAY;
}

static struct x70_host_action on_activate(const struct x70_host_event *e)
{
    int s = (int)e->row;
    film_editor.keys += 1;
    switch (film_editor.mode) {
    case LIST: {
        const struct film_user *f = s < (int)list_picker.count && list_ids[s] ? film_user_find(list_ids[s]) : 0;
        if (!open_film(f ? (int)(f - film_users.films) : -1)) return STAY;
        x70_picker_close(&list_picker);
        return go_to(HOME, ROW_CURVE);
    }
    case HOME:
        return s <= ROW_LUMA ? go_to(CURVE + s, 0) : STAY;
    case EXIT:
        if (s == EXIT_SAVE || s == EXIT_SAVE_AS) { save(s == EXIT_SAVE_AS); return STAY; }
        if (s == EXIT_DISCARD) { discard(); return STAY; }   /* discard goes to the list */
        return go_to(HOME, ROW_CURVE);
    }
    return STAY;                         /* a fine-tune panel: OK does nothing */
}

static struct x70_host_action on_back(const struct x70_host_event *e)
{
    (void)e;
    film_editor.keys += 1;
    switch (film_editor.mode) {
    case LIST:                           /* leave the editor: the camera's film as before */
        if (SHOOTING_FILM != film_editor.previous_film) {
            request_preview(film_editor.previous_film);
        }
        x70_picker_close(&list_picker);
        film_editor.overlay = 0;
        film_editor.mode = LIST;
        return CLOSE;
    case HOME:
        return go_to(EXIT, film_editor.dirty ? EXIT_SAVE : EXIT_DISCARD);
    case EXIT:
        return go_to(HOME, ROW_CURVE);
    }
    return go_to(HOME, film_editor.mode - CURVE);   /* a fine-tune panel */
}

static struct x70_host_action on_choice(const struct x70_host_event *e)
{
    (void)e;
    return STAY;
}

/* HOME LEFT/RIGHT: each step copies the zone from the next or previous
 * built-in film (or cycles the icon), committed at once. */
static int home_inline(unsigned int row, unsigned int key, unsigned int phase, void *user)
{
    (void)phase; (void)user;
    film_editor.keys += 1;
    film_editor.selected = (int)row;
    adjust(key == KEY_RIGHT ? 1 : -1);
    x70_canvas_changed(~0u);
    return (int)row;
}

/* The same compiled capacities, callback and working fields drive the UI and
 * its immutable inline-choice coverage contract. */
#define SOURCE_CHOICE(name,group) X70_WALKTHROUGH_INLINE(name, &editor_host, SCREEN(HOME), group, home_inline, FM_FILM_SOURCES, &film_editor.sources[group], 0, 0, 0, 0)
SOURCE_CHOICE(film_tone_source, FM_FILM_GROUP_CURVE);
SOURCE_CHOICE(film_colour_source, FM_FILM_GROUP_MATRIX);
SOURCE_CHOICE(film_chroma_source, FM_FILM_GROUP_CHROMA);
SOURCE_CHOICE(film_luma_source, FM_FILM_GROUP_LUMA);
X70_WALKTHROUGH_INLINE(film_icon_choice, &editor_host, SCREEN(HOME), ROW_ICON,
    home_inline, FILM_ICON_NAMES + 1, &film_editor.film.icon_picker,
    &film_icon_names[0].picker, sizeof film_icon_names[0], FILM_ICON_NAMES, FILM_CUSTOM_ICON_PICKER);

/* A fine-tune panel's focused graph: UP/DOWN choose the item (wrapping),
 * LEFT/RIGHT adjust it; repeats keep adjusting. */
static int panel_input(unsigned int key, unsigned int phase, void *user)
{
    (void)phase; (void)user;
    film_editor.keys += 1;
    if (key == KEY_UP || key == KEY_DOWN) {
        int n = rows_of(film_editor.mode);
        film_editor.selected = (film_editor.selected + (key == KEY_UP ? n - 1 : 1)) % n;
    } else {
        adjust(key == KEY_RIGHT ? 1 : -1);
    }
    x70_canvas_changed(~0u);
    x70_menu_redraw();
    return 1;
}

/* ---- drawing ---- */

/* OSD coordinates: x runs 0..640 (shown 1.125 times wider on the 720-pixel
 * LCD), y 0..480. Text is the stock film-picker font (lib/menu
 * x70_canvas_text): black ink takes the card NAME role, other ink the
 * white VALUE role, both 30 high. A call's y is the top of a 46-high line
 * (the stock ASCII line the layout was drawn for); the glyphs sit 10 below.
 * Each call takes the next slot of a pool reset every pass, so a slot keeps
 * its text until the next pass re-reads it (text_fn). */
#define TEXT_SLOTS 48
struct dyn_text { struct x70_text_resource res; char text[48]; };
static struct dyn_text dyn_text[TEXT_SLOTS];
static int dyn_next;

static const char *dyn_text_fn(const struct x70_text_resource *resource)
{
    return ((const struct dyn_text *)resource)->text;
}

static void text_role(enum x70_canvas_text_role role, int x, int y, const char *label,
                      enum x70_canvas_text_align align)
{
    struct dyn_text *d;
    int n;
    if (dyn_next >= TEXT_SLOTS || !label[0]) return;
    d = &dyn_text[dyn_next++];
    for (n = 0; label[n] && n < (int)sizeof d->text - 1; n++) d->text[n] = label[n];
    d->text[n] = 0;
    d->res.magic = X70_TEXT_RESOURCE_MAGIC;
    d->res.text = 0;
    d->res.text_fn = dyn_text_fn;
    x70_canvas_text(role, x, y + 10, &d->res, align);
}

static void text_at(int x, int y, const char *label, int ink, enum x70_canvas_text_align align)
{
    text_role(ink == BLACK ? X70_CANVAS_TEXT_NAME : X70_CANVAS_TEXT_VALUE, x, y, label, align);
}

static void text_on(int x, int y, const char *label, int ink, int paper, int paper_alpha)
{
    (void)paper; (void)paper_alpha;
    text_at(x, y, label, ink, X70_CANVAS_TEXT_LEFT);
}

static void text(int x, int y, const char *label, int selected)
{
    text_on(x, y, label, selected ? BLACK : WHITE, selected ? WHITE : BLACK, selected ? 255 : 0);
}

static void rect_a(int x0, int y0, int x1, int y1, int colour, int alpha)
{
    overlay_fill_pixel_rectangle(x0, y0, x1, y1, BANK, colour, (unsigned char)alpha);
}

static void rect(int x0, int y0, int x1, int y1, int colour)
{
    rect_a(x0, y0, x1, y1, colour, 255);
}

/* Selection band behind a text line at y. */
static void band(int x0, int x1, int y)
{
    rect(x0, y + 6, x1, y + 48, WHITE);
}

/* ---- graphics: lib/menu canvas slots (x70_canvas.h) ----
 * Slot-local coordinates in the slot's region; INK is the slot's text colour
 * (black on a white tile, white on the dark panels); ACCENT the selection. */
enum { SLOT_THUMB0, SLOT_THUMB1, SLOT_THUMB2, SLOT_THUMB3, SLOT_CURVE, SLOT_MATRIX, SLOT_CHROMA, SLOT_LUMA, SLOTS };

static void plot_fill(void *context, int x, int y, int w, int h,
                      enum FM_FilmPlotRole role, unsigned int alpha)
{
    x70_canvas_fill(context, x, y, w, h,
                    role == FM_FILM_PLOT_ACCENT ? X70_CANVAS_ACCENT : X70_CANVAS_INK, alpha);
}

static struct FM_FilmPlot plot_sink(const struct x70_canvas_context *c)
{
    return (struct FM_FilmPlot){c->region.width, c->region.height, (void *)c, plot_fill};
}

static void draw_curve(const struct x70_canvas_context *c, const struct film_recipe *r, int handle, int thumb)
{
    const struct FM_FilmPlot plot = plot_sink(c);
    FM_FilmPlot_curve(&plot, r, &film_editor.saved, handle, thumb);
}

/* Home thumbnails: slot N is zone N, ink by whether its tile is selected. */
static struct x70_canvas_colors thumb_colors[4];
static void slot_thumb(const struct x70_canvas_context *c, void *user)
{
    const struct film_recipe *r = &film_editor.film.recipe;
    const struct FM_FilmPlot plot = plot_sink(c);
    switch ((int)(long)user) {
    case FM_FILM_GROUP_CURVE: draw_curve(c, r, -1, 1); break;
    case FM_FILM_GROUP_MATRIX: FM_FilmPlot_matrix(&plot, r, 1); break;
    case FM_FILM_GROUP_CHROMA: FM_FilmPlot_chroma(&plot, r, 1); break;
    case FM_FILM_GROUP_LUMA: FM_FilmPlot_luma(&plot, r, -1, 1); break;
    }
}
static void slot_curve(const struct x70_canvas_context *c, void *user)
{ (void)user; draw_curve(c, &film_editor.film.recipe, film_editor.selected, 0); }
static void slot_matrix(const struct x70_canvas_context *c, void *user)
{
    const struct FM_FilmPlot plot = plot_sink(c);
    (void)user;
    FM_FilmPlot_matrix(&plot, &film_editor.film.recipe, 0);
}
static void slot_chroma(const struct x70_canvas_context *c, void *user)
{
    const struct FM_FilmPlot plot = plot_sink(c);
    (void)user;
    FM_FilmPlot_chroma(&plot, &film_editor.film.recipe, 0);
}
static void slot_luma(const struct x70_canvas_context *c, void *user)
{
    int s = film_editor.selected;
    (void)user;
    const struct FM_FilmPlot plot = plot_sink(c);
    FM_FilmPlot_luma(&plot, &film_editor.film.recipe, s < 10 ? s % 5 : -1, 0);
}

/* Home tiles: one row per zone, its name, source film and thumbnail. */
#define TILE_X0 80               /* lib/menu overlay bodies: x >= 80, y >= 72, width <= 540 */
#define TILE_X1 618
#define TILE_TOP 72
#define TILE_PITCH 60
#define TILE_H 54
#define THUMB_X 562
#define SOURCE_X 336             /* source column if the stock font cannot be measured */

static int home_body(void *user, struct x70_canvas_rect *body)
{
    (void)user;
    body->x = TILE_X0; body->y = TILE_TOP; body->width = TILE_X1 - TILE_X0; body->height = 4 * TILE_PITCH;
    return 1;
}
static int panel_body(void *user, struct x70_canvas_rect *body)
{
    (void)user;
    body->x = 0; body->y = PANEL_Y0; body->width = 640; body->height = PANEL_Y1 - PANEL_Y0;
    return 1;
}

/* ink, paper, accent, dim, selected ink, selected paper */
static const struct x70_canvas_colors panel_colors = {{WHITE, BLACK, ACCENT, WHITE, BLACK, WHITE}};
#define THUMB(n) {.inset = {THUMB_X - TILE_X0, (n) * TILE_PITCH + 4, 52, TILE_H - 8}, .user = (void *)(n), \
                  .draw = slot_thumb, .body_fn = home_body, .colors = &thumb_colors[n]}
static const struct x70_canvas editor_slots[SLOTS] = {
    THUMB(0), THUMB(1), THUMB(2), THUMB(3),
    [SLOT_CURVE]  = {.input = panel_input, .inset = {40, 16, 330, 180},  .draw = slot_curve,  .body_fn = panel_body, .colors = &panel_colors},
    [SLOT_MATRIX] = {.input = panel_input, .inset = {470, 30, 140, 140}, .draw = slot_matrix, .body_fn = panel_body, .colors = &panel_colors},
    [SLOT_CHROMA] = {.input = panel_input, .inset = {490, 32, 120, 120}, .draw = slot_chroma, .body_fn = panel_body, .colors = &panel_colors},
    [SLOT_LUMA]   = {.input = panel_input, .inset = {40, 14, 560, 96},  .draw = slot_luma,   .body_fn = panel_body, .colors = &panel_colors},
};

#define THUMBS ((1u << SLOT_THUMB0) | (1u << SLOT_THUMB1) | (1u << SLOT_THUMB2) | (1u << SLOT_THUMB3))
static const struct x70_canvas_screen editor_screens[] = {
    {.id = SCREEN(LIST), .rows = 1, .flags = X70_CANVAS_SCREEN_WRAP},   /* rows follow the card films */
    {.id = SCREEN(HOME), .rows = HOME_ROWS, .slots = THUMBS, .inline_choice = home_inline, .flags = X70_CANVAS_SCREEN_WRAP},
    {.id = SCREEN(CURVE), .slots = 1u << SLOT_CURVE, .focus = SLOT_CURVE + 1},
    {.id = SCREEN(COLOUR), .slots = 1u << SLOT_MATRIX, .focus = SLOT_MATRIX + 1},
    {.id = SCREEN(CHROMA), .slots = 1u << SLOT_CHROMA, .focus = SLOT_CHROMA + 1},
    {.id = SCREEN(LUMA), .slots = 1u << SLOT_LUMA, .focus = SLOT_LUMA + 1},
    {.id = SCREEN(EXIT), .rows = EXIT_ROWS, .flags = X70_CANVAS_SCREEN_WRAP},
};
static const struct x70_canvas_live_host editor_host = {
    .overlay = &film_overlay_item, .slots = editor_slots, .slot_count = SLOTS,
    .screens = editor_screens, .screen_count = sizeof editor_screens / sizeof editor_screens[0],
    .callbacks = {on_highlight, on_activate, on_back, on_choice},
};

/* Draw the selected slots between a screen's background and its text. */
static void render_slots(unsigned int mask)
{
    unsigned int n;                      /* the host mounted and selected them */
    for (n = 0; n < SLOTS; n++)
        if (mask & (1u << n)) x70_canvas_render(n);
}

/* ---- words ---- */

/* Display names of the built-in films and icon-only artwork, in film_icon_names order,
 * at most 12 characters so they fit beside the zone names on home tiles. */
static const char *const film_display[FILM_ICON_NAMES] = {
    "PROVIA", "VELVIA", "ASTIA", "CLASSIC CHR.", "PRO NEG. HI", "PRO NEG. STD",
    "MONOCHROME", "MONO + YE", "MONO + R", "MONO + G", "SEPIA", "ETERNA",
    "ETERNA BLEACH", "CLASSIC NEG.", "NOSTALGIC", "REALA ACE",
    "NEUTRAL", "ACROS", "ACROS + YE", "ACROS + R", "ACROS + G", "LEICA X",
};

/* A built-in card film's name for the home tile: upper case, without a
 * "(approx.)" qualifier (older names), at most 12 characters ("ACROS + YE",
 * "LEICA X"). */
static const char *builtin_source_name(int builtin)
{
    static char names[FM_FILM_BUILT_INS][13];
    const char *name = FM_filmBuiltIns.films[builtin].name;
    char *out = names[builtin];
    int i;
    for (i = 0; name[i] && name[i] != '(' && i < 12; i++)
        out[i] = name[i] >= 'a' && name[i] <= 'z' ? (char)(name[i] - 32) : name[i];
    while (i > 0 && out[i - 1] == ' ')
        i--;
    out[i] = 0;
    return out;
}

static const char *source_name(int group)
{
    int source = film_editor.sources[group];
    if (source < 0)
        return "EDITED";
    return source < FILM_SOURCE_COUNT ? film_display[source] :
        builtin_source_name(source - FILM_SOURCE_COUNT);
}

static const char *icon_name(void)
{
    int k;
    for (k = 0; k < FILM_ICON_NAMES; k++)
        if (film_icon_names[k].picker == film_editor.film.icon_picker)
            return film_display[k];
    return "CARD FILM";
}

/* Small formatter: appends to out at *n (bounded by cap). */
static void put_s(char *out, int *n, int cap, const char *s)
{
    while (*s && *n < cap - 1) out[(*n)++] = *s++;
    out[*n] = 0;
}
static void put_i(char *out, int *n, int cap, int v, int sign)
{
    char d[12]; int k = 0, u = v < 0 ? -v : v;
    if (v < 0) put_s(out, n, cap, "-"); else if (sign && v > 0) put_s(out, n, cap, "+");
    do { d[k++] = (char)('0' + u % 10); u /= 10; } while (u);
    while (k && *n < cap - 1) out[(*n)++] = d[--k];
    out[*n] = 0;
}
/* value/den with two decimals, e.g. x0.88. */
static void put_fixed(char *out, int *n, int cap, int value, int den, int sign)
{
    int hundredths = (value * 100 + (value < 0 ? -den / 2 : den / 2)) / den, u = hundredths < 0 ? -hundredths : hundredths;
    if (hundredths < 0) put_s(out, n, cap, "-"); else if (sign && hundredths > 0) put_s(out, n, cap, "+");
    put_i(out, n, cap, u / 100, 0);
    put_s(out, n, cap, ".");
    put_i(out, n, cap, u / 10 % 10, 0);
    put_i(out, n, cap, u % 10, 0);
}

static void upper(char *out, const char *in, int cap)
{
    int i;
    for (i = 0; in[i] && i < cap - 1; i++) out[i] = in[i] >= 'a' && in[i] <= 'z' ? (char)(in[i] - 32) : in[i];
    out[i] = 0;
}

/* ---- screen parts ---- */

/* Stock film-picker plates (lib/menu x70_canvas_plate: fixed stock paints),
 * inclusive corners as rect(). */
static void plate(enum x70_canvas_plate_role role, int x0, int y0, int x1, int y1)
{
    struct x70_canvas_rect r = {x0, y0, x1 - x0 + 1, y1 - y0 + 1};
    x70_canvas_plate(role, &r);
}

/* Right-aligned text ending at x, and centred text. */
static void text_right(int x, int y, const char *t, int ink)
{
    text_at(x, y, t, ink, X70_CANVAS_TEXT_RIGHT);
}
static void text_centre(int x, int y, const char *t, int ink)
{
    text_at(x, y, t, ink, X70_CANVAS_TEXT_CENTRE);
}

/* Stock picker look: the title plate, white TITLE text (clipped at 330),
 * and optionally a right-aligned VALUE at the plate's end. */
static void title_bar2(const char *t, const char *right)
{
    int w = x70_canvas_text_width(X70_CANVAS_TEXT_TITLE, t);
    plate(X70_CANVAS_PLATE_TITLE, 40, 8, right ? 620 : w > 0 && 54 + w + 24 > 440 ? 54 + w + 24 : 440, 44);
    text_role(X70_CANVAS_TEXT_TITLE, 54, -4, t, X70_CANVAS_TEXT_LEFT);
    if (right) text_role(X70_CANVAS_TEXT_VALUE, 606, -4, right, X70_CANVAS_TEXT_RIGHT);
}
static void title_bar(const char *t) { title_bar2(t, 0); }

/* The screen's name, with the film's name (* while unsaved) at the right;
 * screens without a name of their own take the film's name as the title. */
static void film_title(const char *screen)
{
    char line[FILM_NAME_MAX + 2], name[FILM_NAME_MAX + 1];
    int n = 0;
    upper(name, film_editor.film.name, sizeof name);
    put_s(line, &n, sizeof line, name);
    if (film_editor.dirty) put_s(line, &n, sizeof line, "*");
    if (screen[0]) title_bar2(screen, line);
    else title_bar(line);
}

/* Key guide: the stock shooting footer with stock key glyphs
 * (x70_canvas_help_bar). */
#define UP_DOWN(label) {X70_CANVAS_HINT_UP, 0}, {X70_CANVAS_HINT_DOWN, label}
#define LEFT_RIGHT(label) {X70_CANVAS_HINT_DIAL, label}
#define KEY(k, label) {X70_CANVAS_HINT_##k, label}
#define HELP(...) do { static const struct x70_canvas_hint h_[] = {__VA_ARGS__}; \
                       if (x70_canvas_help_bar(h_, sizeof h_ / sizeof h_[0]) == -2) \
                           film_editor.help_overflows += 1; } while (0)   /* -2: too wide, nothing drawn */

/* HOME: a tile per zone (mockup 2): name, source film, thumbnail. */
static void draw_home(void)
{
    static const char *const names[HOME_ROWS] = {"TONE CURVE", "COLOR", "SATURATION", "BRIGHT SAT", "ICON"};
    int i, s = film_editor.selected, source_x = 0;
    unsigned int thumbs = 0;
    film_title("");
    for (i = 0; i < HOME_ROWS; i++) {    /* sources start past the widest name */
        int w = x70_canvas_text_width(X70_CANVAS_TEXT_VALUE, names[i]);
        if (w > source_x) source_x = w;
    }
    source_x = source_x > 0 ? TILE_X0 + 14 + source_x + 28 : SOURCE_X;
    for (i = 0; i < HOME_ROWS; i++) {
        int y = TILE_TOP + i * TILE_PITCH, sel = i == s, ink = sel ? BLACK : WHITE;
        if (sel) plate(X70_CANVAS_PLATE_NAME, TILE_X0, y, TILE_X1, y + TILE_H);
        else plate(X70_CANVAS_PLATE_BAND, TILE_X0, y, TILE_X1, y + TILE_H);
        text_on(TILE_X0 + 14, y + 4, names[i], ink, BLACK, 0);
        text_on(source_x, y + 4, i <= ROW_LUMA ? source_name(i) : icon_name(), ink, BLACK, 0);
        if (i <= ROW_LUMA) {
            thumb_colors[i] = (struct x70_canvas_colors){{ink, sel ? WHITE : BLACK, ACCENT, ink, BLACK, WHITE}};
            thumbs |= 1u << (SLOT_THUMB0 + i);
        }
    }
    rect(TILE_X0 - 8, TILE_TOP + s * TILE_PITCH + 16, TILE_X0 - 3, TILE_TOP + s * TILE_PITCH + TILE_H - 16, ACCENT);   /* the picker's red marker */
    render_slots(thumbs);
    if (s <= ROW_LUMA) HELP(LEFT_RIGHT("SOURCE"), KEY(OK, "TUNE"), KEY(BACK, 0));
    else HELP(LEFT_RIGHT("ICON"), KEY(BACK, 0));
}

/* Fine-tune panels over the lower part of live view. */
static void panel(void)
{
    plate(X70_CANVAS_PLATE_BAND, 0, PANEL_Y0, 640, PANEL_Y1);
}

/* A stock-style scale: ticks and a red mark at value within lo..hi. */
static void scale_bar(int x0, int x1, int y, int value, int lo, int hi, int ink)
{
    int k, mx;
    rect(x0, y, x1, y + 1, ink);
    for (k = 0; k <= 10; k++) {
        int x = x0 + (x1 - x0) * k / 10;
        rect(x, y - (k == 5 ? 7 : 4), x + 1, y + 4, ink);
    }
    if (value < lo) value = lo;
    if (value > hi) value = hi;
    mx = x0 + (int)((long long)(x1 - x0) * (value - lo) / (hi - lo));
    rect(mx - 4, y - 12, mx + 4, y - 5, ACCENT);
}

static void draw_tune(void)
{
    static const char *const titles[4] = {"TONE CURVE", "COLOR", "SATURATION / HUE", "BRIGHT SAT"};
    struct film_recipe *r = &film_editor.film.recipe;
    char line[40];
    int i, n, s = film_editor.selected;
    film_title(titles[film_editor.mode - CURVE]);
    panel();
    switch (film_editor.mode) {
    case CURVE: {
        int out = (r->points[3 * s] * 100 + 8191) / 16383;
        render_slots(1u << SLOT_CURVE);
        n = 0; put_s(line, &n, sizeof line, "POINT "); put_i(line, &n, sizeof line, s + 1, 0);
        put_s(line, &n, sizeof line, "/10");
        text_on(400, PANEL_Y0 + 14, line, X70_TEXT_NAME, BLACK, 0);
        n = 0; put_s(line, &n, sizeof line, "OUTPUT "); put_i(line, &n, sizeof line, out, 0);
        put_s(line, &n, sizeof line, "%");
        text_on(400, PANEL_Y0 + 62, line, WHITE, BLACK, 0);
        text_on(400, PANEL_Y0 + 140, "GRAY: SAVED", WHITE, BLACK, 0);
        HELP(UP_DOWN("POINT"), LEFT_RIGHT("MOVE"), KEY(BACK, 0));
        break;
    }
    case COLOUR: {
        static const char *const rgb[3] = {"R", "G", "B"};
        text_on(14, PANEL_Y0 - 2, "OUT", X70_TEXT_NAME, BLACK, 0);
        for (i = 0; i < 3; i++) {           /* output row = mix of the input columns */
            text_centre(58 + i * 132 + 62, PANEL_Y0 - 2, rgb[i], WHITE);
            text_on(24, PANEL_Y0 + 40 + i * 50, rgb[i], WHITE, BLACK, 0);
        }
        for (i = 0; i < 9; i++) {
            int x = 58 + (i % 3) * 132, y = PANEL_Y0 + 40 + (i / 3) * 50, sel = i == s;
            rect_a(x, y + 6, x + 124, y + 46, sel ? WHITE : BLACK, sel ? 255 : 120);
            n = 0; put_fixed(line, &n, sizeof line, r->matrix[i], 1024, 0);
            text_right(x + 116, y, line, sel ? BLACK : WHITE);
        }
        render_slots(1u << SLOT_MATRIX);
        text_centre(470 + 70, PANEL_Y0 + 168, "COLORS", WHITE);
        HELP(UP_DOWN("CELL"), LEFT_RIGHT("VALUE"), KEY(BACK, 0));
        break;
    }
    case CHROMA: {
        int sat = FM_FilmEdit_chromaScale(r);
        int hue = FM_FilmEdit_hueTenths(r);
        for (i = 0; i < 2; i++) {
            int y = PANEL_Y0 + 20 + i * 96, sel = i == s;
            if (sel) rect(16, y + 4, 460, y + 88, WHITE);   /* the focused control */
            text_on(30, y + 2, i ? "HUE" : "SATURATION", sel ? BLACK : WHITE, BLACK, 0);
            n = 0;
            if (i) { put_i(line, &n, sizeof line, hue / 10, 1); put_s(line, &n, sizeof line, "."); put_i(line, &n, sizeof line, (hue < 0 ? -hue : hue) % 10, 0); put_s(line, &n, sizeof line, " DEG"); }
            else { put_s(line, &n, sizeof line, "x"); put_fixed(line, &n, sizeof line, sat, 1024, 0); }
            text_right(448, y + 2, line, sel ? BLACK : WHITE);
            scale_bar(180, 440, y + 70, i ? hue : sat, i ? -300 : 0, i ? 300 : 2048, sel ? BLACK : WHITE);
        }
        render_slots(1u << SLOT_CHROMA);
        text_centre(490 + 60, PANEL_Y0 + 152, "CHROMA", WHITE);
        HELP(UP_DOWN("PICK"), LEFT_RIGHT("ADJUST"), KEY(BACK, 0));
        break;
    }
    case LUMA: {
        int kind = s < 5 ? 0 : s < 10 ? 1 : 2, band_no = s < 10 ? s % 5 : s - 10;
        int lo = band_no ? r->bounds[band_no - 1] : 0, hi = band_no < 4 ? r->bounds[band_no] - 1 : 255;
        render_slots(1u << SLOT_LUMA);
        n = 0;
        put_s(line, &n, sizeof line, kind < 2 ? "BAND " : "EDGE "); put_i(line, &n, sizeof line, band_no + 1, 0);
        put_s(line, &n, sizeof line, kind < 2 ? " OF 5" : " OF 4");
        text_on(40, PANEL_Y0 + 112, line, WHITE, BLACK, 0);
        if (kind < 2) {                  /* the band's tones, or none when its edges meet */
            n = 0;
            if (hi < lo) put_s(line, &n, sizeof line, "NO TONES");
            else {
                put_s(line, &n, sizeof line, "TONES "); put_i(line, &n, sizeof line, lo, 0);
                put_s(line, &n, sizeof line, "-"); put_i(line, &n, sizeof line, hi, 0);
            }
            text_right(600, PANEL_Y0 + 112, line, WHITE);
        }
        text_on(40, PANEL_Y0 + 156, kind == 0 ? "BRIGHT BOOST" : kind == 1 ? "SATURATION" : "EDGE AT Y", WHITE, BLACK, 0);
        n = 0;
        if (kind == 0) put_i(line, &n, sizeof line, r->corrections[band_no], 1);
        else if (kind == 1) { put_s(line, &n, sizeof line, "x"); put_fixed(line, &n, sizeof line, r->gains[band_no], 256, 0); }
        else put_i(line, &n, sizeof line, r->bounds[band_no], 0);
        text_right(600, PANEL_Y0 + 156, line, WHITE);
        HELP(UP_DOWN("ITEM"), LEFT_RIGHT("ADJUST"), KEY(BACK, 0));
        break;
    }
    }
}

/* EXIT: a stock value-list popup (mockup 9). */
static void draw_exit(void)
{
    static const char *const rows[EXIT_ROWS] = {"SAVE", "SAVE AS NEW", "DISCARD", "KEEP EDITING"};
    char line[24], name[FILM_NAME_MAX + 1];
    int i, n, s = film_editor.selected, saving = film_editor.mode == SAVING, id = FM_FilmFiles_newId();
    title_bar("SAVE CHANGES?");
    upper(name, film_editor.film.name, sizeof name);
    rect(110, 100, 530, 150, BLACK);
    text_on(126, 98, saving ? "SAVING..." : name, WHITE, BLACK, 0);
    plate(X70_CANVAS_PLATE_BAND, 110, 150, 530, 150 + EXIT_ROWS * 52 + 8);
    for (i = 0; i < EXIT_ROWS; i++) {
        int y = 154 + i * 52, sel = i == s && !saving;
        if (sel) band(110, 530, y);
        text_on(128, y, rows[i], sel ? BLACK : WHITE, BLACK, 0);
        n = 0;
        if (i == EXIT_SAVE && film_editor.slot >= 0) put_i(line, &n, sizeof line, (int)film_editor.film.id, 0);
        if (i == EXIT_SAVE_AS && id >= 0) put_i(line, &n, sizeof line, id, 0);
        if (n) text_right(514, y, line, sel ? BLACK : X70_TEXT_NAME);
    }
    HELP(UP_DOWN("CHOOSE"), KEY(OK, "SET"), KEY(BACK, "EDIT"));
}

static void overlay_draw(const struct x70_menu_item *item)
{
    (void)item;
    film_editor.draws += 1;
    dyn_next = 0;
    if (film_editor.mode == LIST) {      /* the stock picker draws the list */
        x70_canvas_host_draw_notice(&editor_host);
        return;
    }
    if (film_editor.mode == HOME) draw_home();
    else if (film_editor.mode >= CURVE && film_editor.mode <= LUMA) draw_tune();
    else if (film_editor.mode == EXIT || film_editor.mode == SAVING) draw_exit();
    x70_canvas_host_draw_notice(&editor_host);   /* the notice, when one is open, last: on top */
}

#ifdef XPP_TARGET
/* The X-Processor Pro frontend reads stock's menus directly and links no
 * menu tree, so its row stays a hand-written lib/menu record. */
X70_MENU_ITEM(film_editor_item, COMMAND) = {
    .parent_item = &fujimod_page_item, .key = EDITOR_KEY,
    .label = "FILM EDITOR", .rows = 1, .activate = editor_activate,
};
#else
FM_ACTION(film_editor, .label = "FILM EDITOR", .run = editor_run);
FM_MENU(film_editor, COMMAND(film_editor));
/* MONOCHROMATIC COLOR and GRAIN EFFECT are attached there with no ORDER, so
 * the editor follows them, where its old key placed it. */
FM_MENU_ATTACH(film_editor, AFTER(shooting_film_simulation), ORDER(10));
#endif

/* The live-view overlay the canvas host opens (shooting info hidden as in
 * the stock film picker): its draw only; the host owns its keys. */
static const struct x70_menu_item film_overlay_item = {
    .label = "FILM EDITOR", .draw = overlay_draw,
};

FM_FEATURE("FILM EDITOR");
