/* The RAW editor's saves through RECIPES' catalog (xpp/catalog.c, included so the check can run its
 * timer) onto a card in memory. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
/* The card, the settings and the UI task answer here, not in import_document_stubs.c. */
#define FM_CardioCheckMedium card_check
#define FM_Cardio_mediaEpoch card_epoch
#define x70_settings_load_status settings_status
#define x70_menu_post ui_post
#define FM_NativeSettingsRequestSave settings_save
#define FM_Cardio_beginBatch batch_begin
#define FM_Cardio_endBatch batch_end
#include "../xpp/catalog.c"

volatile unsigned char ui_mode = XPP_UI_MODE_PLAY, ui_capture_state, ui_capture_block, raw_backup_flag, menu_open;

struct file { char folder[24], name[13], text[RX_TEXT]; int length; };
static struct file card_file[8];
static int card_files, locked, epoch_now = 1, writes, fail_write, settings_saves;

static struct file *file_at(const char *folder, const char *name)
{
    for (int i = 0; i < card_files; ++i)
        if (!strcmp(card_file[i].folder, folder) && !strcmp(card_file[i].name, name)) return &card_file[i];
    return 0;
}
static struct file *file_put(const char *folder, const char *name, const void *text, int length)
{
    struct file *f = file_at(folder, name);
    if (!f) f = &card_file[card_files++];
    assert(card_files <= 8);
    snprintf(f->folder, sizeof f->folder, "%s", folder);
    snprintf(f->name, sizeof f->name, "%s", name);
    memset(f->text, 0, sizeof f->text);
    memcpy(f->text, text, (size_t)length);
    f->length = length;
    return f;
}
static int batches;
void batch_begin(struct FM_CardioJob *job) { (void)job; ++batches; }
void batch_end(struct FM_CardioJob *job) { (void)job; }
const char *FM_ownerName(void) { return ""; }
const char *FM_ownerUrl(void) { return ""; }
int rx_selection_pending(void) { return 0; }
void rx_selection_commit(void) {}
enum FM_CardioMediumStatus card_check(FM_CardioMedium medium)
{
    if (medium != FM_CardioEpochMedium((unsigned int)epoch_now)) return FM_CARDIO_STALE_MEDIUM;
    return locked ? FM_CARDIO_NO_MEDIUM : FM_CARDIO_MEDIUM_OK;
}
unsigned int card_epoch(void) { return (unsigned int)epoch_now; }
int settings_status(const struct x70_settings_file *f) { (void)f; return 1; }
int ui_post(void (*f)(void)) { (void)f; return 0; }
void settings_save(struct x70_settings_file *f, struct FM_NativeSettingsTicket *t)
{ (void)t; settings_saves += f == &rx_pins_settings; }
int FM_Cardio_ready(void) { return 1; }
int FM_Cardio_busy(void) { return 0; }
void FM_Cardio_abandon(struct FM_CardioJob *job) { job->state = FM_CARDIO_FAILED; }
int FM_Cardio_list(struct FM_CardioJob *job, const char *folder, const char *pattern,
                    struct FM_CardioEntry *entries, int maximum)
{
    (void)pattern;
    job->count = 0;
    for (int i = 0; i < card_files && job->count < maximum; ++i) {
        if (strcmp(card_file[i].folder, folder)) continue;
        struct FM_CardioEntry *e = &entries[job->count++];
        memset(e, 0, sizeof *e);
        strcpy(e->name, card_file[i].name);
        e->bytes = (unsigned int)card_file[i].length;
    }
    job->seen = job->count;
    job->state = FM_CARDIO_DONE;
    return 0;
}
int FM_Cardio_read(struct FM_CardioJob *job, const char *folder, const char *name, char *buffer, int size)
{
    const struct file *f = file_at(folder, name);
    job->state = f && f->length < size ? FM_CARDIO_DONE : FM_CARDIO_FAILED;
    if (f) memcpy(buffer, f->text, (size_t)f->length + 1);
    job->length = f ? f->length : 0;
    return 0;
}
int FM_Cardio_writeAt(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name, char *buffer,
                      int length, unsigned int offset)
{
    assert(medium == FM_CardioEpochMedium((unsigned int)epoch_now));
    assert(!offset);
    ++writes;
    job->state = fail_write ? FM_CARDIO_FAILED : FM_CARDIO_DONE;
    if (!fail_write) (void)file_put(folder, name, buffer, length);
    return 0;
}
int FM_Cardio_delete(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name)
{
    assert(medium == FM_CardioEpochMedium((unsigned int)epoch_now));
    struct file *f = file_at(folder, name);
    job->state = f && !fail_write ? FM_CARDIO_DONE : FM_CARDIO_FAILED;
    if (f && !fail_write) f->name[0] = 0;
    return 0;
}

#define NEW_FOLDER "FUJIMOD\\CSETTING"
#define OLD_FOLDER "FUJIMOD\\RECIPES"
#define BANK FM_RecipeStore_bank()
#define HAS(f, t) (strstr((f)->text, (t)) != 0)
static const char mine[] = "{\"schema_version\":2,\"name\":\"Evening\",\"author\":\"A. Friend\",\"film_simulation\":\"Astia\","
    "\"white_balance\":{\"mode\":\"kelvin\",\"kelvin\":4350},\"highlight\":-1,\"d_range_priority\":\"weak\","
    "\"shooting\":{\"iso\":\"auto_1\"},\"future_key\":{\"a\":[1,2]}}";
static const char original[] = "{\"schema_version\":2,\"name\":\"Original\",\"source_url\":\"https://example.org\","
    "\"film_simulation\":\"Velvia\"}";
static const char bad[] = "{\"name\":";

