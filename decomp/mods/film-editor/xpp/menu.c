/* Native I.Q. pages for card film drafts. The menu owns the draft and the
 * save transaction. Only the live publisher sees an uncommitted recipe. */
#include <string.h>
#include "x70mod.h"
#include "x70_menu.h"
#include "xpp_menu_entries.h"
#include "xpp_stock_feel_icons.h"
#include "fm_cardio.h"
#include "x70_lifetime.h"
#include "fm_features.h"
#include "fm_camera_state.h"
#include "fm_text_entry.h"
#include "film_sims.h"
#include "fm_film_document.h"
#include "fm_film_edit.h"
#include "fm_film_files.h"
#include "editor.h"
#include "surface.h"

#pragma weak Focalized_xt20FilmEditorOpen
#pragma weak Focalized_xt20FilmEditorClose

#define BACK_KEYS ((1u << 4) | (1u << 9))
#define AMOUNTS 5

extern struct xpp_menu_list ui_shooting_menu_node;
extern volatile unsigned char menu_open;

enum { LIST, EDIT };
enum { SHADOWS, HIGHLIGHTS, SATURATION, CONTROLS, NAME = CONTROLS, PREVIEW, SAVE, CANCEL, EDIT_ROWS };
enum { READY, SAVING, SAVED, BUSY, FULL, FAILED };

static const char *const amounts[AMOUNTS] = { "-2", "-1", "0", "+1", "+2" };
enum { EDITOR_TITLE = FAILED + 1, NEW_FILM, RESUME_EDITING, PROVIA, EDIT_NAME };
const char FM_FilmEditor_labels[][16] = {
    [READY] = " ", [SAVING] = "SAVING", [SAVED] = "SAVED",
    [BUSY] = "CARD BUSY", [FULL] = "FILMS FULL", [FAILED] = "FILE ERROR",
    [EDITOR_TITLE] = "FILM EDITOR", [NEW_FILM] = "NEW FILM",
    [RESUME_EDITING] = "RESUME EDITING", [PROVIA] = "PROVIA",
    [EDIT_NAME] = "EDIT NAME",
};

static struct film_recipe original;
static struct film_user draft;
static int values[CONTROLS];
static unsigned int from_file, saving, status, media_epoch, name_available, surface_available;
enum { CLOSED, EDITING, REVIEWING, SURFACE };
static enum FM_FilmEditorPanel panel;
static int selected, home;
enum { SOURCE_DRAFT = -2, SOURCE_EDITED = -1, SOURCE_PROVIA = 0 };
static int sources[FM_FILM_EDITOR_ROWS];
_Static_assert((1u << FM_FILM_GROUP_CURVE) == FILM_AUTHORED_CURVE &&
               (1u << FM_FILM_GROUP_MATRIX) == FILM_AUTHORED_MATRIX &&
               (1u << FM_FILM_GROUP_CHROMA) == FILM_AUTHORED_CHROMA &&
               (1u << FM_FILM_GROUP_LUMA) == FILM_AUTHORED_LUMA, "source group ordering");
static X70_SHARED unsigned int preview_state;
static struct x70_timer timer;
char FM_FilmEditor_title[FILM_NAME_MAX + 1];
char FM_FilmEditor_names[FILM_USER_CAPACITY][FILM_NAME_MAX + 1];
static unsigned char entry_ids[FILM_USER_CAPACITY];
static unsigned int entry_count;

static void advance_save(void);
extern void xpp_menu_labels_changed(void) __attribute__((weak));
extern volatile unsigned char FM_FilmCards_publishNow;    /* lib/films/picker/xpp/cards.c */
static void rebuild_list(void);
static int reviewing(void);
static void reset_sources(void);

static unsigned int page(unsigned int index)
{
    return FM_Menu_filmEditorBase() + index;
}

int FM_FilmEditor_previewAllowed(void)
{
    unsigned int state = __atomic_load_n(&preview_state, __ATOMIC_ACQUIRE);
    return state == SURFACE || (state == REVIEWING ? !menu_open : state == EDITING && xpp_menu_dynamic_in_use(page(EDIT)));
}

