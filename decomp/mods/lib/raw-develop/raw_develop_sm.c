#include "fm_raw_develop.h"
#include <string.h>

enum {
    KEY_HOLD_MS = 60,
    KEY_GAP_MS = 40,
    OPEN_TIMEOUT_MS = 10000,
    BACK_TIMEOUT_MS = 3000,
    /* A full-size development with mod passes after stock's own (e.g. a
     * straighten rotation of the 6000x4000 plane) takes longer than stock's
     * develop alone; the timeout only guards a stuck conversion. */
    DEVELOP_TIMEOUT_MS = 120000,
    CREATE_TIMEOUT_MS = 15000,
    CLOSE_TIMEOUT_MS = 6000,
    BACK_RETRY_MS = 1200,       /* one BACK per screen; a slow change is not a lost key */
    STORE_SETTLE_MS = 1500,     /* the list this long after OK: stock stored nothing */
    PARAMS_READY_TIMEOUT_MS = 5000, /* LUT bank not ready: develop with PROVIA instead */
};

enum {
    FAIL_OPEN_TIMEOUT = 1,
    FAIL_BACK_TIMEOUT = 2,
    FAIL_DEVELOP_TIMEOUT = 3,
    FAIL_CREATE_TIMEOUT = 4,
    FAIL_CLOSE_TIMEOUT = 5,
};

int FM_RawDevelop_paramsEqual(const struct FM_RawDevelopParams *a,
                              const struct FM_RawDevelopParams *b)
{
    if (a == b) return 1;
    if (!a || !b) return 0;
    return a->push_pull == b->push_pull
        && a->dynamic_range == b->dynamic_range
        && a->film == b->film
        && a->grain == b->grain
        && a->wb == b->wb
        && a->wb_kelvin == b->wb_kelvin
        && a->wb_shift_r == b->wb_shift_r
        && a->wb_shift_b == b->wb_shift_b
        && a->color == b->color
        && a->sharpness == b->sharpness
        && a->nr == b->nr
        && a->highlight == b->highlight
        && a->shadow == b->shadow
        && a->lmo == b->lmo
        && a->color_space == b->color_space
        && a->clarity == b->clarity
        && a->color_chrome == b->color_chrome
        && a->color_chrome_blue == b->color_chrome_blue
        && a->highlight_half == b->highlight_half
        && a->shadow_half == b->shadow_half
        && a->smooth_skin == b->smooth_skin
        && a->lut_amount == b->lut_amount;
}

uint64_t FM_RawDevelop_pictureKey(const struct FM_RawDevelopParams *params, uint64_t tools_key)
{
    const uint8_t *bytes = (const uint8_t *)params;
    uint64_t key = tools_key ^ 1469598103934665603ull;
    for (unsigned int i = 0; i < sizeof *params; ++i) key = (key ^ bytes[i]) * 1099511628211ull;
    return key ? key : 1u;
}

int FM_RawDevelop_toneKey(unsigned int key, unsigned int half)
{
    /* half 1..13 is -2..+4 in half steps, the key 6..0 the same in whole ones. */
    return half >= 1u && half <= 13u ? (int)(13u - half) / 2 : (int)key;
}

static void set_phase(struct FM_RawDevelop *rd, enum FM_RawDevelopPhase phase, uint32_t now_ms)
{
    if (rd->phase == phase) return;
    rd->phase = phase;
    rd->phase_at_ms = now_ms;
    if (rd->ops.on_changed) rd->ops.on_changed(rd->ops.context, phase);
}

static void release_held(struct FM_RawDevelop *rd, uint32_t now_ms)
{
    if (rd->held_key == FM_RAWDEV_KEY_NONE) return;
    if (rd->ops.release_key) rd->ops.release_key(rd->ops.context, rd->held_key);
    rd->held_key = FM_RAWDEV_KEY_NONE;
    rd->release_at_ms = now_ms ? now_ms : 1u;
}