static void encode_check(struct rx_recipe *r, const settings_recipe_t *from) { v = *from; memset(r, 0, sizeof *r); build_step(r, 0); }
static void run(void) { for (int i = 0; i < 40; ++i) tick(); }
static int item(const char *file)
{
    for (int i = 0; i < BANK->count; ++i) if (!strcmp(BANK->item[i].file, file)) return i;
    return -1;
}
static void insert(void)
{
    static const char map[] = "{\"c1\":\"MINE.JSN\",\"c2\":\"BAD.JSN\"}";
    card_files = 0;
    (void)file_put(OLD_FOLDER, "MINE.JSN", mine, sizeof mine - 1);
    (void)file_put(OLD_FOLDER, "ORIG.JSN", original, sizeof original - 1);
    (void)file_put(NEW_FOLDER, "BAD.JSN", bad, sizeof bad - 1);
    ++epoch_now;
    tick();
    assert(pins_decode(map, sizeof map - 1) == 1);
}

/* ---- the editor over live view: the camera's settings, without a camera ---- */
#define rx_capture live_camera_read
#define rx_preview live_camera_set
#define rx_commit_preview live_camera_keep
#define rx_snapshot_take live_note
#define rx_snapshot_restore live_back
#define rx_isor_put live_iso
#define rx_shot_window live_shot
#define rx_settings_edited live_edited
#define rx_isor_apply live_iso_recipe
#define FM_CustomSettings_lend live_lend
static unsigned int iso_recipe = 7;
static int iso_recipe_set, lends, lent;
void live_lend(const struct FM_CustomSet *settings) { lends += settings != 0; lent = settings != 0; }
void live_iso_recipe(const struct rx_recipe *r) { (void)r; iso_recipe_set = 1; }
void rx_editor_loaded(int recipe) { rx_loaded = recipe; }
int FM_setOwnerName(const char *name) { (void)name; return 0; }
static struct rx_recipe camera, noted;
static int kept, edited, shooting;
enum { COLOR_AT = 8 + 8, HIGHLIGHT_HALF_AT = 8 + 13 };      /* in a packed look */
void live_camera_read(struct rx_recipe *r) { *r = camera; }
int live_camera_set(const struct rx_recipe *r) { assert(lent); camera = *r; return 1; }
void live_camera_keep(const struct rx_recipe *r) { (void)r; ++kept; iso_recipe = 0; }
void live_note(struct rx_snapshot *s) { memset(s, 0, sizeof *s); s->isor = iso_recipe; s->look = *rx_active_look_params(); noted = camera; }
void live_back(const struct rx_snapshot *s) { camera = noted; rx_active_look_sync(&s->look); }
void live_iso(unsigned int state) { iso_recipe = state; }
int live_shot(void) { return shooting; }
void live_edited(void) { ++edited; }
/* Active Look + LiveEffects stubs for host testing. */
static struct FM_FilmLookParams stub_active_params;
static struct FM_FilmGrade stub_committed_look;
static const struct FM_FilmGrade *stub_preview_look, *stub_live_effect;
static int stub_has_preview, stub_active_flag, stub_set_params_calls, stub_clear_preview_calls, stub_live_effect_calls;
void FM_FilmActiveLook_setParams(const struct FM_FilmLookParams *params)
{
    ++stub_set_params_calls;
    if (params) stub_active_params = *params;
    else memset(&stub_active_params, 0, sizeof stub_active_params);
    stub_active_flag = !FM_film_look_params_isNeutral(&stub_active_params);
    if (stub_active_flag) stub_committed_look.graded = 1;
    else memset(&stub_committed_look, 0, sizeof stub_committed_look);
}
void FM_FilmActiveLook_setPreview(const struct FM_FilmGrade *look)
{
    stub_has_preview = 1;
    stub_preview_look = look;
}
void FM_FilmActiveLook_clearPreview(void)
{
    ++stub_clear_preview_calls;
    stub_has_preview = 0;
    stub_preview_look = 0;
}
const struct FM_FilmGrade *FM_FilmActiveLook_live(void)
{
    if (stub_has_preview) return stub_preview_look;
    return stub_active_flag ? &stub_committed_look : 0;
}
int FM_FilmActiveLook_isActive(void) { return stub_active_flag; }
void FM_LiveEffects_setLook(const struct FM_FilmGrade *look)
{
    ++stub_live_effect_calls;
    stub_live_effect = look;
}
#include "../xpp/live_edit.c"

/* The LUT engine: two LUTs on the card. */
#include "../../lib/luts/include/lut_catalog.h"
static const struct lut_entry luts[2] = {{.path = "A.CUB", .name = "Amber"}, {.path = "B.CUB", .name = "Blue"}};
static char lut_on[24], lut_shown[24];
static unsigned int lut_opacity = 100;
static int lut_stock, lut_applies;
const struct lut_entry *lut_catalog_entry(unsigned int i) { return i < 2 ? &luts[i] : 0; }
int lut_catalog_find(const char *path) { return !strcmp(path, luts[0].path) ? 0 : !strcmp(path, luts[1].path) ? 1 : -1; }
int lut_engine_active(void) { return lut_on[0] != 0; }
const char *lut_engine_held(void) { return lut_on; }
int lut_engine_preview(const char *path) { strcpy(lut_shown, path); return 0; }
void lut_engine_preview_end(void) { lut_shown[0] = 0; }
int lut_engine_apply(const char *path) { strcpy(lut_on, path); ++lut_applies; return 0; }
void lut_engine_leave(void) { lut_on[0] = 0; }
unsigned int FM_LutEngine_opacity(void) { return lut_opacity; }
void FM_LutEngine_previewOpacity(unsigned int percent) { lut_opacity = percent; }
int FM_LutEngine_setOpacity(const char *path, unsigned int percent) { (void)path; lut_opacity = percent; return 0; }
void FM_LutEngine_previewStock(int enabled) { lut_stock = enabled; }

