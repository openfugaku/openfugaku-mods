/* X-T20 2.11 binding for FM_RawDevelop.
 *
 * Drives stock RAW CONVERSION strictly through RAM paths:
 * - reads via setp_effective_get(0x344..0x353) + FM_Xt20Raw_current
 * - writes via raw_film_apply(prop, key, 0, 0) (and weak FM_filmRawApply for 0x346)
 *   + weak FM_Xt20Raw_apply for mod effects
 * - reverts via raw_conversion_init(1)
 * - triggers preview (Q), save JPEG (OK), and back/close (BACK) via ui_post_message.
 * Never touches settings banks or flash. */
#if defined(__arm__) && !defined(__SOFTFP__)
/* Data text (data_text_sources): no VFP or NEON, also where the build's flags vectorize. */
#pragma GCC target ("general-regs-only")
#endif
#include "fm_raw_develop_xt20.h"
#include "fm_lut_engine.h"
#include "lut_catalog.h"
#include "fm_xt20_raw.h"
#include "crop.h"
#include "output.h"
#include "fm_film_raw_conversion.h"
#include "fm_film_xpp_choices.h"
#include <string.h>

enum {
    SETP_RAW_EXPOSURE = 0x344u,
    SETP_RAW_DRANGE = 0x345u,
    SETP_RAW_FSIM = 0x346u,
    SETP_RAW_GRAIN = 0x347u,
    SETP_RAW_WB = 0x348u,
    SETP_RAW_WB_KELVIN = 0x349u,
    SETP_RAW_WB_SHIFT_R = 0x34bu,
    SETP_RAW_WB_SHIFT_B = 0x34cu,
    SETP_RAW_COLOR = 0x34du,
    SETP_RAW_SHARPNESS = 0x34eu,
    SETP_RAW_NR = 0x34fu,
    SETP_RAW_HIGHLIGHT = 0x350u,
    SETP_RAW_SHADOW = 0x351u,
    SETP_RAW_LMO = 0x352u,
    SETP_RAW_COLORSPACE = 0x353u,

    SCREEN_FRAME_218 = 218u,
    SCREEN_FRAME_220 = 220u,
    SCREEN_FRAME_222 = 222u,
    SCREEN_PLAY_MENU = 263u,
    SCREEN_FRAME_223 = 223u,    /* the frame screen on the EVF */
    SCREEN_FRAME_226 = 226u,
    SCREEN_FRAME_232 = 232u,
    SCREEN_RAW_LIST = 392u,
    SCREEN_PREVIEW = 393u,
    SCREEN_PROCESSING = 394u,
};

struct xt20_ui_message {
    unsigned int code;
    unsigned int argument;
    unsigned char payload[0x44];
};

extern volatile unsigned short osd_current_screen;
extern int ui_post_message(const struct xt20_ui_message *message);
extern unsigned int setp_effective_get(unsigned int setting);
extern void raw_film_apply(unsigned int setting, unsigned int key, unsigned int r2, unsigned int r3);
extern void raw_conversion_init(unsigned int force);
extern unsigned int raw_conversion_leave_preview(void);
extern unsigned int raw_conversion_develop(void);
extern const volatile uint16_t play_task_state[];
extern volatile uint16_t ui_screen_step[];
enum { RAW_CONVERSION_SCREENS = 0x84 };
enum {
    PLAY_TASK_STATE = 1, PLAY_TASK_STEP = 0xa6 / 2,     /* halfwords of play_task_state */
    PLAY_TASK_RESTING = 2, PLAY_STEP_LEFT = 0, PLAY_STEP_PREVIEW = 6,
};
/* Optional mod integrations are declared in their own library headers. */

static struct FM_RawDevelopCrop crop_request;
static uint8_t crop_request_valid;
static int straighten_request;
static unsigned int turn_quarter_turns;
static int turn_mirror;
static unsigned int output_size, output_quality;

void FM_RawDevelop_setCrop(const struct FM_RawDevelopCrop *crop)
{
    if (crop) {
        crop_request = *crop;
        crop_request_valid = 1;
    } else {
        crop_request_valid = 0;
    }
    FM_Xt20Raw_setCrop(crop);
}

