/* The editor over live view (lib/focal-editor's editor_live.h) on the camera's shooting settings.
 *
 * An edit is set the way a chosen recipe is previewed: rx_preview through stock's own menu routines,
 * with rx_snapshot_* to go back and rx_commit_preview to keep. No C1-C7 slot is written. All of it
 * runs on the UI task, as the menu does. */
#if defined(__arm__) && !defined(__SOFTFP__)
/* Data text (data_text_sources): no VFP or NEON, also where the build's flags vectorize. */
#pragma GCC target ("general-regs-only")
#endif
#include "x70mod.h"
#include "recipes_xpp.h"
#include "live_edit.h"
#include "../receive.h"
#include "fm_custom_setting.h"
#include "fm_owner.h"
#include "fm_recipe_store.h"
#include "x70_settings.h"
#include "../../lib/focal-editor-json/include/editor_recipe_json.h"
#include <string.h>

static struct {
    struct rx_snapshot before;
    struct rx_recipe values;
    settings_recipe_t document;     /* the camera's settings, then each edit put into them */
    unsigned char open, paused, changed, way;       /* paused: another editor is over this one; way: the shows until the step in between has been seen */
} live X70_DATA_REGION_ZERO(recipes_live_edit);

static struct FM_FilmLookParams active_params X70_DATA_REGION_ZERO(recipes_active_look_params);

extern volatile unsigned char ui_mode;
extern void ui_setp_publish_after_apply(void);
extern __attribute__((long_call)) int rec_setparam_publish(void);
void FM_LiveEffects_setLook(const struct FM_FilmGrade *look) __attribute__((weak));
int FM_LiveEffects_composes(void) __attribute__((weak));
int FM_XppFilmTable_liveNodes(unsigned int *out, unsigned int *key_out) __attribute__((weak));
void FM_RecipeQr_show(const char *folder, const char *file) __attribute__((weak));
void FM_FilmActiveLook_setParams(const struct FM_FilmLookParams *params) __attribute__((weak));
void FM_FilmActiveLook_setPreview(const struct FM_FilmGrade *look) __attribute__((weak));
void FM_FilmActiveLook_clearPreview(void) __attribute__((weak));
const struct FM_FilmGrade *FM_FilmActiveLook_live(void) __attribute__((weak));
int FM_FilmActiveLook_isActive(void) __attribute__((weak));

static signed char clamp_schar(int32_t v, int32_t lo, int32_t hi)
{
    if (v < lo) return (signed char)lo;
    if (v > hi) return (signed char)hi;
    return (signed char)v;
}

static void extract_params_from_recipe(const struct FM_EditorRecipe *r, struct FM_FilmLookParams *out)
{
    memset(out, 0, sizeof *out);
    if (!r || r->size < FM_ED_RECIPE_BYTES || r->data[0] != 2u) return;
    const uint8_t *const adv = r->data + 51;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 5; ++j)
            out->curve[i][j] = clamp_schar((int32_t)adv[i * 5 + j] - 128, -30, 30);
    for (int b = 0; b < 6; ++b)
        for (int s = 0; s < 3; ++s)
            out->mix[b][s] = clamp_schar((int32_t)adv[20 + b * 3 + s] - 128, -15, 15);
    if (r->size == FM_ED_RECIPE_GRADE_BYTES) {
        const uint8_t *const g = r->data + FM_ED_RECIPE_LUT_BYTES;
        for (int i = 0; i < 3; ++i) {
            out->grade_hue[i] = clamp_schar((int32_t)g[i] - 128, 0, FM_LOOK_HUES - 1);
            out->grade_strength[i] = clamp_schar((int32_t)g[3 + i] - 128, 0, 10);
            out->grade_light[i] = clamp_schar((int32_t)g[6 + i] - 128, -10, 10);
        }
        out->grade_balance = clamp_schar((int32_t)g[9] - 128, -10, 10);
    }
}

