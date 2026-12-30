/* Live-view 3D LUT preview for ported film tables, Color Chrome / FX Blue,
 * Highlight Rolloff, Split Toning, and Monochromatic Color (WC / MG).
 *
 * Composes all active per-pixel sRGB effects into a single 17^3 LUT3D_RGB_NODE
 * table on FM_PHASE_MAIN whenever a setting or film changes, and streams it
 * through lib/live-view-looks (FM_Lv3d) whenever no custom .cube LUT is active. */
#ifndef FM_LIVE_EFFECTS_HOST_ONLY
#pragma GCC target("general-regs-only")
#endif

#include "live_effects.h"
#include "fm_film_tables_xpp.h"
#include "fm_film_tables_events.h"
#include "fm_luts_events.h"
#include "fm_lv3d_product.h"
#include "fm_film_recipe.h"
#include "fm_film_engine.h"
#include "film_derive.h"
#include "lut3d.h"
#include <stddef.h>
#include <string.h>

#ifndef FM_LIVE_EFFECTS_HOST_ONLY
#include "fm_camera_state.h"
#include "fm_event.h"
#include "../include/fm_live_view_looks.h"
#include "fm_work.h"
#include "fm_json.h"
#include "x70_json.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "x70mod.h"
#include "xpp_menu_entries.h"
#include "xpp_settings.h"

#endif

enum {
    SLOT_USER   = 2u,
    SLOT_WRITER = 1u,
    WRITER_RETRY_MS = 20,
    MEMORY_RETRY_MS = 500,
};

static unsigned int clamp_u8(int v)
{
    return v < 0 ? 0u : v > 255 ? 255u : (unsigned int)v;
}

static void chrome_map(void *context, int ycc[3])
{
    unsigned int y = clamp_u8((ycc[0] + 128) >> 8);
    unsigned int word = y | y << 8 |
                        clamp_u8(128 + ((ycc[1] + 128) >> 8)) << 16 |
                        clamp_u8(128 + ((ycc[2] + 128) >> 8)) << 24;
    if (!x70_chrome_rows(context, (unsigned char *)&word, 1, 1, 4))
        ycc[0] -= (int)(y - (word & 0xffu)) * 256;
}

static void tone_map(void *context, int ycc[3])
{
    const struct x70_tone_tables *t = context;
    int y_in = ycc[0];
    if (y_in < 0) y_in = 0;
    if (y_in > 65280) y_in = 65280;
    unsigned int yi = (unsigned int)y_in >> 8;
    unsigned int yn = yi < 255u ? yi + 1u : 255u;
    int part = y_in & 255;
    int y_out = (int)t->luma[yi] * 256 + ((int)t->luma[yn] - (int)t->luma[yi]) * part;
    unsigned int ym = clamp_u8((y_out + 128) >> 8);
    unsigned int c = t->chroma[ym];
    int scale = (int)(c & 0x1ffu);
    int cb_off = (int)((c >> 16) & 255u) - 128;
    int cr_off = (int)(c >> 24) - 128;
    ycc[0] = y_out;
    ycc[1] = ((ycc[1] * scale + 128) >> 8) + cb_off * 256;
    ycc[2] = ((ycc[2] * scale + 128) >> 8) + cr_off * 256;
}

void FM_LiveEffects_compose(unsigned int nodes[FM_LIVE_EFFECTS_NODES],
                            const unsigned int *base_nodes,
                            const struct x70_chrome_tables *chrome,
                            const struct x70_tone_tables *tone,
                            const struct FM_FilmGrade *look)
{
    const unsigned int identity = LUT3D_RGB_NODE(128u * 4u, 128u * 8u, 128u * 8u);
    if (base_nodes) {
        if (nodes != base_nodes)
            for (unsigned int i = 0; i < FM_LIVE_EFFECTS_NODES; ++i)
                nodes[i] = base_nodes[i];
    } else {
        for (unsigned int i = 0; i < FM_LIVE_EFFECTS_NODES; ++i)
            nodes[i] = identity;
    }
    if (chrome)
        film_derive_then(nodes, 17, FM_Lut3dPreparedKnots, chrome_map, (void *)chrome);
    if (tone)
        film_derive_then(nodes, 17, FM_Lut3dPreparedKnots, tone_map, (void *)tone);
    if (look)
        film_derive_then(nodes, 17, FM_Lut3dPreparedKnots, FM_film_look_ycc, (void *)look);
}