static void end_preview(void)
{
    __atomic_store_n(&preview_state, CLOSED, __ATOMIC_RELEASE);
    if (Focalized_xt20FilmEditorClose) Focalized_xt20FilmEditorClose();
    FM_FilmEditor_preview(0);
}

static void leave_rec(void)
{
    int mode = FM_CameraState_mode();
    if ((mode == FM_CAMERA_STATE_PLAYBACK || FM_CameraState_setupMode(mode)) &&
        __atomic_load_n(&preview_state, __ATOMIC_RELAXED) != CLOSED)
        end_preview();
}
FM_ON(FM_CameraStateChanged, leave_rec);

static void update_draft(void)
{
    struct film_recipe *r = &draft.recipe;

    memcpy(r->points, original.points, sizeof r->points);
    memcpy(r->segments, original.segments, sizeof r->segments);
    memcpy(r->chroma, original.chroma, sizeof r->chroma);
    if (values[SHADOWS] || values[HIGHLIGHTS]) {
        if (r->points[0] == 0x7fff)
            memcpy(r->points, FM_FilmEditor_provia.points, sizeof r->points);
        FM_FilmEdit_tone(r, values[SHADOWS], values[HIGHLIGHTS]);
    }
    if (values[SATURATION]) {
        if (r->chroma[0] == 0x7fff)
            memcpy(r->chroma, FM_FilmEditor_provia.chroma, sizeof r->chroma);
        FM_FilmEdit_saturation(r, 20 * values[SATURATION]);
    }
    status = READY;
    FM_FilmEditor_preview(r);
}

static unsigned int amount_count(const struct x70_menu_item *item)
{
    (void)item;
    return AMOUNTS;
}

static const char *amount_label(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
    return amounts[index];
}

static int current_amount(const struct x70_menu_item *item)
{
    return values[item->context] + 2;
}

static void apply_amount(const struct x70_menu_item *item, unsigned int index)
{
    if (!saving && index < AMOUNTS) {
        values[item->context] = (int)index - 2;
        update_draft();
    }
}

static const struct xpp_menu_choices amount_choices = {
    .count = amount_count, .label = amount_label, .current = current_amount, .apply = apply_amount,
};

static const struct x70_menu_item controls[CONTROLS] = {
    [SHADOWS] = { .label = "SHADOW TONE", .context = SHADOWS,
                  .dynamic_choices = &amount_choices, .choice_capacity = AMOUNTS },
    [HIGHLIGHTS] = { .label = "HIGHLIGHT TONE", .context = HIGHLIGHTS,
                     .dynamic_choices = &amount_choices, .choice_capacity = AMOUNTS },
    [SATURATION] = { .label = "SATURATION", .context = SATURATION,
                     .dynamic_choices = &amount_choices, .choice_capacity = AMOUNTS },
};

static void save_tick(void);

static void schedule_save(void)
{
    if (!timer.running)
        (void)x70_timer_start(&timer, X70_TIMER_ONESHOT, 100, save_tick);
}

static void save_tick(void)
{
    /* The native timer cannot allocate graphics leases. The posted UI
     * continuation owns the captions. */
    timer.running = 0;
    if (x70_menu_post(advance_save) != 0) schedule_save();
}

static void finish_save(unsigned int result)
{
    FM_FilmCards_publishNow = 0;
    saving = 0;
    status = result;
    xpp_menu_dynamic_refresh();
    /* No key press follows: Focalized UI rereads its rows when told, stock's page when redrawn. */
    if (xpp_menu_labels_changed) xpp_menu_labels_changed();
    x70_menu_redraw();
}

static void advance_save(void)
{
    const struct film_user *saved;
    if (!saving) return;
    switch (FM_FilmFiles_result()) {
    case FM_FILM_FILES_WORKING:
        schedule_save();
        return;
    case FM_FILM_FILES_BUSY:
        finish_save(BUSY);
        return;
    case FM_FILM_FILES_DONE:
        break;
    default:
        finish_save(FAILED);
        return;
    }
    from_file = 1;
    if (media_epoch != FM_Cardio_mediaEpoch()) {
        finish_save(FAILED);
        return;
    }
    if (!FM_FilmFiles_ready()) {        /* the lists still take the saved film */
        schedule_save();
        return;
    }
    saved = film_user_find(draft.id);
    if (!saved) {
        finish_save(FAILED);
        return;
    }
    original = saved->recipe;
    draft.authored_groups = saved->authored_groups;
    reset_sources();
    memset(values, 0, sizeof values);
    finish_save(SAVED);
}