static void extract_params_from_settings(const settings_recipe_t *s, struct FM_FilmLookParams *out)
{
    memset(out, 0, sizeof *out);
    if (!s) return;
    const int32_t curves[4][5] = {
        { s->tone_curve.rgb.blacks, s->tone_curve.rgb.shadows, s->tone_curve.rgb.midtones,
          s->tone_curve.rgb.highlights, s->tone_curve.rgb.whites },
        { s->tone_curve.red.blacks, s->tone_curve.red.shadows, s->tone_curve.red.midtones,
          s->tone_curve.red.highlights, s->tone_curve.red.whites },
        { s->tone_curve.green.blacks, s->tone_curve.green.shadows, s->tone_curve.green.midtones,
          s->tone_curve.green.highlights, s->tone_curve.green.whites },
        { s->tone_curve.blue.blacks, s->tone_curve.blue.shadows, s->tone_curve.blue.midtones,
          s->tone_curve.blue.highlights, s->tone_curve.blue.whites },
    };
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 5; ++j)
            out->curve[i][j] = clamp_schar(curves[i][j], -30, 30);

    const int32_t mix[6][3] = {
        { s->color_mix.red.hue, s->color_mix.red.saturation, s->color_mix.red.luminance },
        { s->color_mix.orange.hue, s->color_mix.orange.saturation, s->color_mix.orange.luminance },
        { s->color_mix.yellow.hue, s->color_mix.yellow.saturation, s->color_mix.yellow.luminance },
        { s->color_mix.green.hue, s->color_mix.green.saturation, s->color_mix.green.luminance },
        { s->color_mix.blue.hue, s->color_mix.blue.saturation, s->color_mix.blue.luminance },
        { s->color_mix.magenta.hue, s->color_mix.magenta.saturation, s->color_mix.magenta.luminance },
    };
    for (int b = 0; b < 6; ++b)
        for (int k = 0; k < 3; ++k)
            out->mix[b][k] = clamp_schar(mix[b][k], -15, 15);

    const int32_t hue[3] = { s->color_grading.shadows.hue, s->color_grading.midtones.hue,
                             s->color_grading.highlights.hue };
    const int32_t strength[3] = { s->color_grading.shadows.strength, s->color_grading.midtones.strength,
                                  s->color_grading.highlights.strength };
    const int32_t light[3] = { s->color_grading.shadows.brightness, s->color_grading.midtones.brightness,
                               s->color_grading.highlights.brightness };
    for (int i = 0; i < 3; ++i) {
        int32_t deg = hue[i];
        if (deg < 0) deg = 0;
        else if (deg > 360 - FM_LOOK_HUE_DEGREES) deg = 360 - FM_LOOK_HUE_DEGREES;
        out->grade_hue[i] = clamp_schar((deg + FM_LOOK_HUE_DEGREES / 2) / FM_LOOK_HUE_DEGREES, 0, FM_LOOK_HUES - 1);
        out->grade_strength[i] = clamp_schar(strength[i], 0, 10);
        out->grade_light[i] = clamp_schar(light[i], -10, 10);
    }
    out->grade_balance = clamp_schar(s->color_grading.balance, -10, 10);
}

static void apply_params_to_settings(const struct FM_FilmLookParams *p, settings_recipe_t *s)
{
    if (!p || !s) return;
    s->tone_curve.rgb.blacks = p->curve[0][0];
    s->tone_curve.rgb.shadows = p->curve[0][1];
    s->tone_curve.rgb.midtones = p->curve[0][2];
    s->tone_curve.rgb.highlights = p->curve[0][3];
    s->tone_curve.rgb.whites = p->curve[0][4];
    s->tone_curve.red.blacks = p->curve[1][0];
    s->tone_curve.red.shadows = p->curve[1][1];
    s->tone_curve.red.midtones = p->curve[1][2];
    s->tone_curve.red.highlights = p->curve[1][3];
    s->tone_curve.red.whites = p->curve[1][4];
    s->tone_curve.green.blacks = p->curve[2][0];
    s->tone_curve.green.shadows = p->curve[2][1];
    s->tone_curve.green.midtones = p->curve[2][2];
    s->tone_curve.green.highlights = p->curve[2][3];
    s->tone_curve.green.whites = p->curve[2][4];
    s->tone_curve.blue.blacks = p->curve[3][0];
    s->tone_curve.blue.shadows = p->curve[3][1];
    s->tone_curve.blue.midtones = p->curve[3][2];
    s->tone_curve.blue.highlights = p->curve[3][3];
    s->tone_curve.blue.whites = p->curve[3][4];

    s->color_mix.red.hue = p->mix[0][0];
    s->color_mix.red.saturation = p->mix[0][1];
    s->color_mix.red.luminance = p->mix[0][2];
    s->color_mix.orange.hue = p->mix[1][0];
    s->color_mix.orange.saturation = p->mix[1][1];
    s->color_mix.orange.luminance = p->mix[1][2];
    s->color_mix.yellow.hue = p->mix[2][0];
    s->color_mix.yellow.saturation = p->mix[2][1];
    s->color_mix.yellow.luminance = p->mix[2][2];
    s->color_mix.green.hue = p->mix[3][0];
    s->color_mix.green.saturation = p->mix[3][1];
    s->color_mix.green.luminance = p->mix[3][2];
    s->color_mix.blue.hue = p->mix[4][0];
    s->color_mix.blue.saturation = p->mix[4][1];
    s->color_mix.blue.luminance = p->mix[4][2];
    s->color_mix.magenta.hue = p->mix[5][0];
    s->color_mix.magenta.saturation = p->mix[5][1];
    s->color_mix.magenta.luminance = p->mix[5][2];

    s->color_grading.shadows.hue = (int32_t)p->grade_hue[0] * FM_LOOK_HUE_DEGREES;
    s->color_grading.shadows.strength = p->grade_strength[0];
    s->color_grading.shadows.brightness = p->grade_light[0];
    s->color_grading.midtones.hue = (int32_t)p->grade_hue[1] * FM_LOOK_HUE_DEGREES;
    s->color_grading.midtones.strength = p->grade_strength[1];
    s->color_grading.midtones.brightness = p->grade_light[1];
    s->color_grading.highlights.hue = (int32_t)p->grade_hue[2] * FM_LOOK_HUE_DEGREES;
    s->color_grading.highlights.strength = p->grade_strength[2];
    s->color_grading.highlights.brightness = p->grade_light[2];
    s->color_grading.balance = p->grade_balance;
}