void FM_RawDevelop_setStraighten(int half_degrees)
{
    straighten_request = half_degrees;
    FM_Xt20Raw_setStraighten(half_degrees);
}

void FM_RawDevelop_setTurn(unsigned int quarter_turns_clockwise, int mirror)
{
    turn_quarter_turns = quarter_turns_clockwise & 3u;
    turn_mirror = mirror != 0;
    FM_Xt20Raw_setTurn(turn_quarter_turns, turn_mirror);
}

void FM_RawDevelop_setOutput(unsigned int size, unsigned int quality)
{
    if (size > 2u || quality > 1u) return;
    output_size = size;
    output_quality = quality;
    FM_Xt20Raw_setOutput(size, quality);
}

enum FM_RawDevelopScreen FM_RawDevelopXt20_classifyScreen(unsigned int screen)
{
    switch (screen) {
    case SCREEN_RAW_LIST:
        return FM_RAWDEV_SCREEN_RAW_LIST;
    case SCREEN_PROCESSING:
        return FM_RAWDEV_SCREEN_PROCESSING;
    case SCREEN_PREVIEW:
        return FM_RAWDEV_SCREEN_PREVIEW;
    case SCREEN_PLAY_MENU:
        return FM_RAWDEV_SCREEN_MENU;
    case SCREEN_FRAME_218:
    case SCREEN_FRAME_220:
    case SCREEN_FRAME_222:
    case SCREEN_FRAME_223:
    case SCREEN_FRAME_226:
    case SCREEN_FRAME_232:
        return FM_RAWDEV_SCREEN_FRAME;
    default:
        return FM_RAWDEV_SCREEN_OTHER;
    }
}

static unsigned int map_key(enum FM_RawDevelopKey key)
{
    switch (key) {
    case FM_RAWDEV_KEY_Q:
        return XPP_KEY_K_Q;
    case FM_RAWDEV_KEY_OK:
        return XPP_KEY_EXE_M;
    case FM_RAWDEV_KEY_BACK:
        return XPP_KEY_DISP_B;
    default:
        return 0;
    }
}

static int key_slot_from_code(unsigned int code)
{
    switch (code) {
    case XPP_KEY_K_Q:    return 0;
    case XPP_KEY_EXE_M:  return 1;
    case XPP_KEY_DISP_B: return 2;
    default:             return -1;
    }
}

static void xt20_press_key(void *ctx, enum FM_RawDevelopKey key)
{
    struct FM_RawDevelopXt20 *dev = (struct FM_RawDevelopXt20 *)ctx;
    unsigned int code = map_key(key);
    int slot = key_slot_from_code(code);
    if (slot < 0) return;
    ++dev->posted_presses[slot];
    struct xt20_ui_message msg = {0};
    msg.code = code; /* Phase 0 = press (0x400 is repeat, 0x800 is release). */
    (void)ui_post_message(&msg);
}

static void xt20_release_key(void *ctx, enum FM_RawDevelopKey key)
{
    struct FM_RawDevelopXt20 *dev = (struct FM_RawDevelopXt20 *)ctx;
    unsigned int code = map_key(key);
    int slot = key_slot_from_code(code);
    if (slot < 0) return;
    ++dev->posted_releases[slot];
    struct xt20_ui_message msg = {0};
    msg.code = code | 0x800u;
    (void)ui_post_message(&msg);
}

int FM_RawDevelopXt20_consumePostedKey(struct FM_RawDevelopXt20 *dev,
                                       unsigned int key, unsigned int is_release)
{
    if (!dev) return 0;
    int slot = key_slot_from_code(key);
    if (slot < 0) return 0;
    uint8_t *cnt = is_release ? &dev->posted_releases[slot] : &dev->posted_presses[slot];
    if (!*cnt) return 0;
    --(*cnt);
    return 1;
}

static int8_t clamp_shift(unsigned int raw_key)
{
    /* Stock WB shift picker keys are 0..18 representing -9..+9 (9 = 0). */
    int v = (int)raw_key - 9;
    if (v < -9) v = -9;
    if (v > 9) v = 9;
    return (int8_t)v;
}