static int format(const struct film_user *film, const char *source, char *out, int capacity)
{
    return FM_FilmEditor_format(film, &original, source, out, capacity);
}

static unsigned int save_draft(void)
{
    int id;
    if (!FM_FilmFiles_ready() || FM_Cardio_busy() ||
        media_epoch != FM_Cardio_mediaEpoch()) return BUSY;
    if (!from_file && !draft.builtin && !FM_FilmFiles_room()) return FULL;
    id = FM_FilmFiles_saveId(draft.id, false, draft.file[0] || draft.builtin);
    if (id < 0) return id == FM_FILM_FILES_UNKNOWN ? BUSY : FULL;
    if (draft.id != (unsigned int)id) draft.file[0] = 0;
    draft.id = (unsigned int)id;
    if (!draft.file[0]) (void)FM_FilmDocument_fileName(&draft, draft.file);
    switch (FM_FilmFiles_save(&draft, from_file ? draft.file : "", format)) {
    case FM_FILM_FILES_WORKING:
        saving = 1;
        /* The film's own page is open, not a film picker: the saved film may join the
         * catalog now, not once the menu closes. */
        FM_FilmCards_publishNow = 1;
        return SAVING;
    case FM_FILM_FILES_BUSY: return BUSY;
    default: return FAILED;
    }
}

static const struct xpp_menu_item *editor_item(unsigned int row)
{
    return !surface_available && row < CONTROLS ? &controls[row] : 0;
}

static const char *edit_title(void) { return FM_FilmEditor_title; }
static unsigned int edit_count(void)
{
    return EDIT_ROWS - (!name_available) - (surface_available ? CONTROLS : 0);
}
static unsigned int edit_action(unsigned int row)
{
    if (surface_available) row += CONTROLS;
    return row + (!name_available && row >= NAME);
}

static const char *edit_label(unsigned int row)
{
    static const char *const actions[] = { "PREVIEW", "SAVE", "CANCEL" };
    row = edit_action(row);
    if (row < CONTROLS) return controls[row].label;
    if (row == PREVIEW && surface_available) return "EDIT FILM";
    return row == NAME ? FM_FilmEditor_labels[EDIT_NAME] : actions[row - PREVIEW];
}
static const char *edit_value(unsigned int row)
{
    return edit_action(row) == SAVE ? FM_FilmEditor_labels[status] : 0;
}
static int edit_grey(unsigned int row)
{
    return saving || (edit_action(row) == SAVE && status == SAVED);
}

static int valid_name(const char *text)
{
    for (; *text; ++text)
        if (*text != ' ') return 1;
    return 0;
}

static void accept_name(const char *text)
{
    if (!text || !strcmp(draft.name, text)) return;
    strcpy(draft.name, text);
    strcpy(FM_FilmEditor_title, text);
    status = READY;
    xpp_menu_dynamic_refresh();
}

static int edit_activate(unsigned int row, unsigned int key)
{
    if (saving) return XPP_MENU_DYN_CONSUME;
    row = edit_action(row);
    if (key == 4 || key == 9 || row == CANCEL) {
        end_preview();
        (void)x70_menu_post(rebuild_list);
        return XPP_MENU_DYN_UP;
    }
    if (row == NAME) {
        (void)FM_TextEntry_open(&(struct FM_TextEntryRequest){
            .title = FM_FilmEditor_labels[EDIT_NAME],
            .initial = draft.name,
            .maximum = FILM_NAME_MAX,
            .validate = valid_name,
            .done = accept_name,
        });
    } else if (row == PREVIEW) {
        if (surface_available && Focalized_xt20FilmEditorOpen()) {
            panel = FM_FILM_EDITOR_HOME;
            home = selected = 0;
            __atomic_store_n(&preview_state, SURFACE, __ATOMIC_RELEASE);
            FM_FilmEditor_preview(&draft.recipe);
            return XPP_MENU_DYN_CONSUME;
        }
        __atomic_store_n(&preview_state, REVIEWING, __ATOMIC_RELEASE);
        return XPP_MENU_DYN_EXIT;
    }
    if (row == SAVE && status != SAVED) {
        status = save_draft();
        xpp_menu_dynamic_refresh();
        if (saving) schedule_save();
    }
    return XPP_MENU_DYN_CONSUME;
}