static void fail_with(struct FM_RawDevelop *rd, uint8_t reason, uint32_t now_ms)
{
    release_held(rd, now_ms);
    rd->fail_reason = reason;
    rd->want_preview = 0;
    rd->want_full = 0;
    rd->want_create = 0;
    rd->want_revert = 0;
    rd->waiting_ready = 0;
    set_phase(rd, FM_RAWDEV_FAILED, now_ms);
}

static int key_ready(const struct FM_RawDevelop *rd, uint32_t now_ms)
{
    if (rd->held_key != FM_RAWDEV_KEY_NONE) return 0;
    if (rd->release_at_ms && (uint32_t)(now_ms - rd->release_at_ms) < KEY_GAP_MS) return 0;
    return 1;
}

static void pump_key_release(struct FM_RawDevelop *rd, uint32_t now_ms)
{
    if (rd->held_key == FM_RAWDEV_KEY_NONE) return;
    if ((uint32_t)(now_ms - rd->key_at_ms) < KEY_HOLD_MS) return;
    release_held(rd, now_ms);
}

static int send_key(struct FM_RawDevelop *rd, enum FM_RawDevelopKey key, uint32_t now_ms)
{
    if (!key_ready(rd, now_ms)) return 0;
    rd->held_key = key;
    rd->key_at_ms = now_ms;
    if (rd->ops.press_key) rd->ops.press_key(rd->ops.context, key);
    return 1;
}

static int takes_keys(const struct FM_RawDevelop *rd, enum FM_RawDevelopScreen screen)
{
    return screen != FM_RAWDEV_SCREEN_PREVIEW || !rd->ops.preview_rests || rd->ops.preview_rests(rd->ops.context);
}

/* A second BACK on a screen stock is still leaving would land on the next one. */
static void send_back(struct FM_RawDevelop *rd, enum FM_RawDevelopScreen screen, uint32_t now_ms)
{
    if (rd->back_pending && (uint32_t)(now_ms - rd->back_at_ms) < BACK_RETRY_MS) return;
    if (!takes_keys(rd, screen) || !send_key(rd, FM_RAWDEV_KEY_BACK, now_ms)) return;
    rd->back_pending = 1;
    rd->back_screen = screen;
    rd->back_at_ms = now_ms;
}

static void begin_create(struct FM_RawDevelop *rd, uint32_t now_ms)
{
    rd->ok_sent = 0;
    rd->list_seen = 0;
    set_phase(rd, FM_RAWDEV_CREATING, now_ms);
}

/* A draft preview is not what stock would store: go back to the list and
 * develop the JPEG at full size first. */
static void create_or_redevelop(struct FM_RawDevelop *rd, uint32_t now_ms)
{
    if (rd->preview_draft) set_phase(rd, FM_RAWDEV_PREVIEW_BACK, now_ms);
    else begin_create(rd, now_ms);
}

static void begin_close(struct FM_RawDevelop *rd, uint32_t now_ms)
{
    rd->want_preview = 0;
    rd->want_full = 0;
    rd->want_create = 0;
    rd->want_revert = 0;
    rd->waiting_ready = 0;
    rd->close_pending = 0;
    rd->close_at_ms = now_ms;
    set_phase(rd, FM_RAWDEV_CLOSING, now_ms);
}

void FM_RawDevelop_init(struct FM_RawDevelop *rd, const struct FM_RawDevelopOps *ops)
{
    memset(rd, 0, sizeof(*rd));
    if (ops) rd->ops = *ops;
}

void FM_RawDevelop_open(struct FM_RawDevelop *rd, uint32_t now_ms, int auto_preview)
{
    struct FM_RawDevelopOps ops = rd->ops;
    memset(rd, 0, sizeof(*rd));
    rd->ops = ops;
    rd->auto_preview = auto_preview ? 1u : 0u;
    set_phase(rd, FM_RAWDEV_OPENING, now_ms);
}