/* setp_effective_get gives an added film only to stock's own menu readers; any
 * other caller gets PROVIA, the stock film that carries it. */
static uint16_t read_film(struct FM_RawDevelopXt20 *dev)
{
    unsigned int key;
    if (!dev->lut_read) {
        dev->lut = FM_filmRawLut();
        dev->lut_read = 1;
    }
    if (dev->lut) return FM_RAWDEV_FILM_LUT;
    if (xpp_menu_stock_transient_shown(SETP_RAW_FSIM, &key))
        return (uint16_t)key;
    return (uint16_t)setp_effective_get(SETP_RAW_FSIM);
}

/* The engine's effective LUT opacity when the editor opens, rounded to the nearest 10 percent. */
static uint8_t read_lut_amount(void)
{
    unsigned int opacity = FM_LutEngine_opacity();
    if (!opacity) return 100u;
    if (opacity > 100u) opacity = 100u;
    opacity = (opacity + 5u) / 10u * 10u;
    if (opacity < 10u) opacity = 10u;
    if (opacity > 100u) opacity = 100u;
    return (uint8_t)opacity;
}

static void xt20_read_params(void *ctx, struct FM_RawDevelopParams *out)
{
    struct FM_RawDevelopXt20 *dev = (struct FM_RawDevelopXt20 *)ctx;
    memset(out, 0, sizeof(*out));
    out->push_pull = (uint8_t)setp_effective_get(SETP_RAW_EXPOSURE);
    out->dynamic_range = (uint8_t)setp_effective_get(SETP_RAW_DRANGE);
    out->film = read_film(dev);
    out->lut_amount = read_lut_amount();
    out->grain = (uint8_t)setp_effective_get(SETP_RAW_GRAIN);
    out->wb = (uint8_t)setp_effective_get(SETP_RAW_WB);
    unsigned int kelvin_key = setp_effective_get(SETP_RAW_WB_KELVIN);
    out->wb_kelvin = (uint8_t)(kelvin_key <= 30u ? 30u - kelvin_key : 0u);
    out->wb_shift_r = clamp_shift(setp_effective_get(SETP_RAW_WB_SHIFT_R));
    out->wb_shift_b = clamp_shift(setp_effective_get(SETP_RAW_WB_SHIFT_B));
    out->color = (uint8_t)setp_effective_get(SETP_RAW_COLOR);
    out->sharpness = (uint8_t)setp_effective_get(SETP_RAW_SHARPNESS);
    out->nr = (uint8_t)setp_effective_get(SETP_RAW_NR);
    out->highlight = (uint8_t)setp_effective_get(SETP_RAW_HIGHLIGHT);
    out->shadow = (uint8_t)setp_effective_get(SETP_RAW_SHADOW);
    out->lmo = (uint8_t)setp_effective_get(SETP_RAW_LMO);
    out->color_space = (uint8_t)setp_effective_get(SETP_RAW_COLORSPACE);

    out->clarity = (uint8_t)FM_Xt20Raw_current(FM_RAW_CLARITY);
    out->color_chrome = (uint8_t)FM_Xt20Raw_current(FM_RAW_CHROME);
    out->color_chrome_blue = (uint8_t)FM_Xt20Raw_current(FM_RAW_BLUE);
    if (FM_Xt20Raw_hasToneHalf()) {
        out->highlight_half = (uint8_t)FM_Xt20Raw_current(FM_RAW_HIGHLIGHT);
        out->shadow_half = (uint8_t)FM_Xt20Raw_current(FM_RAW_SHADOW);
    }
    out->smooth_skin = (uint8_t)FM_Xt20Raw_current(FM_RAW_SMOOTH_SKIN);
}

static void apply_stock(unsigned int prop, unsigned int key)
{
    if (prop == SETP_RAW_FSIM) {
        FM_filmRawApply(prop, key);
    } else {
        raw_film_apply(prop, key, 0, 0);
    }
}

static void clear_lut_request(struct FM_RawDevelopXt20 *dev)
{
    if (dev->lut_token) FM_LutEngine_conversionCancel();
    dev->lut_key = 0;
    dev->lut_dr = 0;
    dev->lut_token = 0;
    dev->lut_pending = 0;
    dev->lut_fingerprint = 0;
    dev->lut_failed = 0;
}