static void lut_recipes(void)
{
    static settings_recipe_t s;
    static struct rx_recipe r;
    const unsigned int blue = FM_EditorRecipe_hashName("Blue");
    unsigned char amount;
    json_defaults_settings_recipe(&s);
    s.lut.source = SETTINGS_RECIPE_LUT_SOURCE_SD;
    s.lut.amount = 60;
    strcpy(s.lut.path, "Blue");
    decode(&r, &s);
    assert(r.lut == blue && r.lut_amount == 60);
    /* Shown, then left: the LUT from before is back. */
    strcpy(lut_on, "A.CUB");
    rx_lut_set(r.lut, r.lut_amount, 0);
    assert(!strcmp(lut_shown, "B.CUB") && !strcmp(lut_on, "A.CUB") && lut_opacity == 60 && !lut_stock);
    rx_lut_set(0, 100, 0);
    assert(!lut_shown[0] && lut_stock && lut_on[0]);
    rx_lut_set(FM_EditorRecipe_hashName("A.CUB"), 100, 1);
    assert(!lut_stock && !lut_applies && !strcmp(lut_on, "A.CUB") && lut_opacity == 100);
    /* Kept. */
    rx_lut_set(r.lut, r.lut_amount, 1);
    assert(!strcmp(lut_on, "B.CUB") && lut_applies == 1 && rx_lut_current(&amount) == blue && amount == 60);
    /* The document keeps its own spelling; the editors' hash of a LUT that is not here stays too. */
    encode(&s, &r);
    assert(!strcmp(s.lut.path, "Blue") && s.lut.amount == 60);
    strcpy(s.lut.path, "hash:0badcafe");
    decode(&r, &s);
    assert(r.lut == 0x0badcafeu && rx_lut_missing(r.lut));
    encode(&s, &r);
    assert(!strcmp(s.lut.path, "hash:0badcafe"));
    r.lut = blue;
    encode(&s, &r);
    assert(!strcmp(s.lut.path, "Blue"));
    r.lut = 0;
    encode(&s, &r);
    assert(s.lut.source == SETTINGS_RECIPE_LUT_SOURCE_NONE && s.lut.amount == 100);
    rx_lut_set(0, 100, 1);
    assert(!lut_on[0]);
}

static int composes, film_table;
int FM_LiveEffects_composes(void) { return composes; }
int FM_XppFilmTable_liveNodes(unsigned int *out, unsigned int *key) { (void)out; (void)key; return film_table; }
/* tone-steps is on the card: half steps are taken. */
int tone_steps_xpp_current(unsigned int axis, unsigned int key) { return axis < 2 ? 2 * (4 - (int)key) : 0; }
int tone_steps_xpp_select(unsigned int axis, int half) { return axis < 2 && half >= -4 && half <= 8; }
static int published[2];
void ui_setp_publish_after_apply(void) { ++published[0]; }
int rec_setparam_publish(void) { return ++published[1], 0; }

static void live_view(void)
{
    ui_mode = 3;
    const struct FM_EditorLiveOps *const ops = &FM_Recipes_liveOps;
    struct FM_EditorRecipe look, same_look;
    struct rx_recipe first;
    assert(ops->shown() == FM_ED_LIVE_FILM);                            /* the preview switch is off, stock's film */
    film_table = 1;
    assert(ops->shown() == 0);
    composes = 1;
    assert(ops->shown() == (FM_ED_LIVE_FILM | FM_ED_LIVE_EFFECTS));
    composes = film_table = 0;
    camera.present = 1u << RX_FILM | 1u << RX_DR | 1u << RX_WB | 1u << RX_RED | 1u << RX_BLUE | 1u << RX_HIGHLIGHT |
        1u << RX_SHADOW | 1u << RX_COLOR | 1u << RX_SHARPNESS | 1u << RX_NR | 1u << RX_GRAIN;
    camera.value[RX_FILM] = 11;             /* CLASSIC CHROME */
    camera.value[RX_DR] = 200;
    camera.value[RX_WB] = 4;
    camera.value[RX_RED] = 3;
    camera.value[RX_COLOR] = 20;
    camera.value[RX_GRAIN] = 1;
    camera.tone = X70_TONE_RECIPE_OFF;
    first = camera;
    shooting = 1;
    assert(!ops->start(&look));             /* not inside a shot */
    shooting = 0;
    assert(ops->start(&look) && look.size && !ops->start(&same_look));
    /* The same look again leaves every setting as it was. */
    assert(ops->show(&look));
    for (int i = 0; i < RX_AUTO3_BASE; ++i)
        if (first.present >> i & 1u) assert((camera.present >> i & 1u) && camera.value[i] == first.value[i]);
    assert(!(camera.present & RX_ISO_FIELDS));
    /* One setting changes, the others stay (COLOR counts down from +4). */
    look.data[COLOR_AT] = 1;
    const int before = published[0];
    assert(ops->show(&look) && camera.value[RX_COLOR] == 30 && camera.value[RX_RED] == 3 && camera.value[RX_FILM] == 11);
    assert(published[0] == before + 1 && published[1] == published[0]);     /* a stored value is not in the picture yet */
    /* Half a step on stock's 0: the picture has it after a step aside, which stock must see on its own. */
    look.data[HIGHLIGHT_HALF_AT] = 6;
    assert(!ops->show(&look) && camera.value[RX_HIGHLIGHT] == 10 && published[0] == before + 2);
    for (int i = 0; i < 3; ++i) assert(!ops->show(&look) && published[0] == before + 2);      /* until stock has seen it */
    assert(ops->show(&look) && camera.value[RX_HIGHLIGHT] == 5 && published[0] == before + 3 && published[1] == published[0]);
    look.data[HIGHLIGHT_HALF_AT] = 5;
    for (int i = 0; i < 4; ++i) assert(!ops->show(&look));
    assert(ops->show(&look) && camera.value[RX_HIGHLIGHT] == 0 && published[0] == before + 5);
    shooting = 1;
    assert(!ops->show(&look));
    shooting = 0;
    ops->cancel();
    assert(!memcmp(&camera, &first, sizeof camera) && edited == 1 && !kept);
    assert(published[0] == before + 6 && published[1] == published[0]);
    /* Kept: the change stays, and so does the ISO RECIPE. */
    assert(ops->start(&look));
    look.data[COLOR_AT] = 0;
    assert(ops->show(&look));
    ops->keep(FM_ED_LIVE_AS_LOADED);
    assert(kept == 1 && edited == 2 && camera.value[RX_COLOR] == 40 && iso_recipe == 7);
    /* Under the film editor: nothing is kept yet, the edit goes on from where it was, and DISCARD still goes back
     * to what the camera had before all of it. */
    first = camera;
    const int kept_before = kept;
    assert(ops->start(&look));
    look.data[COLOR_AT] = 1;
    assert(ops->show(&look) && camera.value[RX_COLOR] == 30);
    ops->pause();
    assert(kept == kept_before && camera.value[RX_COLOR] == 30);
    camera.value[RX_COLOR] = 0;             /* not read again */
    assert(ops->start(&same_look) && same_look.data[COLOR_AT] == 1);
    same_look.data[COLOR_AT] = 2;
    assert(ops->show(&same_look));
    ops->cancel();
    assert(camera.value[RX_COLOR] == first.value[RX_COLOR] && kept == kept_before);
    /* A half-press in the film editor: kept without the recipe editor. */
    assert(ops->start(&look));
    look.data[COLOR_AT] = 1;
    assert(ops->show(&look));
    ops->pause();
    shooting = 1;
    assert(!ops->settled());
    shooting = 0;
    assert(ops->settled());
    ops->keep(FM_ED_LIVE_AS_LOADED);
    assert(kept == kept_before + 1 && camera.value[RX_COLOR] == 30);
    assert(ops->start(&look));
    look.data[COLOR_AT] = 0;
    assert(ops->show(&look));
    ops->keep(FM_ED_LIVE_AS_LOADED);
    kept = 1;
    /* Opened and closed without a change: nothing is written. */
    assert(ops->start(&look));
    ops->keep(FM_ED_LIVE_AS_LOADED);
    assert(kept == 1);
    ui_mode = XPP_UI_MODE_PLAY;
}