static int explicit_group(const struct film_recipe *r, int group)
{
    switch (group) {
    case FM_FILM_GROUP_CURVE: return r->points[0] != 0x7fff;
    case FM_FILM_GROUP_MATRIX: return r->matrix[0] != 0x7fff;
    case FM_FILM_GROUP_CHROMA: return r->chroma[0] != 0x7fff;
    case FM_FILM_GROUP_LUMA:
        return r->corrections[0] != 0x7fff || r->gains[0] != 0x7fff || r->bounds[3] != 0;
    }
    return 0;
}

static int provia_group(const struct film_recipe *r, int group)
{
    return r->gain_source == 0 && group != FM_FILM_GROUP_LUMA;
}

static struct film_recipe display_recipe(const struct film_recipe *recipe)
{
    struct film_recipe r = *recipe;
    for (int group = FM_FILM_GROUP_CURVE; group <= FM_FILM_GROUP_CHROMA; ++group)
        if (!explicit_group(recipe, group) && provia_group(recipe, group))
            FM_FilmEdit_copyGroup(&r, &FM_FilmEditor_provia, group);
    if (r.corrections[0] == 0x7fff) memset(r.corrections, 0, sizeof r.corrections);
    if (r.gains[0] == 0x7fff)
        memcpy(r.gains, FM_FilmEditor_provia.gains, sizeof r.gains);
    return r;
}

/* The native file and publisher store two diagonals, then two cross terms.
 * The shared X70 controls and plot take the transform in row-major order. */
static void flip_chroma_order(struct film_recipe *r)
{
    short diagonal = r->chroma[1];
    short cross = r->chroma[2];
    r->chroma[1] = cross;
    r->chroma[2] = r->chroma[3];
    r->chroma[3] = diagonal;
}

static void restore_chroma_order(struct film_recipe *r)
{
    short cross = r->chroma[1];
    short diagonal = r->chroma[3];
    r->chroma[3] = r->chroma[2];
    r->chroma[2] = cross;
    r->chroma[1] = diagonal;
}

static void reset_sources(void)
{
    for (int group = 0; group < FM_FILM_EDITOR_ROWS; ++group)
        sources[group] = !explicit_group(&draft.recipe, group) && provia_group(&draft.recipe, group) ?
            SOURCE_PROVIA : SOURCE_DRAFT;
}

static const char *source_label(int group)
{
    int id = sources[group];
    if (id == SOURCE_PROVIA) return FM_FilmEditor_labels[PROVIA];
    if (id == SOURCE_EDITED) return "EDITED";
    const struct film_user *source = id > 0 ? film_user_find((unsigned int)id) : 0;
    return source ? source->name : draft.name;
}

static void cycle_source(int group, int delta)
{
    unsigned int ids[FILM_USER_CAPACITY + 1];
    int count = 0, current = -1;
    if (group != FM_FILM_GROUP_LUMA) ids[count++] = SOURCE_PROVIA;
    for (unsigned int i = 0; i < film_users.count; ++i) {
        const struct film_user *source = &film_users.films[i];
        if (!source->builtin && (source->authored_groups & (1u << group)))
            ids[count++] = source->id;
    }
    if (!count) return;
    for (int i = 0; i < count; ++i)
        if ((int)ids[i] == sources[group]) current = i;
    int next = current < 0 ? (delta < 0 ? count - 1 : 0) :
        (current + delta % count + count) % count;
    if (next == current) return;
    unsigned int id = ids[next];
    const struct film_user *source = id ? film_user_find(id) : 0;
    if (id && !source) return;
    const struct film_recipe recipe = source ? display_recipe(&source->recipe) : FM_FilmEditor_provia;
    FM_FilmEdit_copyGroup(&draft.recipe, &recipe, group);
    sources[group] = (int)id;
    status = READY;
    FM_FilmEditor_preview(&draft.recipe);
}