#ifndef FM_LIVE_EFFECTS_HOST_ONLY

static unsigned int effect_nodes[2][FM_LIVE_EFFECTS_NODES]
    X70_DATA_REGION_BULK(live_effects_nodes) __attribute__((aligned(64)));

static X70_SHARED volatile unsigned int slot_users[2];
static X70_SHARED volatile unsigned int active_slot;
static X70_SHARED volatile unsigned int active_rev;
static X70_SHARED volatile unsigned int slot_rev[2];
static unsigned int rev_counter;
static unsigned int pinned_slot;

static unsigned int last_film_key, last_chrome_key, last_tone_key;

/* Exposed for emulator checks / telemetry. */
X70_SHARED volatile unsigned int FM_LiveEffects_enabled;
X70_SHARED volatile unsigned int FM_LiveEffects_builds;
X70_SHARED volatile unsigned int FM_LiveEffects_activeMask;

/* Set while the camera's own matrix and tone stages show a look's mix and curves (FM_FilmLiveGradeAsked).
 * The table then has to show the look only for the grading and what the matrix misses of the mix, and with a LUT,
 * which replaces the picture after those stages. Without them it shows all of it. */
static X70_SHARED unsigned int stock_shows;

static int in_table(const struct FM_FilmGrade *look, int has_film, unsigned int lut)
{
    const struct FM_LookPlan plan = FM_LookPipeline_plan(has_film, lut != 0, 1, look);
    return plan.table_look || ((plan.isp_curves || plan.isp_mix) && !stock_shows);
}

/* The live editor's ADVANCED, over everything else: over a LUT too, whose own table it then starts from.
 * Written by the UI task; a table made meanwhile is made again for the new look_revision. */
static struct FM_FilmGrade editor_looks[2] X70_DATA_REGION_LATE(live_effects_looks);
static struct FM_FilmGrade *editor_look;     /* a new one goes beside the one in use */
static X70_SHARED volatile unsigned int look_revision, look_on, look_neutral;
static unsigned int last_look_key, last_lut_key;