static void active_look_tests(void)
{
    const struct FM_EditorLiveOps *const ops = &FM_Recipes_liveOps;
    struct FM_EditorRecipe look, reopened;
    struct FM_FilmGrade dummy_preview;
    memset(&dummy_preview, 0, sizeof dummy_preview);
    dummy_preview.graded = 1;

    ui_mode = 3;
    shooting = 0;
    rx_active_look_clear();
    assert(!FM_FilmActiveLook_isActive() && stub_live_effect == 0);

    /* 1. Edit curves/mix/grade and keep: commits Active Look params and keeps live view active. */
    assert(ops->start(&look));
    assert(look.size >= FM_ED_RECIPE_BYTES);
    look.data[51 + 0 * 5 + 2] = 128 + 12;          /* RGB midtones +12 */
    look.data[51 + 20 + 1 * 3 + 1] = 128 - 5;      /* Orange sat -5 */
    look.data[FM_ED_RECIPE_BYTES] = 100;
    look.data[FM_ED_RECIPE_LUT_BYTES + 0] = 128 + 20;  /* Shadow hue 60 deg */
    look.data[FM_ED_RECIPE_LUT_BYTES + 3] = 128 + 7;   /* Shadow strength 7 */
    look.data[FM_ED_RECIPE_LUT_BYTES + 6] = 128 - 3;   /* Shadow light -3 */
    look.data[FM_ED_RECIPE_LUT_BYTES + 9] = 128 + 2;   /* Balance +2 */
    look.size = FM_ED_RECIPE_GRADE_BYTES;
    ops->tone(&dummy_preview);
    assert(stub_has_preview && stub_live_effect == &dummy_preview);
    assert(ops->show(&look));
    const int clears_before = stub_clear_preview_calls;
    ops->keep(FM_ED_LIVE_AS_LOADED);
    assert(stub_clear_preview_calls == clears_before + 1 && !stub_has_preview);
    assert(FM_FilmActiveLook_isActive() && stub_live_effect == &stub_committed_look);
    assert(rx_active_look_params()->curve[0][2] == 12);
    assert(rx_active_look_params()->mix[1][1] == -5);
    assert(rx_active_look_params()->grade_hue[0] == 20);
    assert(rx_active_look_params()->grade_strength[0] == 7);
    assert(rx_active_look_params()->grade_light[0] == -3);
    assert(rx_active_look_params()->grade_balance == 2);

    /* 2. Reopening live_start populates committed grade back into FM_EditorRecipe. */
    assert(ops->start(&reopened));
    assert(reopened.size == FM_ED_RECIPE_GRADE_BYTES);
    assert(reopened.data[51 + 0 * 5 + 2] == 128 + 12);
    assert(reopened.data[51 + 20 + 1 * 3 + 1] == 128 - 5);
    assert(reopened.data[FM_ED_RECIPE_LUT_BYTES + 0] == 128 + 20);
    assert(reopened.data[FM_ED_RECIPE_LUT_BYTES + 3] == 128 + 7);
    assert(reopened.data[FM_ED_RECIPE_LUT_BYTES + 6] == 128 - 3);
    assert(reopened.data[FM_ED_RECIPE_LUT_BYTES + 9] == 128 + 2);

    /* 3a. live_cancel without changes (only preview bypass) restores committed Active Look. */
    ops->tone(0);
    assert(stub_has_preview && stub_live_effect == 0);
    ops->cancel();
    assert(!stub_has_preview && FM_FilmActiveLook_isActive() && stub_live_effect == &stub_committed_look);
    assert(rx_active_look_params()->curve[0][2] == 12);
    assert(rx_active_look_params()->grade_strength[0] == 7);

    /* 3b. live_cancel WITH changes restores previously committed non-neutral Active Look. */
    assert(ops->start(&reopened));
    reopened.data[51 + 0 * 5 + 2] = 128 - 20;
    reopened.data[FM_ED_RECIPE_LUT_BYTES + 3] = 128;
    assert(ops->show(&reopened));
    ops->tone(0);
    ops->cancel();
    assert(!stub_has_preview && FM_FilmActiveLook_isActive() && stub_live_effect == &stub_committed_look);
    assert(rx_active_look_params()->curve[0][2] == 12);
    assert(rx_active_look_params()->grade_strength[0] == 7);
    assert(rx_active_look_params()->grade_balance == 2);

    /* 4. rx_active_look_for_recipe loads GRADE from FM_RecipeStore_bank(); rx_active_look_clear clears it. */
    const int evening = item("MINE.JSN");
    const int evening_rx = rx_find("MINE.JSN");
    assert(evening >= 0 && evening_rx >= 0);
    struct FM_EditorRecipe *bank_look = &editor_bank[evening].look;
    bank_look->data[51 + 1 * 5 + 3] = 128 + 9;         /* Red highlights +9 */
    bank_look->data[51 + 20 + 4 * 3 + 0] = 128 + 6;    /* Blue hue +6 */
    bank_look->data[FM_ED_RECIPE_BYTES] = 100;
    bank_look->data[FM_ED_RECIPE_LUT_BYTES + 1] = 128 + 70;  /* Midtones hue 210 deg */
    bank_look->data[FM_ED_RECIPE_LUT_BYTES + 4] = 128 + 5;   /* Midtones strength 5 */
    bank_look->data[FM_ED_RECIPE_LUT_BYTES + 7] = 128 + 1;   /* Midtones light +1 */
    bank_look->data[FM_ED_RECIPE_LUT_BYTES + 9] = 128 - 4;   /* Balance -4 */
    bank_look->size = FM_ED_RECIPE_GRADE_BYTES;

    rx_active_look_for_recipe(evening_rx);
    assert(FM_FilmActiveLook_isActive() && stub_live_effect == &stub_committed_look);
    assert(rx_active_look_params()->curve[1][3] == 9);
    assert(rx_active_look_params()->mix[4][0] == 6);
    assert(rx_active_look_params()->grade_hue[1] == 70);
    assert(rx_active_look_params()->grade_strength[1] == 5);
    assert(rx_active_look_params()->grade_light[1] == 1);
    assert(rx_active_look_params()->grade_balance == -4);

    rx_active_look_clear();
    assert(!FM_FilmActiveLook_isActive() && stub_live_effect == 0);
    assert(FM_film_look_params_isNeutral(rx_active_look_params()));

    /* Unknown recipe clears Active Look. */
    rx_active_look_for_recipe(evening_rx);
    assert(FM_FilmActiveLook_isActive());
    rx_active_look_for_recipe(-1);
    assert(!FM_FilmActiveLook_isActive() && stub_live_effect == 0);
    ui_mode = XPP_UI_MODE_PLAY;
}
/* A file of Fujimod 0.3.1 or older in the bank: it reads as chosen then, and each write from an editor makes it version 2. */
static const char old[] = "{\"name\":\"Old\",\"film_simulation\":\"Astia\",\"white_balance\":\"kelvin\",\"wb_kelvin\":4350,"
    "\"white_balance_red\":3,\"high_iso_nr\":-2,\"iso\":-1,\"grain_roughness\":\"weak\",\"tone_effects\":\"vignette medium\","
    "\"future_key\":7}";