static const struct FM_RawEffects *effects_request;
static const struct FM_FilmGrade *look_request;

void FM_RawDevelop_setEffects(const struct FM_RawEffects *effects)
{
    effects_request = effects;
    if (!effects) FM_Xt20Raw_setEffects(0);
}

void FM_RawDevelop_setLook(const struct FM_FilmGrade *look)
{
    look_request = look;
    if (!look) FM_filmRawSetGrade(0);
}

static int lut_film(unsigned int film)
{
    return FM_RawDevelop_isLutKey(film) || film == FM_RAWDEV_FILM_LUT;
}

/* The RAW conversion uses the editor's LUT AMOUNT instead of the global LUT opacity;
 * a non-LUT film clears it (0 never reaches the still path). */
static void set_lut_conversion_opacity(const struct FM_RawDevelopParams *applied)
{
    unsigned int amount = 0;
    if (applied && lut_film(applied->film)) {
        amount = applied->lut_amount ? applied->lut_amount : 100u;
        if (amount > 100u) amount = 100u;
    }
    FM_LutEngine_setConversionOpacity(amount);
}

static void repush_conversion_requests(const struct FM_RawDevelopParams *applied)
{
    if (effects_request) FM_Xt20Raw_setEffects(effects_request);
    if (look_request) FM_filmRawSetGrade(look_request);
    /* Reopening stock RAW CONVERSION after a saved JPEG runs raw_conversion_init,
     * which clears the conversion library's crop/straighten state; push the
     * active editor session's requests again right before every development. */
    FM_Xt20Raw_setCrop(crop_request_valid ? &crop_request : 0);
    FM_Xt20Raw_setStraighten(straighten_request);
    FM_Xt20Raw_setTurn(turn_quarter_turns, turn_mirror);
    FM_Xt20Raw_setOutput(output_size, output_quality);
    set_lut_conversion_opacity(applied);
}

static int xt20_ready_to_develop(void *ctx, const struct FM_RawDevelopParams *applied)
{
    struct FM_RawDevelopXt20 *dev = (struct FM_RawDevelopXt20 *)ctx;
    if (!FM_RawDevelop_isLutKey(applied->film)) {
        repush_conversion_requests(applied);
        return 1;
    }
    if (dev->lut_failed || !dev->lut_token || applied->film != dev->lut_key) return -1;
    unsigned int fingerprint = 0;
    int status = FM_LutEngine_conversionStatus(dev->lut_token, &fingerprint);
    if (status == 0) return 0;
    if (status < 0 || !fingerprint) {
        dev->lut_failed = 1;
        dev->lut_pending = 0;
        dev->lut_token = 0;
        return -1;
    }
    dev->lut_pending = 0;
    dev->lut_fingerprint = fingerprint;
    FM_filmRawRestoreLut(fingerprint);
    repush_conversion_requests(applied);
    return 1;
}

static void xt20_fallback_params(void *ctx, struct FM_RawDevelopParams *params)
{
    struct FM_RawDevelopXt20 *dev = (struct FM_RawDevelopXt20 *)ctx;
    clear_lut_request(dev);
    FM_LutEngine_setConversionOpacity(0);
    FM_filmRawRestoreLut(0);
    apply_stock(SETP_RAW_FSIM, 0);
    params->film = 0;
}

static int lut_entry_request(struct FM_RawDevelopXt20 *dev, unsigned int film,
                             unsigned int dynamic_range)
{
    unsigned int index = film - FM_RAWDEV_FILM_LUT_FIRST;
    const struct lut_entry *entry = lut_catalog_entry(index);
    unsigned int range = dynamic_range == 2 ? 400u : (dynamic_range == 1 ? 200u : 100u);
    int base = entry ? FM_LutEngine_entryBaseAt(entry, (int)range) : 0;
    unsigned int needed = base == 400 ? LUT_BASE_DR400 : LUT_BASE_DR100;
    int valid = entry && entry->status == LUT_READY && entry->bases && base &&
        (entry->bases & needed);
    unsigned int token = valid ? FM_LutEngine_conversionRequest(entry->path, (int)range) : 0;
    dev->lut_key = film;
    dev->lut_dr = dynamic_range;
    dev->lut_pending = 0;
    dev->lut_fingerprint = 0;
    if (token) {
        dev->lut_token = token;
        dev->lut_pending = 1;
        dev->lut_failed = 0;
        return 1;
    }
    if (dev->lut_token) FM_LutEngine_conversionCancel();
    dev->lut_token = 0;
    dev->lut_failed = 1;
    FM_filmRawRestoreLut(0);
    return 0;
}