const struct FM_FilmLookParams *rx_active_look_params(void)
{
    return &active_params;
}

void rx_active_look_sync(const struct FM_FilmLookParams *params)
{
    if (params) active_params = *params;
    else memset(&active_params, 0, sizeof active_params);
    if (FM_FilmActiveLook_setParams) FM_FilmActiveLook_setParams(&active_params);
    if (FM_LiveEffects_setLook) {
        if (FM_FilmActiveLook_live) FM_LiveEffects_setLook(FM_FilmActiveLook_live());
        else if (FM_film_look_params_isNeutral(&active_params)) FM_LiveEffects_setLook(0);
    }
}

void rx_active_look_clear(void)
{
    rx_active_look_sync(0);
}

void rx_active_look_for_recipe(int recipe)
{
    if (recipe >= 0 && recipe < rx_count && rx_recipes[recipe].file[0]) {
        const struct FM_EditorRecipeBank *const bank = FM_RecipeStore_bank();
        if (bank && bank->item) {
            for (int i = 0; i < bank->count; ++i) {
                if (strcmp(bank->item[i].file, rx_recipes[recipe].file) == 0) {
                    struct FM_FilmLookParams params;
                    extract_params_from_recipe(&bank->item[i].look, &params);
                    rx_active_look_sync(&params);
                    return;
                }
            }
        }
    }
    rx_active_look_clear();
}

/* SETTING CONTROL's rows that the editor has, by enum FM_EditorControl. GRAIN EFFECT is the camera's own here, so it
 * has no row (FM_CUSTOM_SETTINGS). */
static const uint8_t controls[FM_ED_CONTROLS] = {
    [FM_ED_CONTROL_GRAIN] = FM_CUSTOM_SETTINGS, [FM_ED_CONTROL_CHROME] = FM_CUSTOM_COLOR_CHROME,
    [FM_ED_CONTROL_HALATION] = FM_CUSTOM_HALATION, [FM_ED_CONTROL_MIST] = FM_CUSTOM_MIST,
    [FM_ED_CONTROL_LEAKS] = FM_CUSTOM_LIGHT_LEAKS, [FM_ED_CONTROL_CLARITY] = FM_CUSTOM_CLARITY,
    [FM_ED_CONTROL_SKIN] = FM_CUSTOM_SMOOTH_SKIN,
};

/* The editor shows and sets a GLOBAL one too; which it is, the editor knows (FM_ED_LIST_GLOBAL). */
static void borrow(void)
{
    struct FM_CustomSet set;
    FM_BITS_ZERO(set);
    for (unsigned int i = 0; i < FM_ED_CONTROLS; ++i)
        if (controls[i] < FM_CUSTOM_SETTINGS) FM_BITS_SET(set, controls[i]);
    FM_CustomSettings_lend(&set);
}