static void version_2(const char *name, int color)
{
    static settings_recipe_t s;
    const struct file *f = file_at(NEW_FOLDER, "OLD.JSN");
    assert(f && HAS(f, "\"schema_version\": 2") && HAS(f, "future_key"));
    assert(!HAS(f, "wb_kelvin") && !HAS(f, "high_iso_nr") && !HAS(f, "grain_roughness") && !HAS(f, "tone_effects"));
    assert(FM_RecipeUpgrade(f->text, f->length, text, sizeof text) == 0);      /* nothing old is left */
    memcpy(text, f->text, sizeof text);
    assert(FM_RecipeDocument_read(X70_SETTINGS_PROCESSOR, text, f->length, FM_RECIPE_ANY_FIELDS, &s) > 0);
    assert(!strcmp(s.name, name) && !strcmp(s.film_simulation, "Astia") && s.color == color);
    assert(s.white_balance.mode == SETTINGS_RECIPE_WHITE_BALANCE_MODE_KELVIN && s.white_balance.kelvin == 4350);
    assert(s.white_balance.shift_red == 3 && s.noise_reduction == -2);
    assert(s.shooting.iso == SETTINGS_RECIPE_SHOOTING_ISO_AUTO_1);
    assert(s.grain.roughness == SETTINGS_RECIPE_GRAIN_ROUGHNESS_WEAK && s.vignette == SETTINGS_RECIPE_VIGNETTE_MEDIUM);
}
static void old_file(void)
{
    struct FM_EditorRecipe first, look;
    const unsigned int failures = FM_RecipeStore_failures();
    const struct file *const f = file_put(NEW_FOLDER, "OLD.JSN", old, sizeof old - 1);
    ++epoch_now;
    tick();
    assert(pins_decode("{\"c1\":\"OLD.JSN\"}", 16) == 1);
    writes = 0;
    run();
    const int at = item("OLD.JSN");
    assert(at >= 0 && BANK->slot[0] == at && !strcmp(BANK->item[at].name, "Old") && !BANK->item[at].is_protected);
    assert(!writes && !strcmp(f->text, old));                   /* reading leaves the file */
    const struct rx_recipe *r = &rx_recipes[rx_find("OLD.JSN")];
    assert(r->value[RX_RED] == 3 && r->present & 1u << RX_NR);
    first = look = BANK->item[at].look;

    assert(FM_RecipeStore_setLocked(at, 1) == FM_ED_SAVE_OK);
    run();
    version_2("Old", 0);
    assert(HAS(f, "protected") && !memcmp(&BANK->item[at].look, &first, sizeof first));

    (void)file_put(NEW_FOLDER, "OLD.JSN", old, sizeof old - 1);
    assert(FM_RecipeStore_setLocked(at, 0) == FM_ED_SAVE_OK);
    run();
    (void)file_put(NEW_FOLDER, "OLD.JSN", old, sizeof old - 1);
    assert(FM_RecipeStore_setName(at, "Renamed") == FM_ED_SAVE_OK);
    run();
    version_2("Renamed", 0);
    assert(!memcmp(&BANK->item[at].look, &first, sizeof first));

    (void)file_put(NEW_FOLDER, "OLD.JSN", old, sizeof old - 1);
    look.data[COLOR_AT] = 1;                    /* COLOR +3 */
    assert(FM_RecipeStore_save(at, FM_ED_NO_SLOT, 0, &look) == FM_ED_SAVE_OK);
    run();
    version_2(BANK->item[at].name, 3);
    assert(FM_RecipeStore_failures() == failures);

    const struct FM_FilmLookParams curve = {.curve = {{0, 0, 9, 0, 0}}};     /* an old file has no GRADE: recalling it ends one */
    rx_active_look_sync(&curve);
    assert(FM_FilmActiveLook_isActive());
    rx_active_look_for_recipe(rx_find("OLD.JSN"));
    assert(!FM_FilmActiveLook_isActive());

    assert(FM_RecipeStore_erase(at) == FM_ED_SAVE_OK);
    run();
    assert(!file_at(NEW_FOLDER, "OLD.JSN") && item("OLD.JSN") < 0);
}