static void xt20_apply_params(void *ctx, const struct FM_RawDevelopParams *d,
                              const struct FM_RawDevelopParams *a)
{
    struct FM_RawDevelopXt20 *dev = (struct FM_RawDevelopXt20 *)ctx;
    if (d->push_pull != a->push_pull) apply_stock(SETP_RAW_EXPOSURE, d->push_pull);
    if (d->dynamic_range != a->dynamic_range) apply_stock(SETP_RAW_DRANGE, d->dynamic_range);
    if (FM_RawDevelop_isLutKey(d->film)) {
        if (d->film != a->film) apply_stock(SETP_RAW_FSIM, 0);
        if (d->film != a->film || d->dynamic_range != a->dynamic_range ||
            dev->lut_key != d->film || dev->lut_dr != d->dynamic_range || !dev->lut_token) {
            (void)lut_entry_request(dev, d->film, d->dynamic_range);
        } else if (!dev->lut_pending && dev->lut_fingerprint) {
            FM_filmRawRestoreLut(dev->lut_fingerprint);
        }
    } else if (d->film == FM_RAWDEV_FILM_LUT && d->film != a->film) {
        clear_lut_request(dev);
        apply_stock(SETP_RAW_FSIM, 0);
        FM_filmRawRestoreLut(dev->lut);
    } else if (d->film != a->film) {
        clear_lut_request(dev);
        apply_stock(SETP_RAW_FSIM, d->film);
    }
    if (d->grain != a->grain) apply_stock(SETP_RAW_GRAIN, d->grain);
    if (d->wb != a->wb) apply_stock(SETP_RAW_WB, d->wb);
    if (d->wb_kelvin != a->wb_kelvin) {
        unsigned int kelvin_key = d->wb_kelvin <= 30u ? 30u - d->wb_kelvin : 30u;
        apply_stock(SETP_RAW_WB_KELVIN, kelvin_key);
    }
    if (d->wb_shift_r != a->wb_shift_r) apply_stock(SETP_RAW_WB_SHIFT_R, (unsigned int)(d->wb_shift_r + 9));
    if (d->wb_shift_b != a->wb_shift_b) apply_stock(SETP_RAW_WB_SHIFT_B, (unsigned int)(d->wb_shift_b + 9));
    if (d->color != a->color) apply_stock(SETP_RAW_COLOR, d->color);
    if (d->sharpness != a->sharpness) apply_stock(SETP_RAW_SHARPNESS, d->sharpness);
    if (d->nr != a->nr) apply_stock(SETP_RAW_NR, d->nr);
    if (d->highlight != a->highlight) apply_stock(SETP_RAW_HIGHLIGHT, d->highlight);
    if (d->shadow != a->shadow) apply_stock(SETP_RAW_SHADOW, d->shadow);
    if (d->lmo != a->lmo) apply_stock(SETP_RAW_LMO, d->lmo);
    if (d->color_space != a->color_space) apply_stock(SETP_RAW_COLORSPACE, d->color_space);

    if (d->clarity != a->clarity) FM_Xt20Raw_apply(FM_RAW_CLARITY, d->clarity);
    if (d->color_chrome != a->color_chrome) FM_Xt20Raw_apply(FM_RAW_CHROME, d->color_chrome);
    if (d->color_chrome_blue != a->color_chrome_blue) FM_Xt20Raw_apply(FM_RAW_BLUE, d->color_chrome_blue);
    if (d->highlight_half != a->highlight_half) FM_Xt20Raw_apply(FM_RAW_HIGHLIGHT, d->highlight_half);
    if (d->shadow_half != a->shadow_half) FM_Xt20Raw_apply(FM_RAW_SHADOW, d->shadow_half);
    if (d->smooth_skin != a->smooth_skin) FM_Xt20Raw_apply(FM_RAW_SMOOTH_SKIN, d->smooth_skin);
}