/* Setting a value stores it; the picture takes it when the settings are published, as stock's menu and
 * Focal's do after each choice. Without this an edit waits for the next thing that publishes. */
static void show_on_camera(void)
{
    if (ui_mode != 3u) return;
    ui_setp_publish_after_apply();
    (void)rec_setparam_publish();
}

static void preview(void)
{
    borrow();
    (void)rx_preview(&live.values);
    FM_CustomSettings_lend(0);
    show_on_camera();
}

/* HIGHLIGHT and SHADOW: half a step is the mods' own, on top of stock's whole step (tone-steps). Stock builds the
 * picture's curve again only when its own step changes, so a change of the half alone goes by way of the whole step
 * on the half's other side. Stock has to take that one first (it overlooked one that stood for 31 ms). */
enum { BY_WAY_SHOWS = 4 };      /* the editor asks again every 40 ms */

static int by_way(const struct rx_recipe *before)
{
    struct rx_recipe *const now = &live.values;
    int changed = 0;
    for (int i = 0; i < 2; ++i) {
        const int field = i ? RX_SHADOW : RX_HIGHLIGHT, value = now->value[field], was = before->value[field];
        if (!(now->present & before->present & 1u << field) || value == was || value / 10 != was / 10) continue;
        now->value[field] = value / 10 * 10 + (value + was > 0 ? 10 : -10);
        changed = 1;
    }
    return changed;
}

static int live_start(struct FM_EditorRecipe *now)
{
    if (live.paused) {                      /* on with the edit: the note of the camera's settings stays */
        if (!FM_EditorRecipe_fromSettingsRecipe(&live.document, now, &rx_editor_lookup)) return 0;
        live.paused = 0;
        return 1;
    }
    rx_selection_commit();                  /* the slot chosen in the menu before this */
    /* A recall still being taken back has a snapshot of its own. */
    if (live.open || rx_selection_pending() || rx_shot_window()) return 0;
    memset(&live.values, 0, sizeof live.values);
    borrow();
    rx_capture(&live.values);
    json_defaults_settings_recipe(&live.document);
    rx_to_settings(&live.document, &live.values);
    apply_params_to_settings(&active_params, &live.document);
    const int taken = FM_EditorRecipe_fromSettingsRecipe(&live.document, now, &rx_editor_lookup);
    if (taken) rx_snapshot_take(&live.before);
    FM_CustomSettings_lend(0);
    if (!taken) return 0;
    live.open = 1;
    live.changed = live.way = 0;
    return 1;
}

static int live_show(const struct FM_EditorRecipe *look)
{
    if (!live.open || rx_shot_window()) return 0;       /* never inside a capture */
    if (live.way && --live.way) return 0;
    /* What the editor has no setting for stays the camera's. */
    if (!FM_EditorRecipe_updateSettingsRecipe(look, &live.document, &rx_editor_lookup)) return 0;
    const struct rx_recipe before = live.values;
    rx_from_settings(&live.values, &live.document);
    live.values.present &= ~RX_ISO_FIELDS;              /* the look, not the exposure */
    if (by_way(&before)) live.way = BY_WAY_SHOWS;
    preview();
    live.changed = 1;
    return !live.way;
}

static void live_cancel(void)
{
    if (!live.open) return;
    if (FM_FilmActiveLook_clearPreview) FM_FilmActiveLook_clearPreview();
    if (live.changed) {
        borrow();
        rx_snapshot_restore(&live.before);
        FM_CustomSettings_lend(0);
        show_on_camera();
    } else {
        rx_active_look_sync(&live.before.look);
    }
    live.open = live.paused = 0;
    rx_settings_edited();
}

static void live_keep(int item)
{
    if (!live.open) return;
    const struct FM_EditorRecipeBank *const bank = FM_RecipeStore_bank();
    const int recipe = item >= 0 && item < bank->count ? rx_find(bank->item[item].file) : -1;
    const int another = item != FM_ED_LIVE_AS_LOADED && recipe >= 0 && recipe != rx_loaded;
    if (another) {                          /* its ISO comes with it, as when RECIPES loads it */
        const struct rx_recipe *const from = &rx_recipes[recipe];
        for (int field = RX_AUTO3_BASE; field <= RX_AUTO3_SHUTTER; ++field) live.values.value[field] = from->value[field];
        live.values.present = (live.values.present & ~RX_ISO_FIELDS) | (from->present & RX_ISO_FIELDS);
        if (live.values.present & RX_ISO_FIELDS) {
            preview();
            live.changed = 1;
        }
    }
    if (live.changed) {
        borrow();
        rx_commit_preview(&live.values);
        FM_CustomSettings_lend(0);
        rx_isor_put(live.before.isor);      /* the commit ends an ISO RECIPE the look does not name */
    }
    struct FM_FilmLookParams kept;
    extract_params_from_settings(&live.document, &kept);
    if (FM_FilmActiveLook_clearPreview) FM_FilmActiveLook_clearPreview();
    rx_active_look_sync(&kept);
    live.open = live.paused = 0;
    if (item != FM_ED_LIVE_AS_LOADED) rx_editor_loaded(recipe);
    if (another) rx_isor_apply(&rx_recipes[recipe]);
    rx_settings_edited();
}