int FM_RawDevelop_pictureHeld(const struct FM_RawDevelop *rd)
{
    return !rd->want_create && !rd->want_full && rd->phase != FM_RAWDEV_IDLE && rd->phase != FM_RAWDEV_OPENING &&
           rd->ops.picture_held && rd->ops.picture_held(rd->ops.context, &rd->desired, rd->tools_key);
}

static int develop_dirty(const struct FM_RawDevelop *rd)
{
    return !FM_RawDevelop_paramsEqual(&rd->desired, &rd->applied) ||
           rd->tools_key != rd->applied_tools_key;
}

void FM_RawDevelop_setParams(struct FM_RawDevelop *rd, const struct FM_RawDevelopParams *params)
{
    if (!params) return;
    if (!FM_RawDevelop_paramsEqual(&rd->desired, params)) {
        rd->waiting_ready = 0;
        rd->params_fallback = 0;
        rd->fallback_reason = 0;
    }
    rd->desired = *params;
    rd->dirty = develop_dirty(rd) ? 1u : 0u;
    if (rd->dirty) {
        rd->want_full = 0;
        rd->preview_valid = 0;
        if (rd->auto_preview) rd->want_preview = 1;
    }
}

void FM_RawDevelop_setToolsKey(struct FM_RawDevelop *rd, uint64_t key)
{
    if (!rd || rd->tools_key == key) return;
    rd->tools_key = key;
    rd->dirty = develop_dirty(rd) ? 1u : 0u;
    if (rd->dirty) {
        rd->want_full = 0;
        rd->preview_valid = 0;
        if (rd->auto_preview) rd->want_preview = 1;
    }
}

void FM_RawDevelop_requestPreview(struct FM_RawDevelop *rd)
{
    if (rd->phase == FM_RAWDEV_IDLE || rd->phase == FM_RAWDEV_CLOSING || rd->phase == FM_RAWDEV_FAILED)
        return;
    rd->want_preview = 1;
}

int FM_RawDevelop_requestFull(struct FM_RawDevelop *rd)
{
    if (rd->phase != FM_RAWDEV_PREVIEW_READY || rd->dirty || rd->want_preview || rd->want_create ||
        rd->want_revert || !rd->preview_valid || !rd->preview_draft || rd->preview_full || !rd->ops.set_draft)
        return 0;
    rd->want_full = 1;
    rd->want_preview = 1;
    return 1;
}

void FM_RawDevelop_requestCreate(struct FM_RawDevelop *rd)
{
    if (rd->phase == FM_RAWDEV_IDLE || rd->phase == FM_RAWDEV_CLOSING || rd->phase == FM_RAWDEV_FAILED)
        return;
    rd->want_create = 1;
    rd->create_refused = 0;
    if (rd->dirty || !rd->preview_valid) rd->want_preview = 1;
}

void FM_RawDevelop_revertAsShot(struct FM_RawDevelop *rd)
{
    if (rd->phase == FM_RAWDEV_IDLE || rd->phase == FM_RAWDEV_CLOSING || rd->phase == FM_RAWDEV_FAILED)
        return;
    rd->desired = rd->as_shot;
    rd->want_revert = 1;
    rd->waiting_ready = 0;
    rd->dirty = 1;
    rd->preview_valid = 0;
    if (rd->auto_preview) rd->want_preview = 1;
}

void FM_RawDevelop_close(struct FM_RawDevelop *rd, uint32_t now_ms)
{
    if (rd->phase == FM_RAWDEV_IDLE || rd->phase == FM_RAWDEV_CLOSING) return;
    /* A store in progress finishes first, so its JPEG is counted. */
    if (rd->phase == FM_RAWDEV_CREATING && rd->ok_sent) {
        rd->close_pending = 1;
        return;
    }
    begin_close(rd, now_ms);
}