static void xt20_revert_as_shot(void *ctx)
{
    struct FM_RawDevelopXt20 *dev = (struct FM_RawDevelopXt20 *)ctx;
    clear_lut_request(dev);
    raw_conversion_init(1u);
}

/* The playback task of stock: the state it is in and the step it is at. It
 * drops a command that does not fit them. */
static int play_task_at(unsigned int step)
{
    return play_task_state[PLAY_TASK_STATE] == PLAY_TASK_RESTING && play_task_state[PLAY_TASK_STEP] == step;
}

/* Post one of its commands. The stock handler also marks RAW CONVERSION's screens
 * busy until an answer that comes only with a screen change; a busy preview
 * screen ignores OK and BACK. */
static void post_direct(unsigned int (*command)(void))
{
    const uint16_t step = ui_screen_step[RAW_CONVERSION_SCREENS];
    command();
    ui_screen_step[RAW_CONVERSION_SCREENS] = step;
}

/* What BACK and Q post to that task, without their screen changes: leave the
 * preview, then develop the list's settings. Stock's UI stays on the preview
 * screen, where OK stores the last development. */
static enum FM_RawDevelopDirect xt20_develop_direct(void *ctx)
{
    struct FM_RawDevelopXt20 *dev = (struct FM_RawDevelopXt20 *)ctx;
    if (!dev->picture_serial_fn) return FM_RAWDEV_DIRECT_BUSY;
    if (play_task_at(PLAY_STEP_LEFT)) {
        dev->left_posted = 0;
        dev->picture_serial = dev->picture_serial_fn();
        post_direct(raw_conversion_develop);
        return FM_RAWDEV_DIRECT_STARTED;
    }
    if (!dev->left_posted) {
        if (!play_task_at(PLAY_STEP_PREVIEW)) return FM_RAWDEV_DIRECT_BUSY;
        post_direct(raw_conversion_leave_preview);
        dev->left_posted = 1;
    }
    return FM_RAWDEV_DIRECT_LEAVING;
}

static int xt20_preview_rests(void *ctx)
{
    (void)ctx;
    return play_task_at(PLAY_STEP_PREVIEW);
}

static int xt20_develop_done(void *ctx)
{
    struct FM_RawDevelopXt20 *dev = (struct FM_RawDevelopXt20 *)ctx;
    return dev->picture_serial_fn && dev->picture_serial_fn() != dev->picture_serial;
}

void FM_RawDevelopXt20_setPictureSerial(struct FM_RawDevelopXt20 *dev,
                                        unsigned int (*picture_serial_fn)(void))
{
    if (!dev) return;
    dev->picture_serial_fn = picture_serial_fn;
    dev->sm.ops.develop_direct = picture_serial_fn ? xt20_develop_direct : 0;
    dev->sm.ops.develop_done = picture_serial_fn ? xt20_develop_done : 0;
}

unsigned int FM_RawDevelopXt20_detailPlane(unsigned int *serial_out)
{
    if (serial_out)
        *serial_out = __atomic_load_n(&FM_Xt20Raw_detailSerial, __ATOMIC_ACQUIRE);
    return __atomic_load_n(&FM_Xt20Raw_detailPlane, __ATOMIC_ACQUIRE);
}

static void xt20_set_draft(void *ctx, int draft)
{
    (void)ctx;
    FM_Xt20Raw_setDraft(draft);
}

static void xt20_on_changed(void *ctx, enum FM_RawDevelopPhase phase)
{
    struct FM_RawDevelopXt20 *dev = (struct FM_RawDevelopXt20 *)ctx;
    if (dev->on_changed) dev->on_changed(dev->context, phase);
}