static void live_pause(void)
{
    live.paused = live.open;
}

static int live_settled(void) { return !rx_shot_window(); }

static void live_tone(const struct FM_FilmGrade *look)
{
    if (FM_FilmActiveLook_setPreview) FM_FilmActiveLook_setPreview(look);
    if (FM_LiveEffects_setLook) FM_LiveEffects_setLook(look);
}

/* A film with a table of its own is shown by the same stage as the effects; stock shows its own films. */
static unsigned int live_shown(void)
{
    if (FM_LiveEffects_composes && FM_LiveEffects_composes()) return FM_ED_LIVE_FILM | FM_ED_LIVE_EFFECTS;
    return FM_XppFilmTable_liveNodes && FM_XppFilmTable_liveNodes(0, 0) ? 0 : FM_ED_LIVE_FILM;
}

const struct FM_EditorLiveOps FM_Recipes_liveOps = {live_start, live_show, live_cancel, live_keep, live_tone, live_shown, live_pause,
                                                    live_settled};

/* ---- the recipe list ---- */

/* SORT BY, SHOW and FILM last until the camera is switched off: a new member in SETTINGS.JSN's recipes
 * section would make a card from before it refuse the C1..C7 map there. */
static uint8_t list_kept[FM_ED_LIST_AUTO_UPDATE];

static int list_setting(int what, int value)
{
    if (what < FM_ED_LIST_AUTO_UPDATE) {
        if (value >= 0) list_kept[what] = (uint8_t)value;
        return list_kept[what];
    }
    if (what == FM_ED_LIST_AUTO_UPDATE) {
        if (value >= 0) (void)rx_set_auto_update(value);
        return rx_auto_update();
    }
    const unsigned int id = controls[what - FM_ED_LIST_GLOBAL];
    if (!FM_CustomSetting_owner(id)) return -1;
    if (value >= 0 && value != FM_CustomSetting_isGlobal(id)) {
        FM_CustomSetting_global[id] = value;
        FM_NativeSettingsRequestSave(&FM_CustomSetting_controlSettings, 0);
    }
    return FM_CustomSetting_isGlobal(id);
}

static int catalog_index(int item)
{
    const struct FM_EditorRecipeBank *const bank = FM_RecipeStore_bank();
    return item >= 0 && item < bank->count && bank->item[item].file[0] ? rx_find(bank->item[item].file) : -1;
}

static const char *author(int item)
{
    const int recipe = catalog_index(item);
    return recipe >= 0 ? rx_recipes[recipe].author : "";
}

static const char *owner(const char *name)
{
    if (name) (void)FM_setOwnerName(name);
    return FM_ownerName();
}

static int show_qr(int item)
{
    const int recipe = catalog_index(item);
    if (recipe < 0 || !FM_RecipeQr_show) return 0;
    FM_RecipeQr_show(FM_Recipes_savedFolder(rx_recipes[recipe].file), rx_recipes[recipe].file);
    return 1;
}

static int import_recipe(void)
{
    return FM_RecipeImport_openWhenShown && FM_RecipeImport_openWhenShown(1);
}

extern const char *FM_MyMenu_slotStep(unsigned int slot, int step) __attribute__((weak));

static const char *slot_menu(int slot, int step)
{
    return FM_MyMenu_slotStep && slot >= 0 ? FM_MyMenu_slotStep((unsigned int)slot, step) : 0;
}

const struct FM_EditorListOps FM_Recipes_listOps = {list_setting, author, owner, show_qr, import_recipe, slot_menu};
const struct FM_EditorListOps FM_Recipes_photoListOps = {list_setting, author, owner, 0, 0, slot_menu};