struct FM_FilmEditorSurface FM_FilmEditor_surface(void)
{
    struct film_recipe r = display_recipe(&draft.recipe);
    struct FM_FilmEditorSurface state = {
        .panel = panel, .selected = selected, .name = draft.name,
        .dirty = memcmp(&original, &draft.recipe, sizeof original) != 0,
    };
    if (panel == FM_FILM_EDITOR_CURVE)
        state.output = (r.points[3 * selected] * 100 + 8191) / 16383;
    flip_chroma_order(&r);
    state.saturation = FM_FilmEdit_chromaScale(&r);
    state.hue = FM_FilmEdit_hueTenths(&r);
    for (int i = 0; i < 9; ++i) state.matrix[i] = r.matrix[i];
    for (int i = 0; i < 4; ++i) state.bounds[i] = r.bounds[i];
    for (int i = 0; i < 5; ++i) {
        state.corrections[i] = r.corrections[i];
        state.gains[i] = r.gains[i];
    }
    for (int group = 0; group < FM_FILM_EDITOR_ROWS; ++group) {
        if (explicit_group(&draft.recipe, group) || provia_group(&draft.recipe, group)) {
            state.thumbnails |= 1u << group;
            state.sources[group] = source_label(group);
        }
    }
    return state;
}

void FM_FilmEditor_plotRecipes(enum FM_FilmEditorPanel kind, struct film_recipe *active,
                               struct film_recipe *saved, int *selection)
{
    *active = display_recipe(&draft.recipe);
    *selection = selected;
    if (kind == FM_FILM_EDITOR_CURVE) *saved = display_recipe(&original);
    if (kind == FM_FILM_EDITOR_CHROMA) flip_chroma_order(active);
}

void FM_FilmEditor_surfaceMove(int delta, int adjust)
{
    static const unsigned char counts[] = {FM_FILM_EDITOR_ROWS, 10, 9, 2, 14};
    if (!adjust) {
        int count = counts[panel];
        selected = (selected + delta % count + count) % count;
        if (panel == FM_FILM_EDITOR_HOME) home = selected;
        return;
    }
    if (!delta) return;
    if (panel == FM_FILM_EDITOR_HOME) {
        cycle_source(selected, delta);
        return;
    }
    struct film_recipe r = display_recipe(&draft.recipe);
    switch (panel) {
    case FM_FILM_EDITOR_CURVE: FM_FilmEdit_moveHandle(&r, selected, 96 * delta); break;
    case FM_FILM_EDITOR_MATRIX: FM_FilmEdit_matrixCell(&r, selected, 8 * delta); break;
    case FM_FILM_EDITOR_CHROMA:
        if (selected) {
            flip_chroma_order(&r);
            FM_FilmEdit_rotate(&r, delta);
            restore_chroma_order(&r);
        } else FM_FilmEdit_saturation(&r, 2 * delta);
        break;
    case FM_FILM_EDITOR_LUMA: FM_FilmEdit_luma(&r, selected, delta); break;
    default: return;
    }
    FM_FilmEdit_copyGroup(&draft.recipe, &r, panel - 1);
    sources[panel - 1] = SOURCE_EDITED;
    status = READY;
    FM_FilmEditor_preview(&draft.recipe);
}

void FM_FilmEditor_surfaceActivate(void)
{
    if (panel != FM_FILM_EDITOR_HOME) return;
    if (selected != FM_FILM_GROUP_LUMA && !explicit_group(&draft.recipe, selected) &&
        !provia_group(&draft.recipe, selected)) return;
    panel = (enum FM_FilmEditorPanel)(selected + 1);
    selected = 0;
}

void FM_FilmEditor_surfaceBack(void)
{
    if (panel != FM_FILM_EDITOR_HOME) {
        panel = FM_FILM_EDITOR_HOME;
        selected = home;
        return;
    }
    __atomic_store_n(&preview_state, EDITING, __ATOMIC_RELEASE);
    if (Focalized_xt20FilmEditorClose) Focalized_xt20FilmEditorClose();
}

void FM_FilmEditor_surfaceLeave(void)
{
    if (__atomic_load_n(&preview_state, __ATOMIC_ACQUIRE) == SURFACE) {
        __atomic_store_n(&preview_state, CLOSED, __ATOMIC_RELEASE);
        FM_FilmEditor_preview(0);
    }
}