void FM_RawDevelopXt20_init(struct FM_RawDevelopXt20 *dev,
                            void (*on_changed)(void *context, enum FM_RawDevelopPhase phase),
                            void *context)
{
    memset(dev, 0, sizeof(*dev));
    dev->on_changed = on_changed;
    dev->context = context;
    struct FM_RawDevelopOps ops = {
        .context = dev,
        .press_key = xt20_press_key,
        .release_key = xt20_release_key,
        .read_params = xt20_read_params,
        .apply_params = xt20_apply_params,
        .ready_to_develop = xt20_ready_to_develop,
        .fallback_params = xt20_fallback_params,
        .revert_as_shot = xt20_revert_as_shot,
        .set_draft = xt20_set_draft,
        .on_changed = xt20_on_changed,
        .preview_rests = xt20_preview_rests,
        .develop_direct = 0,
        .develop_done = 0,
    };
    FM_RawDevelop_init(&dev->sm, &ops);
}

void FM_RawDevelopXt20_open(struct FM_RawDevelopXt20 *dev, uint32_t now_ms, int auto_preview)
{
    FM_RawDevelop_open(&dev->sm, now_ms, auto_preview);
}

void FM_RawDevelopXt20_step(struct FM_RawDevelopXt20 *dev, uint32_t now_ms)
{
    FM_RawDevelop_step(&dev->sm, FM_RawDevelopXt20_classifyScreen(osd_current_screen), now_ms);
}

void FM_RawDevelopXt20_close(struct FM_RawDevelopXt20 *dev, uint32_t now_ms)
{
    FM_RawDevelop_close(&dev->sm, now_ms);
}

unsigned int FM_RawDevelopXt20_abort(struct FM_RawDevelopXt20 *dev, uint32_t now_ms)
{
    const unsigned int held = map_key(dev->sm.held_key);
    crop_request_valid = 0;
    straighten_request = 0;
    turn_quarter_turns = 0;
    turn_mirror = 0;
    FM_Xt20Raw_setTurn(0, 0);
    output_size = 0;
    output_quality = 0;
    FM_Xt20Raw_setOutput(0u, 0u);
    FM_LutEngine_setConversionOpacity(0);
    FM_RawDevelop_setEffects(0);
    FM_RawDevelop_setLook(0);
    FM_RawDevelop_abort(&dev->sm, now_ms);
    return held;
}

unsigned int FM_RawDevelopXt20_filmList(uint16_t *keys, unsigned int capacity)
{
    unsigned int count = 0;
    if (keys && capacity)
        count = FM_filmRawChoices(keys, capacity);
    if (count > capacity) count = capacity;
    if (keys) {
        unsigned int entries = lut_catalog_count();
        for (unsigned int i = 0; i < entries && count < capacity; ++i) {
            const struct lut_entry *entry = lut_catalog_entry(i);
            if (entry && entry->status == LUT_READY && entry->bases)
                keys[count++] = (uint16_t)(FM_RAWDEV_FILM_LUT_FIRST + i);
        }
    }
    return count;
}

const char *FM_RawDevelopXt20_filmName(unsigned int key)
{
    if (FM_RawDevelop_isLutKey(key)) {
        const struct lut_entry *entry = lut_catalog_entry(key - FM_RAWDEV_FILM_LUT_FIRST);
        return entry ? entry->name : 0;
    }
    return FM_filmRawName(key);
}

const char *FM_RawDevelopXt20_filmShort(unsigned int key)
{
    if (FM_RawDevelop_isLutKey(key)) {
        const struct lut_entry *entry = lut_catalog_entry(key - FM_RAWDEV_FILM_LUT_FIRST);
        return entry ? entry->short_name : 0;
    }
    return 0;
}

/* Only a card film's key depends on what else is on the card. */
unsigned int FM_RawDevelopXt20_filmIdentity(unsigned int key)
{
    return FM_RawDevelop_filmIdentity(key, FM_filmChoiceIdentity);
}

unsigned int FM_RawDevelopXt20_filmKey(unsigned int identity)
{
    return FM_RawDevelop_filmKey(identity, FM_filmChoiceKey);
}

int FM_RawDevelopXt20_hasModEffects(void)
{
    return 1;
}

int FM_RawDevelopXt20_hasToneHalf(void)
{
    return FM_Xt20Raw_hasToneHalf();
}