/* A body's picker keys below 15 are in another order than the editor's films. */
static unsigned int picker_key(const char *name) { return !strcmp(name, "Neg. Standard") ? 12u : !strcmp(name, "Eterna") ? 20u : 0u; }
static const char *picker_name(unsigned int key) { return key == 12u ? "Pro Neg. Std" : key == 20u ? "Eterna" : 0; }

/* Every spelling a recipe file may use opens as the same film in the editor, and what the editor writes is a
 * film the catalog can apply. */
static void film_names(void) {
    static const struct { const char *name; unsigned int film; } names[] = {
        {"Provia", 0}, {"Standard", 0}, {"Velvia", 1}, {"Astia", 2}, {"Classic Chrome", 3},
        {"Pro Neg. Hi", 4}, {"PRO Neg. Hi", 4}, {"Pro Neg. Std", 5}, {"PRO Neg. Std", 5}, {"Neg. Standard", 5},
        {"Acros", 6}, {"Acros Yellow", 7}, {"Acros+Ye", 7}, {"Acros Red", 8}, {"ACROS + R", 8}, {"Acros Green", 9},
        {"Monochrome", 10}, {"Monochrome STD", 10}, {"Monochrome Yellow", 11}, {"Monochrome Red", 12},
        {"Monochrome+R", 12}, {"Monochrome Green", 13}, {"Sepia", 14}, {"Eterna", 20},
    };
    static const struct FM_EditorRecipeJsonLookup lookup = {.film_name = picker_name, .film_by_name = picker_key};
    static settings_recipe_t in, out;
    static struct FM_EditorRecipe recipe;
    for (unsigned int i = 0; i < sizeof names / sizeof names[0]; ++i) {
        unsigned int film;
        assert(json_parse_settings_recipe_with_len("{}", 2, &in) == 0);
        strcpy(in.film_simulation, names[i].name);
        assert(FM_EditorRecipe_fromSettingsRecipe(&in, &recipe, &lookup) == 1);
        film = (unsigned int)recipe.data[6] << 8 | recipe.data[7];
        if (film != names[i].film) fprintf(stderr, "%s is film %u\n", names[i].name, film);
        assert(film == names[i].film);
        assert(FM_EditorRecipe_toSettingsRecipe(&recipe, &out, &lookup) == 1);
        assert(rx_film_code(out.film_simulation) > 0);
        if (strcmp(names[i].name, "Neg. Standard")) assert(rx_film_code(out.film_simulation) == rx_film_code(names[i].name));
    }
}