int FM_RawDevelop_needsReopen(const struct FM_RawDevelop *rd)
{
    return rd->phase == FM_RAWDEV_CREATED &&
        (rd->want_preview || rd->want_create || rd->want_revert);
}

void FM_RawDevelop_resume(struct FM_RawDevelop *rd, uint32_t now_ms)
{
    if (rd->phase != FM_RAWDEV_CREATED) return;
    rd->resume = 1;
    set_phase(rd, FM_RAWDEV_OPENING, now_ms);
}

void FM_RawDevelop_abort(struct FM_RawDevelop *rd, uint32_t now_ms)
{
    release_held(rd, now_ms);
    rd->want_preview = 0;
    rd->want_full = 0;
    rd->want_create = 0;
    rd->want_revert = 0;
    rd->waiting_ready = 0;
    rd->close_pending = 0;
    rd->direct = 0;
    rd->leaving = 0;
    set_phase(rd, FM_RAWDEV_IDLE, now_ms);
}

static void apply_pending_params(struct FM_RawDevelop *rd)
{
    if (rd->want_revert) {
        rd->want_revert = 0;
        if (rd->ops.revert_as_shot) rd->ops.revert_as_shot(rd->ops.context);
        if (rd->ops.read_params) {
            rd->ops.read_params(rd->ops.context, &rd->applied);
            rd->as_shot = rd->applied;
        } else {
            rd->applied = rd->as_shot;
        }
        /* If user edited again after revert, apply those deltas on top. */
        if (!FM_RawDevelop_paramsEqual(&rd->desired, &rd->applied)) {
            if (rd->ops.apply_params)
                rd->ops.apply_params(rd->ops.context, &rd->desired, &rd->applied);
            rd->applied = rd->desired;
        }
        rd->applied_tools_key = rd->tools_key;
        rd->dirty = 0;
        return;
    }
    if (rd->dirty) {
        if (rd->ops.apply_params)
            rd->ops.apply_params(rd->ops.context, &rd->desired, &rd->applied);
        rd->applied = rd->desired;
        rd->applied_tools_key = rd->tools_key;
        rd->dirty = 0;
    }
}

static void apply_fallback(struct FM_RawDevelop *rd, uint8_t reason)
{
    struct FM_RawDevelopParams fallback = rd->desired;
    if (rd->ops.fallback_params) rd->ops.fallback_params(rd->ops.context, &fallback);
    else fallback.film = 0;
    rd->desired = fallback;
    rd->applied = fallback;
    rd->dirty = 0;
    rd->params_fallback = 1;
    rd->fallback_reason = reason;
    rd->preview_valid = 0;
}

/* Put the desired values in and wait until they can develop; 0 while waiting. */
static int values_ready(struct FM_RawDevelop *rd, uint32_t now_ms)
{
    const int first = !rd->waiting_ready;
    if (first) apply_pending_params(rd);
    const int ready = rd->ops.ready_to_develop
        ? rd->ops.ready_to_develop(rd->ops.context, &rd->applied) : 1;
    if (ready == 0) {
        if (first) {
            rd->waiting_ready = 1;
            rd->wait_at_ms = now_ms;
            return 0;
        }
        if ((uint32_t)(now_ms - rd->wait_at_ms) < PARAMS_READY_TIMEOUT_MS) return 0;
        apply_fallback(rd, 2);
    } else if (ready < 0) {
        apply_fallback(rd, 1);
    }
    rd->waiting_ready = 0;
    rd->want_preview = 0;
    rd->preview_draft = rd->ops.set_draft && !rd->want_create;
    /* values_ready runs again while a direct development waits to start: want_full stays until the
     * development is done. */
    rd->preview_full = rd->preview_draft && rd->want_full;
    if (rd->ops.set_draft) rd->ops.set_draft(rd->ops.context, rd->preview_full ? 2 : rd->preview_draft);
    return 1;
}