static int acquire_writer(unsigned int slot)
{
    unsigned int expected = 0;
    return __atomic_compare_exchange_n(&slot_users[slot], &expected, SLOT_WRITER, 0,
                                       __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
}

static void release_writer(unsigned int slot)
{
    __atomic_fetch_and(&slot_users[slot], ~SLOT_WRITER, __ATOMIC_RELEASE);
}

static int retain_slot(unsigned int slot)
{
    unsigned int cur = __atomic_load_n(&slot_users[slot], __ATOMIC_ACQUIRE);
    for (;;) {
        if (cur & SLOT_WRITER)
            return 0;
        if (__atomic_compare_exchange_n(&slot_users[slot], &cur, cur + SLOT_USER, 1,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return 1;
    }
}

static void release_slot(unsigned int slot)
{
    __atomic_sub_fetch(&slot_users[slot], SLOT_USER, __ATOMIC_RELEASE);
}

static void rebuild_work(void);
FM_WORK_DEFINE(live_effects_work, rebuild_work, FM_PHASE_MAIN);

static void rebuild_work(void)
{
    const unsigned int on = __atomic_load_n(&FM_LiveEffects_enabled, __ATOMIC_ACQUIRE);
    const unsigned int look_key = __atomic_load_n(&look_revision, __ATOMIC_ACQUIRE);
    const unsigned int look_active = __atomic_load_n(&look_on, __ATOMIC_ACQUIRE);
    const struct FM_FilmGrade *cur_look = look_active ? __atomic_load_n(&editor_look, __ATOMIC_ACQUIRE) : 0;
    unsigned int neutral = 0;
    const unsigned int lut_key = cur_look ? FM_Lv3dProduct_request(&neutral, 0) : 0;
    unsigned int film_key = 0, chrome_key = 0, tone_key = 0;
    int has_film = (on || cur_look) && !lut_key && FM_XppFilmTable_liveNodes(NULL, &film_key);
    const struct FM_LookPlan plan = FM_LookPipeline_plan(has_film, lut_key != 0, 1, cur_look);
    bool shown = false;
    const struct FM_FilmLiveGradeAsked stages = { (plan.isp_curves || plan.isp_mix) ? cur_look : 0, &shown };
    FM_FilmLiveGradeAsked_emit(&stages);
    stock_shows = shown;
    const unsigned int has_look = cur_look && (plan.table_look || ((plan.isp_curves || plan.isp_mix) && !stock_shows));
    const struct FM_FilmGrade *const look = has_look ? cur_look : 0;
    if (!on && !has_look) {
        __atomic_store_n(&active_rev, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&FM_LiveEffects_activeMask, 0u, __ATOMIC_RELEASE);
        last_film_key = last_chrome_key = last_tone_key = 0;
        last_look_key = last_lut_key = 0;
        return;
    }

    struct x70_chrome_config chrome_cfg;
    struct x70_tone_settings tone_cfg;
    int tone_mono = 0;
    int has_chrome = 0, has_tone = 0;
    chrome_key = 0;
    tone_key = 0;
    const struct FM_LiveViewLookAsked asked = {
        .chrome = &chrome_cfg, .chrome_key = &chrome_key, .has_chrome = &has_chrome,
        .tone = &tone_cfg, .tone_mono = &tone_mono, .tone_key = &tone_key, .has_tone = &has_tone,
    };
    FM_LiveViewLookAsked_emit(&asked);

    if (!has_film && !has_chrome && !has_tone && !has_look) {
        __atomic_store_n(&active_rev, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&FM_LiveEffects_activeMask, 0u, __ATOMIC_RELEASE);
        last_film_key = last_chrome_key = last_tone_key = 0;
        return;
    }

    if (__atomic_load_n(&active_rev, __ATOMIC_ACQUIRE) &&
        film_key == last_film_key && chrome_key == last_chrome_key && tone_key == last_tone_key &&
        lut_key == last_lut_key && (has_look ? look_key : 0) == last_look_key)
        return;

    unsigned int next = 1u - __atomic_load_n(&active_slot, __ATOMIC_RELAXED);
    if (!acquire_writer(next)) {
        (void)FM_Work_scheduleAfter(&live_effects_work, WRITER_RETRY_MS);
        return;
    }

    unsigned int *dst = effect_nodes[next];
    int ok = 1, starved = 0;
    int copied_film = 0;
    if (has_film) {
        copied_film = FM_XppFilmTable_liveNodes(dst, &film_key);
        if (!copied_film) has_film = 0;
    }
    if (lut_key) {
        copied_film = FM_Lv3dProduct_copy(lut_key, dst);
        if (!copied_film) ok = 0;
        else if (lut_key >> 20 < 100u)
            lut3d_rgb_scale_opacity(dst, dst, FM_LIVE_EFFECTS_NODES, lut_key >> 20);
    }

    struct x70_chrome_tables *ct = NULL;
    if (ok && has_chrome) {
        ct = x70_malloc(sizeof *ct);
        starved = !ct;
        if (!ct || x70_chrome_prepare(&chrome_cfg, ct))
            ok = 0;
    }

    struct x70_tone_tables *tt = NULL;
    if (ok && has_tone) {
        tt = x70_malloc(sizeof *tt);
        starved = !tt;
        if (!tt || !x70_tone_prepare(&tone_cfg, tone_mono, 0, 16, 16, tt))
            ok = 0;
    }

    if (ok) {
        if (!has_film && !has_chrome && !has_tone && !has_look) {
            release_writer(next);
            __atomic_store_n(&active_rev, 0u, __ATOMIC_RELEASE);
            __atomic_store_n(&FM_LiveEffects_activeMask, 0u, __ATOMIC_RELEASE);
            last_film_key = last_chrome_key = last_tone_key = 0;
        } else {
            FM_LiveEffects_compose(dst, copied_film ? dst : NULL, ct, tt, look);
            last_look_key = has_look ? look_key : 0;
            last_lut_key = lut_key;
            __atomic_store_n(&look_neutral, neutral, __ATOMIC_RELEASE);
            last_film_key = film_key;
            last_chrome_key = chrome_key;
            last_tone_key = tone_key;
            rev_counter = (rev_counter % 0x7fffeu) + 1u;
            __atomic_store_n(&slot_rev[next], rev_counter, __ATOMIC_RELEASE);
            release_writer(next);
            __atomic_store_n(&active_slot, next, __ATOMIC_RELEASE);
            __atomic_store_n(&FM_LiveEffects_activeMask,
                             (has_film ? 1u : 0u) | (has_chrome ? 2u : 0u) | (has_tone ? 4u : 0u) | (has_look ? 8u : 0u),
                             __ATOMIC_RELEASE);
            __atomic_add_fetch(&FM_LiveEffects_builds, 1u, __ATOMIC_RELAXED);
            __atomic_store_n(&active_rev, rev_counter, __ATOMIC_RELEASE);
        }
    } else {
        release_writer(next);
    }

    if (tt) x70_free(tt);
    if (ct) x70_free(ct);
    /* The bulk region has no room for a permanent copy of these tables. With
     * no memory now, the old preview would stay until the next change. */
    if (starved) (void)FM_Work_scheduleAfter(&live_effects_work, MEMORY_RETRY_MS);
    /* The LUT or the look changed while the table was made. */
    if ((lut_key && !copied_film) || look_key != __atomic_load_n(&look_revision, __ATOMIC_ACQUIRE))
        (void)FM_Work_scheduleAfter(&live_effects_work, WRITER_RETRY_MS);
}

void FM_LiveEffects_setLook(const struct FM_FilmGrade *look)
{
    if (look && !FM_film_look_isActive(look)) look = 0;
    if (!look && !look_on) return;
    if (look) {
        struct FM_FilmGrade *const next = &editor_looks[editor_look == editor_looks];
        *next = *look;
        next->developed = 0u;
        __atomic_store_n(&editor_look, next, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&look_on, look != 0, __ATOMIC_RELEASE);
    __atomic_add_fetch(&look_revision, 1u, __ATOMIC_RELEASE);
    if (look) FM_LiveViewLooks_start();
    (void)FM_Work_schedule(&live_effects_work);
}

int FM_LiveEffects_composes(void)
{
    if (__atomic_load_n(&FM_LiveEffects_enabled, __ATOMIC_ACQUIRE))
        return 1;
    const unsigned int look_active = __atomic_load_n(&look_on, __ATOMIC_ACQUIRE);
    if (!look_active)
        return 0;
    const struct FM_FilmGrade *cur_look = __atomic_load_n(&editor_look, __ATOMIC_ACQUIRE);
    unsigned int neutral;
    const unsigned int lut_key = cur_look ? FM_Lv3dProduct_request(&neutral, 0) : 0;
    return cur_look && in_table(cur_look, !lut_key && FM_XppFilmTable_liveNodes(NULL, NULL), lut_key);
}

int FM_LiveEffects_overLut(void) { return look_on && (FM_LiveEffects_activeMask & 8u); }

void FM_LiveEffects_notify(void)
{
    if (__atomic_load_n(&FM_LiveEffects_enabled, __ATOMIC_ACQUIRE) || look_on)
        (void)FM_Work_schedule(&live_effects_work);
}

static void on_film_table_changed(const struct FM_FilmTableLiveChanged *event)
{
    (void)event;
    FM_LiveEffects_notify();
}
FM_ON(FM_FilmTableLiveChanged, on_film_table_changed);

unsigned int FM_LiveEffects_request(unsigned int *neutral_revision)
{
    if (!__atomic_load_n(&FM_LiveEffects_enabled, __ATOMIC_ACQUIRE) && !look_on)
        return 0;
    unsigned int rev = __atomic_load_n(&active_rev, __ATOMIC_ACQUIRE);
    if (!rev)
        return 0;
    *neutral_revision = look_on ? __atomic_load_n(&look_neutral, __ATOMIC_ACQUIRE) : 0;
    return FM_LIVE_EFFECTS_TAG | (rev & 0x7ffffu) | (100u << 20);
}

const unsigned int *FM_LiveEffects_pin(unsigned int revision)
{
    unsigned int want = revision & 0x7ffffu;
    if (!want)
        return NULL;
    unsigned int slot = __atomic_load_n(&active_slot, __ATOMIC_ACQUIRE);
    if (!retain_slot(slot))
        return NULL;
    if (__atomic_load_n(&slot_rev[slot], __ATOMIC_ACQUIRE) != want) {
        release_slot(slot);
        return NULL;
    }
    pinned_slot = slot;
    return effect_nodes[slot];
}

void FM_LiveEffects_unpin(void)
{
    release_slot(pinned_slot);
}

static void on_product_unpinned(const struct FM_Lv3dProductUnpinned *event)
{
    (void)event;
    FM_LiveEffects_unpin();
}
FM_ON(FM_Lv3dProductUnpinned, on_product_unpinned);

/* ---- Settings persistence (FUJIMOD/SETTINGS.JSN section "live-effects") ---- */

static char settings_buffer[128];
static volatile int live_effects_choice;

static void apply_enabled(unsigned int value)
{
    value = value ? 1u : 0u;
    live_effects_choice = (int)value;
    unsigned int prev = __atomic_exchange_n(&FM_LiveEffects_enabled, value, __ATOMIC_ACQ_REL);
    if (value) {
        FM_LiveViewLooks_start();
        (void)FM_Work_schedule(&live_effects_work);
    } else if (prev) {
        __atomic_store_n(&active_rev, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&FM_LiveEffects_activeMask, 0u, __ATOMIC_RELEASE);
        last_film_key = last_chrome_key = last_tone_key = 0;
    }
}

static int live_effects_decode(const char *text, int length)
{
    jsmntok_t tokens[3];
    struct x70_json json;
    int preview = 1;   /* shown unless turned off */
    if (x70_json_parse(&json, text, length, tokens, 3) || tokens[0].type != JSMN_OBJECT)
        return -22;
    int t = x70_json_find(&json, 0, "preview");
    if (t < 0) {
        if (tokens[0].size)
            return -22;
    } else {
        if (tokens[t].type != JSMN_PRIMITIVE || tokens[0].size != 1)
            return -22;
        const char *v = text + tokens[t].start;
        int n = tokens[t].end - tokens[t].start;
        if (n == 4 && v[0] == 't' && v[1] == 'r' && v[2] == 'u' && v[3] == 'e')
            preview = 1;
        else if (n == 5 && v[0] == 'f' && v[1] == 'a' && v[2] == 'l' && v[3] == 's' && v[4] == 'e')
            preview = 0;
        else
            return -22;
    }
    apply_enabled((unsigned int)preview);
    return 1;
}

static int live_effects_encode(struct x70_json_writer *w)
{
    unsigned int on = __atomic_load_n(&FM_LiveEffects_enabled, __ATOMIC_ACQUIRE);
    x70_json_text(w, on ? "{}" : "{\"preview\":false}");
    return w->error ? -28 : 0;
}

X70_SHARED struct x70_settings_file live_effects_settings =
    X70_SETTINGS_SECTION("live-effects", live_effects_decode, live_effects_encode,
                         settings_buffer, sizeof settings_buffer, 0);
XPP_SETTINGS_FILE(live_effects_settings);

/* ---- Menu toggle: SET-UP > SCREEN SET-UP > LIVE EFFECTS PREVIEW ---- */

static const struct x70_setting_choice off_on_choices[] = {
    {"OFF", 0}, {"ON", 1}, {0, 0}
};
static const char *const off_on_labels[] = {"OFF", "ON"};

static void preview_changed(int value)
{
    apply_enabled(value ? 1u : 0u);
    FM_NativeSettingsRequestSave(&live_effects_settings, 0);
}

X70_MENU_ITEM(live_effects_preview_item, VALUE) = { .icon_resource = XPP_ASSIGN_FILM_ICON,
    .parent = &xpp_menu_screen_node,
    .key = 0x116,
    .label = "LIVE EFFECTS PREVIEW",
    .file = &live_effects_settings,
    .value = &live_effects_choice,
    .choices = off_on_choices,
    .choice_labels = off_on_labels,
    .changed = preview_changed,
};

/* The menu rows whose effect the composed table carries. VIGNETTE is drawn by
 * position and stays a plain list. */
int FM_LiveEffects_showsRow(const char *identity)
{
    static const char *const rows[] = {
        "color_chrome_effect_item", "color_chrome_blue_item", "tone_rolloff_item",
        "tone_shadow_item", "tone_shadow_hue_item", "tone_highlight_item",
        "tone_highlight_hue_item", "tone_balance_item",
    };
    if (!__atomic_load_n(&FM_LiveEffects_enabled, __ATOMIC_ACQUIRE)) return 0;
    for (unsigned int i = 0; i < sizeof rows / sizeof rows[0]; ++i)
        if (!strcmp(identity, rows[i])) return 1;
    return 0;
}

static void look_changed(void)
{
    FM_LiveEffects_notify();
}
FM_ON(FM_LiveViewLookChanged, look_changed);

static void state_changed(void)
{
    FM_LiveEffects_notify();
}
FM_ON(FM_CameraStateChanged, state_changed);

#endif /* !FM_LIVE_EFFECTS_HOST_ONLY */