int main(void)
{
    film_names();
    live_view();
    lut_recipes();
    struct FM_EditorRecipe look;
    settings_recipe_t s;

    FM_RecipeStore_bind(editor_bank);
    /* In playback the card is read only for an editor. */
    insert();
    run();
    assert(rx_state == RX_LOADING && !BANK->count);
    FM_RecipeStore_setWanted(1);
    run();
    assert(rx_state == RX_READY && rx_count == 2 && BANK->count == 2);
    const int evening = item("MINE.JSN"), credited = item("ORIG.JSN");
    assert(evening >= 0 && !BANK->item[evening].is_protected && !strcmp(BANK->item[evening].name, "Evening"));
    assert(credited >= 0 && BANK->item[credited].is_protected);
    assert(BANK->slot[0] == evening && BANK->slot[1] == FM_ED_SLOT_UNREADABLE && BANK->slot[2] == FM_ED_SLOT_EMPTY);

    assert(!batches);                           /* playback keeps the card for its own reads */

    /* The recipe the camera has, for the live editor's list; keeping another one takes its ISO along. */
    rx_loaded_resume_state = 2;
    rx_loaded = rx_find("MINE.JSN");
    rx_changed_mask = 1;
    run();
    assert(BANK->loaded == evening && BANK->loaded_changed);
    assert(!strcmp(FM_Recipes_listOps.author(evening), "A. Friend") && !FM_Recipes_listOps.showQr(evening));
    const struct FM_EditorLiveOps *const ops = &FM_Recipes_liveOps;
    assert(ops->start(&look) && ops->show(&BANK->item[credited].look));
    ops->keep(credited);
    assert(rx_loaded == rx_find("ORIG.JSN") && iso_recipe_set && !lent);
    assert(ops->start(&look) && ops->show(&BANK->item[evening].look));
    ops->keep(-1);
    assert(rx_loaded == -1);
    run();
    assert(BANK->loaded == -1);
    assert(FM_Recipes_listOps.setting(FM_ED_LIST_SORT, 2) == 2 && FM_Recipes_photoListOps.setting(FM_ED_LIST_SORT, -1) == 2);

    settings_saves = 0;                         /* CURRENT was written with the recipe kept above */

    /* A save changes what was edited, where the file is; the rest of the document stays. */
    look = BANK->item[evening].look;
    look.data[8 + 8] = 1;                       /* COLOR +3 */
    rx_loaded = -1;
    menu_open = 1;                              /* stock's RAW CONVERSION lies under the editor */
    assert(FM_RecipeStore_save(evening, FM_ED_NO_SLOT, 0, &look) == FM_ED_SAVE_OK);
    run();
    assert(!FM_RecipeStore_request() && writes == 1 && !FM_RecipeStore_failures());
    const struct file *f = file_at(OLD_FOLDER, "MINE.JSN");
    assert(!file_at(NEW_FOLDER, "MINE.JSN"));
    memcpy(text, f->text, sizeof text);
    const int n = FM_RecipeDocument_resolve(X70_SETTINGS_PROCESSOR, text, f->length);
    assert(n > 0 && !FM_RecipeDocument_decode(n, FM_RECIPE_ANY_FIELDS, &s));
    assert(s.color == 3 && s.white_balance.kelvin == 4350 && s.highlight == -1.0);
    assert(s.d_range_priority == SETTINGS_RECIPE_D_RANGE_PRIORITY_WEAK && s.shooting.iso == SETTINGS_RECIPE_SHOOTING_ISO_AUTO_1);
    assert(!strcmp(s.author, "A. Friend") && !strcmp(s.film_simulation, "Astia") && HAS(f, "future_key"));
    assert(rx_recipes[rx_find("MINE.JSN")].value[RX_COLOR] == 30);
    assert(!rx_save_result && rx_loaded == -1);  /* RECIPES' menu neither selects nor reports it */

    /* A new one into a slot: a file of its own in CSETTING, the slot in the map, no slot written. */
    assert(FM_RecipeStore_save(FM_ED_RECIPE_NEW, 2, "Harbour 2", &look) == FM_ED_SAVE_OK);
    run();
    f = file_at(NEW_FOLDER, "HARBOUR2.JSN");
    assert(f && HAS(f, "Harbour 2") && HAS(f, "Astia") && !strcmp(rx_pin_file(2), "HARBOUR2.JSN"));
    assert(settings_saves == 1 && rx_count == 3 && BANK->count == 3 && BANK->slot[2] == item("HARBOUR2.JSN"));
    /* PROVIA is the format's default and not in the text: it is read back as chosen all the same. */
    memset(&s, 0, sizeof s);
    json_defaults_settings_recipe(&s);
    assert(FM_EditorRecipe_fromSettingsRecipe(&s, &look, 0));
    assert(FM_RecipeStore_save(FM_ED_RECIPE_NEW, FM_ED_NO_SLOT, "Plain", &look) == FM_ED_SAVE_OK);
    run();
    f = file_at(NEW_FOLDER, "PLAIN.JSN");
    assert(f && !HAS(f, "film_simulation"));
    memcpy(text, f->text, sizeof text);
    assert(!FM_RecipeDocument_decode(FM_RecipeDocument_resolve(X70_SETTINGS_PROCESSOR, text, f->length),
                                     FM_RECIPE_ANY_FIELDS, &s));
    static struct rx_recipe plain;
    encode_check(&plain, &s);
    assert(plain.present & 1u << RX_FILM && plain.value[RX_FILM] == 1);

    /* Assigning moves; the unreadable file keeps its place on the card. */
    assert(FM_RecipeStore_assign(item("HARBOUR2.JSN"), 1) == FM_ED_SAVE_OK);
    run();
    assert(!strcmp(rx_pin_file(1), "HARBOUR2.JSN") && !rx_pin_file(2)[0] && BANK->slot[2] == FM_ED_SLOT_EMPTY);
    assert(file_at(NEW_FOLDER, "BAD.JSN") && writes == 3);

    /* The card refuses a write: the look shown is the file's again. */
    fail_write = 1;
    look = BANK->item[evening].look;
    look.data[8 + 8] = 7;
    assert(FM_RecipeStore_save(evening, FM_ED_NO_SLOT, 0, &look) == FM_ED_SAVE_OK);
    run();
    fail_write = 0;
    assert(FM_RecipeStore_failures() == 1 && BANK->item[evening].look.data[8 + 8] == 1 && !rx_save_result);

    /* The list is read again with a save asked for: the save is dropped, not put into another file. */
    writes = 0;
    assert(FM_RecipeStore_save(evening, FM_ED_NO_SLOT, 0, &look) == FM_ED_SAVE_OK);
    tick();
    files_reset();
    rx_count = 0;
    rx_state = RX_LOADING;
    run();
    assert(!writes && FM_RecipeStore_failures() == 2 && rx_state == RX_READY && BANK->count == 4 && !rx_save_pending);

    /* Lock, name and erase, with stock's menu open: the rest of the document stays. */
    const int harbour = item("HARBOUR2.JSN");
    assert(FM_RecipeStore_setLocked(harbour, 1) == FM_ED_SAVE_OK);
    run();
    f = file_at(NEW_FOLDER, "HARBOUR2.JSN");
    assert(!FM_RecipeStore_request() && HAS(f, "protected") && BANK->item[harbour].is_protected == FM_ED_LOCKED);
    assert(rx_recipes[rx_find("HARBOUR2.JSN")].protected_file && FM_RecipeStore_erase(harbour) == FM_ED_SAVE_PROTECTED);
    assert(FM_RecipeStore_setLocked(harbour, 0) == FM_ED_SAVE_OK);
    run();
    assert(!rx_recipes[rx_find("HARBOUR2.JSN")].protected_file && !BANK->item[harbour].is_protected);
    assert(FM_RecipeStore_setName(item("MINE.JSN"), "Late evening") == FM_ED_SAVE_OK);
    run();
    f = file_at(OLD_FOLDER, "MINE.JSN");
    assert(HAS(f, "Late evening") && HAS(f, "future_key") && HAS(f, "A. Friend"));
    assert(!strcmp(rx_recipes[rx_find("MINE.JSN")].name, "Late evening") && FM_RecipeStore_failures() == 2);
    fail_write = 1;
    assert(FM_RecipeStore_erase(harbour) == FM_ED_SAVE_OK);
    run();
    fail_write = 0;
    assert(FM_RecipeStore_failures() == 3 && item("HARBOUR2.JSN") == harbour && rx_find("HARBOUR2.JSN") >= 0);
    rx_deleted_index = -1;
    const int place = rx_find("HARBOUR2.JSN");
    assert(!strcmp(rx_pin_file(1), "HARBOUR2.JSN"));
    assert(FM_RecipeStore_erase(harbour) == FM_ED_SAVE_OK);
    run();
    assert(!file_at(NEW_FOLDER, "HARBOUR2.JSN") && item("HARBOUR2.JSN") < 0 && rx_find("HARBOUR2.JSN") < 0);
    assert(!rx_pin_file(1)[0] && BANK->slot[1] == FM_ED_SLOT_EMPTY && !rx_save_result && rx_deleted_index == place);

    /* A save of RECIPES' own shows in the bank. */
    ui_mode = 3;
    menu_open = 0;
    struct rx_recipe named_so = rx_recipes[rx_find("PLAIN.JSN")];
    strcpy(named_so.name, "Renamed");
    assert(!rx_request_save(rx_find("PLAIN.JSN"), RX_SAVE_RENAME, &named_so));
    run();
    assert(rx_save_result > 0 && !strcmp(BANK->item[item("PLAIN.JSN")].name, "Renamed"));
    rx_save_result = 0;

    /* RECIPES' own save still waits when the editor over RAW CONVERSION saves: RECIPES' goes first, each
     * recipe keeps its own settings, and the editor's follows once the menu has taken the first result. */
    ui_mode = XPP_UI_MODE_PLAY;
    menu_open = 1;
    named_so = rx_recipes[rx_find("PLAIN.JSN")];
    strcpy(named_so.name, "Own save");
    assert(!rx_request_save(rx_find("PLAIN.JSN"), RX_SAVE_RENAME, &named_so));
    run();
    assert(rx_save_pending);                    /* alone it waits for the menu to close */
    const struct rx_recipe plain_before = rx_recipes[rx_find("PLAIN.JSN")];
    look = BANK->item[item("MINE.JSN")].look;
    look.data[COLOR_AT] = 2;                    /* COLOR +2 */
    assert(FM_RecipeStore_save(item("MINE.JSN"), FM_ED_NO_SLOT, 0, &look) == FM_ED_SAVE_OK);
    run();
    const struct rx_recipe *own = &rx_recipes[rx_find("PLAIN.JSN")];
    assert(!rx_save_pending && rx_save_result == rx_find("PLAIN.JSN") + 1 && FM_RecipeStore_request());
    assert(!strcmp(own->name, "Own save") && !strcmp(BANK->item[item("PLAIN.JSN")].name, "Own save"));
    assert(own->present == plain_before.present && !memcmp(own->value, plain_before.value, sizeof own->value));
    assert(HAS(file_at(NEW_FOLDER, "PLAIN.JSN"), "Own save"));
    rx_save_result = 0;                         /* rx_catalog_ready, on the UI task */
    run();
    assert(!FM_RecipeStore_request() && !rx_save_pending && !rx_save_result && FM_RecipeStore_failures() == 3);
    assert(rx_recipes[rx_find("MINE.JSN")].value[RX_COLOR] == 20);
    f = file_at(OLD_FOLDER, "MINE.JSN");
    memcpy(text, f->text, sizeof text);
    assert(!FM_RecipeDocument_decode(FM_RecipeDocument_resolve(X70_SETTINGS_PROCESSOR, text, f->length), FM_RECIPE_ANY_FIELDS, &s) && s.color == 2 && !strcmp(s.name, "Late evening"));

    /* Both on one recipe: RECIPES' new name and the editor's look both stay, on the card and in the bank. */
    named_so = rx_recipes[rx_find("MINE.JSN")];
    strcpy(named_so.name, "Dusk");
    assert(!rx_request_save(rx_find("MINE.JSN"), RX_SAVE_RENAME, &named_so));
    look.data[COLOR_AT] = 1;
    assert(FM_RecipeStore_save(item("MINE.JSN"), FM_ED_NO_SLOT, 0, &look) == FM_ED_SAVE_OK);
    run();
    rx_save_result = 0;
    run();
    f = file_at(OLD_FOLDER, "MINE.JSN");
    memcpy(text, f->text, sizeof text);
    assert(!FM_RecipeDocument_decode(FM_RecipeDocument_resolve(X70_SETTINGS_PROCESSOR, text, f->length), FM_RECIPE_ANY_FIELDS, &s) && s.color == 3 && !strcmp(s.name, "Dusk"));
    assert(!strcmp(BANK->item[item("MINE.JSN")].name, "Dusk"));
    assert(BANK->item[item("MINE.JSN")].look.data[COLOR_AT] == 1);
    menu_open = 0;

    /* A locked card, and another card. */
    ui_mode = XPP_UI_MODE_PLAY;
    locked = 1;
    run();
    assert(FM_RecipeStore_canSave(FM_ED_RECIPE_NEW, FM_ED_NO_SLOT) == FM_ED_SAVE_LOCKED);
    locked = 0;
    insert();
    run();
    assert(BANK->count == 2 && BANK->slot[0] == item("MINE.JSN"));
    active_look_tests();
    old_file();
    FM_RecipeStore_setWanted(0);
    puts("editor store: ok");
    return 0;
}