static int start_direct(struct FM_RawDevelop *rd)
{
    const enum FM_RawDevelopDirect at = rd->ops.develop_direct(rd->ops.context);
    rd->leaving = at == FM_RAWDEV_DIRECT_LEAVING;
    rd->direct = at == FM_RAWDEV_DIRECT_STARTED;
    return rd->direct;
}

/* From the preview screen, without keys. 0: go by BACK and Q. */
static int step_direct(struct FM_RawDevelop *rd, uint32_t now_ms)
{
    if (!rd->ops.develop_direct || !rd->ops.develop_done || rd->back_pending ||
        rd->held_key != FM_RAWDEV_KEY_NONE) return 0;
    if (!rd->leaving && FM_RawDevelop_pictureHeld(rd)) {    /* the edit went back meanwhile */
        rd->waiting_ready = 0;
        set_phase(rd, FM_RAWDEV_PREVIEW_READY, now_ms);
        return 1;
    }
    if (!values_ready(rd, now_ms)) {
        rd->phase_at_ms = now_ms;       /* the values have their own time limit */
        return 1;
    }
    if (start_direct(rd)) set_phase(rd, FM_RAWDEV_DEVELOPING, now_ms);
    else if ((uint32_t)(now_ms - rd->phase_at_ms) >= BACK_TIMEOUT_MS)
        fail_with(rd, FAIL_BACK_TIMEOUT, now_ms);
    return 1;
}

/* Stock develops: on its own screen, or behind the preview screen. */
static int developing(struct FM_RawDevelop *rd, enum FM_RawDevelopScreen screen)
{
    if (rd->leaving) start_direct(rd);      /* closing in between: stock goes back only from a preview */
    else if (rd->direct && rd->ops.develop_done(rd->ops.context)) rd->direct = 0;
    return rd->leaving || rd->direct || screen == FM_RAWDEV_SCREEN_PROCESSING;
}