static const char *list_title(void) { return FM_FilmEditor_labels[EDITOR_TITLE]; }
static unsigned int list_count(void) { return entry_count + 1; }
static int reviewing(void) { return __atomic_load_n(&preview_state, __ATOMIC_ACQUIRE) == REVIEWING; }
static const char *list_label(unsigned int row)
{
    return row ? FM_FilmEditor_names[row - 1] : FM_FilmEditor_labels[reviewing() ? RESUME_EDITING : NEW_FILM];
}
static const char *list_value(unsigned int row)
{
    return row == 0 && !reviewing() ? FM_FilmEditor_labels[PROVIA] : 0;
}

static int list_activate(unsigned int row, unsigned int key)
{
    const struct film_user *film;
    if (key == 4 || key == 9) return XPP_MENU_DYN_UP;
    if (saving || row > entry_count || !FM_FilmFiles_ready()) return XPP_MENU_DYN_CONSUME;
    name_available = FM_TextEntry_menuPresenting();
    surface_available = name_available && Focalized_xt20FilmEditorOpen;
    if (!row && reviewing()) {
        __atomic_store_n(&preview_state, EDITING, __ATOMIC_RELEASE);
        return XPP_MENU_DYN_OPEN(page(EDIT));
    }
    if (row) {
        film = film_user_find(entry_ids[row - 1]);
        if (!film) return XPP_MENU_DYN_CONSUME;
        draft = *film;
    } else {
        memset(&draft, 0, sizeof draft);
        draft.recipe = film_sources[0];
        strcpy(draft.name, "MY FILM");
    }
    strcpy(FM_FilmEditor_title, draft.name);
    from_file = row && !draft.builtin;
    original = draft.recipe;
    reset_sources();
    media_epoch = FM_Cardio_mediaEpoch();
    memset(values, 0, sizeof values);
    update_draft();
    __atomic_store_n(&preview_state, EDITING, __ATOMIC_RELEASE);
    return XPP_MENU_DYN_OPEN(page(EDIT));
}

static const struct xpp_menu_dynamic list_page = {
    .capacity = FILM_USER_CAPACITY + 1, .keys = BACK_KEYS, .count = list_count,
    .label = list_label, .value = list_value, .title = list_title, .activate = list_activate,
};
static const struct xpp_menu_dynamic edit_page = {
    .capacity = EDIT_ROWS, .keys = BACK_KEYS, .count = edit_count, .label = edit_label,
    .value = edit_value, .grey = edit_grey, .title = edit_title, .activate = edit_activate, .item = editor_item,
    .unregistered_choices = CONTROLS * AMOUNTS,
};
const struct xpp_menu_dynamic *const FM_FilmEditor_pages[] = { &list_page, &edit_page };
const unsigned int FM_FilmEditor_pageCount = sizeof FM_FilmEditor_pages / sizeof FM_FilmEditor_pages[0];

static void read_list(void)
{
    unsigned int i;
    entry_count = film_users.count;
    for (i = 0; i < entry_count; ++i) {
        entry_ids[i] = (unsigned char)film_users.films[i].id;
        strcpy(FM_FilmEditor_names[i], film_users.films[i].name);
    }
}

static void rebuild_list(void)
{
    read_list();
    (void)xpp_menu_dynamic_rebuild(page(LIST));
}

static int open_editor(const struct x70_menu_item *item, int event)
{
    (void)item;
    (void)event;
    if (!reviewing()) end_preview();
    if (saving) return XPP_MENU_DYN_CONSUME;
    read_list();
    return XPP_MENU_DYN_OPEN(page(LIST));
}

static unsigned int editor_icon(const struct x70_menu_item *item)
{
    (void)item;
    return FM_STOCK_ICON(film_editor);
}

X70_MENU_ITEM(film_editor_item, COMMAND) = {
    .parent = &ui_shooting_menu_node, .key = 0x1a3, .label = "FILM EDITOR",
    .setup_after_key = XPP_MENU_SETUP_AFTER_KEY(24), .activate = open_editor, .menu_only = 1,
    .value_resource_fn = editor_icon, .icon_resource = FM_STOCK_ICON(film_editor),
};
FM_FEATURE("FILM EDITOR");