void FM_RawDevelop_step(struct FM_RawDevelop *rd, enum FM_RawDevelopScreen screen, uint32_t now_ms)
{
    pump_key_release(rd, now_ms);
    if (rd->back_pending && screen != rd->back_screen) rd->back_pending = 0;

    switch (rd->phase) {
    case FM_RAWDEV_IDLE:
    case FM_RAWDEV_FAILED:
        return;

    case FM_RAWDEV_OPENING:
        if (screen == FM_RAWDEV_SCREEN_RAW_LIST) {
            if (rd->resume) {
                /* Stock reopened the frame with its own idea of the settings. */
                rd->resume = 0;
                if (rd->ops.read_params) rd->ops.read_params(rd->ops.context, &rd->applied);
                rd->dirty = develop_dirty(rd) ? 1u : 0u;
                rd->preview_valid = 0;
                set_phase(rd, FM_RAWDEV_READY, now_ms);
                return;
            }
            if (rd->ops.read_params) rd->ops.read_params(rd->ops.context, &rd->as_shot);
            rd->desired = rd->as_shot;
            rd->applied = rd->as_shot;
            rd->dirty = 0;
            rd->preview_valid = 0;
            set_phase(rd, FM_RAWDEV_READY, now_ms);
            return;
        }
        if ((uint32_t)(now_ms - rd->phase_at_ms) >= OPEN_TIMEOUT_MS)
            fail_with(rd, FAIL_OPEN_TIMEOUT, now_ms);
        return;

    case FM_RAWDEV_READY:
    case FM_RAWDEV_CREATED:
        if (screen == FM_RAWDEV_SCREEN_RAW_LIST) {
            if ((rd->want_preview && !FM_RawDevelop_pictureHeld(rd)) || rd->want_create) {
                set_phase(rd, FM_RAWDEV_PREVIEW_SUBMIT, now_ms);
            } else if (rd->want_revert) {
                apply_pending_params(rd);
            }
        } else if (screen == FM_RAWDEV_SCREEN_PREVIEW) {
            if (rd->want_preview && !FM_RawDevelop_pictureHeld(rd)) {
                set_phase(rd, FM_RAWDEV_PREVIEW_BACK, now_ms);
            } else if (rd->want_create && !rd->dirty && rd->preview_valid) {
                create_or_redevelop(rd, now_ms);
            }
        }
        return;

    case FM_RAWDEV_PREVIEW_BACK:
        if (screen == FM_RAWDEV_SCREEN_PREVIEW && step_direct(rd, now_ms)) return;
        if (screen == FM_RAWDEV_SCREEN_RAW_LIST) {
            set_phase(rd, FM_RAWDEV_PREVIEW_SUBMIT, now_ms);
            return;
        }
        if ((uint32_t)(now_ms - rd->phase_at_ms) >= BACK_TIMEOUT_MS) {
            fail_with(rd, FAIL_BACK_TIMEOUT, now_ms);
            return;
        }
        if (screen == FM_RAWDEV_SCREEN_PREVIEW)
            send_back(rd, screen, now_ms);
        return;

    case FM_RAWDEV_PREVIEW_SUBMIT:
        if (screen == FM_RAWDEV_SCREEN_PROCESSING || screen == FM_RAWDEV_SCREEN_PREVIEW) {
            set_phase(rd, FM_RAWDEV_DEVELOPING, now_ms);
            return;
        }
        if (screen != FM_RAWDEV_SCREEN_RAW_LIST) {
            if ((uint32_t)(now_ms - rd->phase_at_ms) >= BACK_TIMEOUT_MS)
                fail_with(rd, FAIL_BACK_TIMEOUT, now_ms);
            return;
        }
        if (!key_ready(rd, now_ms)) return;
        if (FM_RawDevelop_pictureHeld(rd)) {    /* the edit went back before Q */
            rd->waiting_ready = 0;
            set_phase(rd, FM_RAWDEV_READY, now_ms);
            return;
        }
        if (!values_ready(rd, now_ms)) return;
        if (send_key(rd, FM_RAWDEV_KEY_Q, now_ms))
            set_phase(rd, FM_RAWDEV_DEVELOPING, now_ms);
        return;

    case FM_RAWDEV_DEVELOPING:
        if (!developing(rd, screen) && screen == FM_RAWDEV_SCREEN_PREVIEW) {
            ++rd->preview_count;
            rd->want_full = 0;
            rd->preview_valid = rd->dirty ? 0u : 1u;
            if ((rd->dirty || rd->want_preview) && !FM_RawDevelop_pictureHeld(rd)) {
                /* Rapid edits arrived while developing: coalesce into one re-run. */
                set_phase(rd, FM_RAWDEV_PREVIEW_BACK, now_ms);
            } else if (rd->want_create) {
                create_or_redevelop(rd, now_ms);
            } else {
                set_phase(rd, FM_RAWDEV_PREVIEW_READY, now_ms);
            }
            return;
        }
        if ((uint32_t)(now_ms - rd->phase_at_ms) >= DEVELOP_TIMEOUT_MS)
            fail_with(rd, FAIL_DEVELOP_TIMEOUT, now_ms);
        return;

    case FM_RAWDEV_PREVIEW_READY:
        if (((rd->dirty || rd->want_preview) && !FM_RawDevelop_pictureHeld(rd)) || rd->want_revert) {
            set_phase(rd, FM_RAWDEV_PREVIEW_BACK, now_ms);
            return;
        }
        if (rd->want_create) {
            create_or_redevelop(rd, now_ms);
            return;
        }
        return;

    case FM_RAWDEV_CREATING:
        /* Stock ends a store on its frame screen. Back on the list it stored
         * nothing (a full or protected card, a cancelled message). */
        if (screen == FM_RAWDEV_SCREEN_FRAME) {
            rd->want_create = 0;
            rd->preview_valid = 0;
            rd->created_any = 1;
            ++rd->create_count;
            if (rd->close_pending) begin_close(rd, now_ms);
            else set_phase(rd, FM_RAWDEV_CREATED, now_ms);
            return;
        }
        if (screen == FM_RAWDEV_SCREEN_RAW_LIST) {
            if (!rd->list_seen) {
                rd->list_seen = 1;
                rd->list_at_ms = now_ms;
            } else if ((uint32_t)(now_ms - rd->list_at_ms) >= STORE_SETTLE_MS) {
                rd->want_create = 0;
                rd->preview_valid = 0;
                rd->create_refused = 1;
                if (rd->close_pending) begin_close(rd, now_ms);
                else set_phase(rd, FM_RAWDEV_READY, now_ms);
                return;
            }
        } else {
            rd->list_seen = 0;
        }
        if ((uint32_t)(now_ms - rd->phase_at_ms) >= CREATE_TIMEOUT_MS) {
            fail_with(rd, FAIL_CREATE_TIMEOUT, now_ms);
            return;
        }
        /* One OK only: stock may keep the preview up while it stores. */
        if (screen == FM_RAWDEV_SCREEN_PREVIEW && !rd->ok_sent &&
            takes_keys(rd, screen) && send_key(rd, FM_RAWDEV_KEY_OK, now_ms))
            rd->ok_sent = 1;
        return;

    case FM_RAWDEV_CLOSING:
        if (screen == FM_RAWDEV_SCREEN_FRAME) {
            if (rd->held_key == FM_RAWDEV_KEY_NONE)
                set_phase(rd, FM_RAWDEV_IDLE, now_ms);
            return;
        }
        /* A develop cannot be left early: the close's own time starts after it. */
        if (developing(rd, screen) &&
            (uint32_t)(now_ms - rd->close_at_ms) < DEVELOP_TIMEOUT_MS) {
            rd->phase_at_ms = now_ms;
            return;
        }
        if ((uint32_t)(now_ms - rd->phase_at_ms) >= CLOSE_TIMEOUT_MS) {
            fail_with(rd, FAIL_CLOSE_TIMEOUT, now_ms);
            return;
        }
        if (screen == FM_RAWDEV_SCREEN_PREVIEW || screen == FM_RAWDEV_SCREEN_RAW_LIST ||
            screen == FM_RAWDEV_SCREEN_MENU)
            send_back(rd, screen, now_ms);
        return;
    }
}

int FM_RawDevelop_isBusy(const struct FM_RawDevelop *rd)
{
    switch (rd->phase) {
    case FM_RAWDEV_OPENING:
    case FM_RAWDEV_PREVIEW_BACK:
    case FM_RAWDEV_PREVIEW_SUBMIT:
    case FM_RAWDEV_DEVELOPING:
    case FM_RAWDEV_CREATING:
    case FM_RAWDEV_CLOSING:
        return 1;
    default:
        return 0;
    }
}

int FM_RawDevelop_isDirty(const struct FM_RawDevelop *rd)
{
    return rd->dirty != 0;
}

int FM_RawDevelop_isResting(const struct FM_RawDevelop *rd)
{
    if (rd->phase != FM_RAWDEV_READY && rd->phase != FM_RAWDEV_PREVIEW_READY && rd->phase != FM_RAWDEV_CREATED)
        return 0;
    if (rd->want_create || rd->want_revert || rd->held_key != FM_RAWDEV_KEY_NONE) return 0;
    const int develops = rd->want_preview || (rd->phase == FM_RAWDEV_PREVIEW_READY && rd->dirty);
    return !develops || FM_RawDevelop_pictureHeld(rd);
}

int FM_RawDevelop_previewMatches(const struct FM_RawDevelop *rd)
{
    return rd->phase == FM_RAWDEV_PREVIEW_READY && rd->preview_valid && !rd->dirty;
}
