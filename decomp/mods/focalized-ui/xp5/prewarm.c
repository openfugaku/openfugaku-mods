/* The menu made ready before its first opening (xp5_prewarm.h): the steps,
 * one per display update of stock's, each on stock's UI task.
 * Emulator only so far: nothing here has run on a camera. */
#include "xp5_prewarm.h"

#include "fm_stock_diagnostics.h"
#include "fm_tasks.h"
#include "menu_tabs.h"
#include "xp5_glyphs.h"
#include "fm_menu.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "focal_runtime_pictures.h"
#include "focal_runtime_pictures_gpu.h"
#include "session.h"
#include "xp5_renderer.h"
#include "xp5_style.h"

struct Focalized_Xp5PrewarmState Focalized_xp5PrewarmState;

enum Focalized_Xp5PrewarmStep Focalized_xp5PrewarmDecide(const struct Focalized_Xp5PrewarmState *state,
                                                         const struct Focalized_Xp5PrewarmInputs *inputs)
{
    if (state->stage == FOCALIZED_XP5_PREWARM_DONE || state->stage == FOCALIZED_XP5_PREWARM_OFF)
        return FOCALIZED_XP5_PREWARM_NONE;
    /* The menu was opened: its opening does what is left. */
    if (!inputs->closed)
        return FOCALIZED_XP5_PREWARM_FINISH;
    if (!inputs->settings_known)
        return FOCALIZED_XP5_PREWARM_NONE;
    /* MENU/OK is stock's: nothing of the app is wanted. */
    if (!inputs->fujimod)
        return FOCALIZED_XP5_PREWARM_LEAVE;
    /* Never beside the user: a key, or stock on another screen than the
     * one found at rest (a half press, playback, a menu of its own). */
    if ((state->keyed && inputs->time_ms - state->key_ms < FOCALIZED_XP5_PREWARM_QUIET_MS) || !inputs->still)
        return FOCALIZED_XP5_PREWARM_NONE;
    if (state->stage == FOCALIZED_XP5_PREWARM_WAITING)
        return FOCALIZED_XP5_PREWARM_MOUNT;
    /* Retired since (stock went elsewhere and came back): nothing is left
     * to add to. */
    if (!inputs->mounted)
        return FOCALIZED_XP5_PREWARM_FINISH;
    if (inputs->unit_wanted && !inputs->unit_kept && !state->unit_done)
        return FOCALIZED_XP5_PREWARM_UNIT;
    /* Glyphs came since the last layout: the next round is asked by
     * laying out with them. */
    if (inputs->glyph_serves != state->seen_serves)
        return state->rounds < FOCALIZED_XP5_PREWARM_ROUNDS ? FOCALIZED_XP5_PREWARM_LAYOUT
                                                            : FOCALIZED_XP5_PREWARM_FINISH;
    /* Nothing is asked of stock's font: the page is built with all it gets. */
    if (!inputs->glyphs_pending)
        return FOCALIZED_XP5_PREWARM_FINISH;
    /* Glyphs are asked for and stock has not drawn them yet. */
    return FOCALIZED_XP5_PREWARM_NONE;
}

void Focalized_xp5PrewarmTook(struct Focalized_Xp5PrewarmState *state,
                              const struct Focalized_Xp5PrewarmInputs *inputs,
                              enum Focalized_Xp5PrewarmStep step, int ok)
{
    ++state->steps[step];
    switch (step) {
    case FOCALIZED_XP5_PREWARM_MOUNT:
        if (ok > 0) {
            state->stage = FOCALIZED_XP5_PREWARM_MOUNTED;
            state->seen_serves = inputs->glyph_serves;
            state->seen_layouts = inputs->layouts;
        } else if (ok < 0) {
            state->stage = FOCALIZED_XP5_PREWARM_OFF;
        }
        break;
    case FOCALIZED_XP5_PREWARM_UNIT:
        /* Stock not free for the composition: again at a later update. */
        if (ok || ++state->unit_tries >= FOCALIZED_XP5_PREWARM_UNIT_TRIES)
            state->unit_done = 1;
        break;
    case FOCALIZED_XP5_PREWARM_LAYOUT:
        state->seen_serves = inputs->glyph_serves;
        state->seen_layouts = inputs->layouts;
        ++state->rounds;
        break;
    case FOCALIZED_XP5_PREWARM_FINISH:
        state->stage = FOCALIZED_XP5_PREWARM_DONE;
        state->finished_ms = inputs->time_ms;
        state->superseded += inputs->closed ? 0u : 1u;
        break;
    case FOCALIZED_XP5_PREWARM_LEAVE:
        state->stage = FOCALIZED_XP5_PREWARM_OFF;
        break;
    case FOCALIZED_XP5_PREWARM_NONE:
        break;
    }
}

/* ---- The camera's side --------------------------------------------------- */

static void gather(struct Focalized_Xp5PrewarmInputs *inputs)
{
    const struct Focalized_Xp5PrewarmState *state = &Focalized_xp5PrewarmState;
    const struct Focal_RuntimePicturesState *pictures = &Focal_RuntimePictures_state;
    struct FM_StockDiagnosticsUi ui = {0, 0};
    inputs->time_ms = FM_FocalHost_timestampMs();
    inputs->settings_known = Focalized_xp5StyleKnown() && Focalized_xp5RendererKnown();
    inputs->fujimod = Focalized_xp5StyleFujimod() != 0;
    inputs->closed = Focalized_SessionState() == FOCALIZED_SESSION_CLOSED;
    /* Before the first step its full read of stock decides (pass). */
    inputs->still = state->stage == FOCALIZED_XP5_PREWARM_WAITING ||
        (FM_StockDiagnostics_ui(&ui) && ui.screen == state->screen);
    inputs->mounted = FM_FocalHost_warmAtStart() != 0;
    inputs->unit_wanted = Focalized_xp5RendererState.graphics_unit != 0;
    inputs->unit_kept = Focal_RuntimePicturesGpu_kept() != 0;
    inputs->glyph_serves = pictures->source_changed;
    inputs->layouts = pictures->layouts;
    inputs->glyphs_pending = Focal_RuntimePictures_glyphsPending() != 0;
}

static void pass(void *unused)
{
    struct Focalized_Xp5PrewarmState *state = &Focalized_xp5PrewarmState;
    struct Focalized_Xp5PrewarmInputs inputs;
    enum Focalized_Xp5PrewarmStep step;
    uint32_t took;
    int ok = 1;
    (void)unused;
    state->posted = 0;
    ++state->passes;
    gather(&inputs);
    step = Focalized_xp5PrewarmDecide(state, &inputs);
    switch (step) {
    case FOCALIZED_XP5_PREWARM_MOUNT: {
        /* Stock's shooting display at rest, asked once (three of stock's
         * settings reads): nothing is mounted beside a half press, a
         * picture being taken or a screen of stock's own. */
        unsigned int screen = 0;
        if (FM_FocalHost_failed() || FM_FocalHost_tearingDown() || !FM_FocalHost_contextUsable() ||
            !Focalized_xp5RestRead(&screen)) {
            ++state->not_at_rest;
            return;
        }
        state->screen = screen;
        state->mount_result = FM_FocalHost_warmAtStart() ? 0 : FM_FocalHost_mountWarm();
        ok = state->mount_result < 0 ? -1 : !state->mount_result;
        break;
    }
    case FOCALIZED_XP5_PREWARM_UNIT:
        state->unit_result = Focal_RuntimePicturesGpu_warm();
        ok = state->unit_result != 0;
        break;
    case FOCALIZED_XP5_PREWARM_LAYOUT:
        /* The runtime lays a hidden app out at its mount only: the mount
         * again, at the same start, is the layout with the glyphs that
         * came (what every later opening does at its key). */
        (void)FM_FocalHost_mountWarm();
        break;
    default:
        break;
    }
    took = FM_FocalHost_timestampMs() - inputs.time_ms;
    if (took > state->step_ms_max[step]) state->step_ms_max[step] = took;
    /* The counts after the step: the mount's own layout is not a round. */
    gather(&inputs);
    Focalized_xp5PrewarmTook(state, &inputs, step, ok);
}

/* ---- The other tabs' glyphs, ahead (xp5_prewarm.h) ----------------------- */

struct Focalized_Xp5AheadState Focalized_xp5AheadState;

int Focalized_xp5AheadPlaceOf(unsigned int index, unsigned int tabs, unsigned int *tab, unsigned int *screen)
{
    /* The other tabs' first screens come first: they are what a walk along
     * the rail shows. */
    if (!tabs) return 0;
    if (index < tabs - 1u) {
        *tab = index + 1u;
        *screen = 0;
        return 1;
    }
    index -= tabs - 1u;
    if (index >= tabs * (FOCALIZED_XP5_AHEAD_SCREENS - 1u)) return 0;
    *tab = index / (FOCALIZED_XP5_AHEAD_SCREENS - 1u);
    *screen = 1u + index % (FOCALIZED_XP5_AHEAD_SCREENS - 1u);
    return 1;
}

int Focalized_xp5AheadPlaceNodes(unsigned int index, uint32_t *page, uint32_t *row)
{
    const FM_MenuId root = FM_Menu_getRootId();
    unsigned int tab = 0, screen = 0, at;
    FM_MenuId id;
    if (root == FM_MENU_NONE) return 0;
    if (!Focalized_xp5AheadState.tabs) {
        unsigned int tabs = 0;
        while (tabs < 16u && FM_Menu_getChildId(root, (int)tabs) != FM_MENU_NONE) ++tabs;
        Focalized_xp5AheadState.tabs = tabs;
    }
    if (!Focalized_xp5AheadPlaceOf(index, Focalized_xp5AheadState.tabs, &tab, &screen))
        return 0;
    *page = FM_Menu_getChildId(root, (int)tab);
    *row = FM_MENU_NONE;
    if (*page == FM_MENU_NONE) return 0;
    if (!screen) return 1;
    for (at = 0; at < 64u && (id = FM_Menu_getChildId(*page, (int)at)) != FM_MENU_NONE; ++at) {
        unsigned int on = 0;
        if (Focalized_rowScreen(*page, id, &on) && on == screen) {
            *row = id;
            return 1;
        }
    }
    return 0;
}

unsigned int Focalized_xp5AheadAim(void)
{
    return Focalized_xp5AheadState.aim;
}

enum Focalized_Xp5AheadStep Focalized_xp5AheadDecide(const struct Focalized_Xp5AheadState *state,
                                                     const struct Focalized_Xp5AheadInputs *inputs,
                                                     uint32_t key_ms, uint32_t keyed)
{
    if (state->finished || !inputs->ready || !inputs->fujimod || !inputs->closed)
        return FOCALIZED_XP5_AHEAD_NONE;
    /* Never beside the user, as the steps before the first opening. */
    if (keyed && inputs->time_ms - key_ms < FOCALIZED_XP5_PREWARM_QUIET_MS)
        return FOCALIZED_XP5_AHEAD_NONE;
    if (state->rested && !inputs->still)
        return FOCALIZED_XP5_AHEAD_NONE;
    /* Every place is made, or the cache is as full as it may get. */
    if (!inputs->places || state->place >= inputs->places ||
        (!state->aim && inputs->glyphs >= FOCALIZED_XP5_AHEAD_GLYPHS))
        return FOCALIZED_XP5_AHEAD_RESTORE;
    if (!state->aim)
        return FOCALIZED_XP5_AHEAD_PLACE;
    if (inputs->glyph_serves != state->seen_serves)
        return state->rounds < FOCALIZED_XP5_AHEAD_ROUNDS ? FOCALIZED_XP5_AHEAD_LAYOUT
                                                          : FOCALIZED_XP5_AHEAD_ADVANCE;
    if (!inputs->glyphs_pending)
        return FOCALIZED_XP5_AHEAD_ADVANCE;
    return FOCALIZED_XP5_AHEAD_NONE;
}

void Focalized_xp5AheadTook(struct Focalized_Xp5AheadState *state, const struct Focalized_Xp5AheadInputs *inputs,
                            enum Focalized_Xp5AheadStep step, int ok)
{
    ++state->steps[step];
    switch (step) {
    case FOCALIZED_XP5_AHEAD_PLACE:
        state->rounds = 0;
        state->seen_serves = inputs->glyph_serves;
        if (ok > 0) {
            state->displaced = 1;
        } else {
            /* No such place (a tab with fewer screens), or no mount: the next. */
            state->aim = 0;
            ++state->place;
            ++state->skipped;
        }
        break;
    case FOCALIZED_XP5_AHEAD_LAYOUT:
        state->seen_serves = inputs->glyph_serves;
        ++state->rounds;
        break;
    case FOCALIZED_XP5_AHEAD_ADVANCE:
        state->aim = 0;
        ++state->place;
        break;
    case FOCALIZED_XP5_AHEAD_RESTORE:
        state->aim = 0;
        state->displaced = 0;
        state->finished = 1;
        state->finished_ms = inputs->time_ms;
        state->stopped_full = state->place < inputs->places;
        state->glyphs_after = inputs->glyphs;
        break;
    default:
        break;
    }
}

void Focalized_xp5AheadOpening(void)
{
    const struct Focalized_Xp5AheadState *state = &Focalized_xp5AheadState;
    if (state->displaced && !state->finished && !FM_FocalHost_warmAtStart())
        Focal_RuntimePictures_glyphsForget();
}

static void ahead_gather(struct Focalized_Xp5AheadInputs *inputs)
{
    const struct Focalized_Xp5AheadState *state = &Focalized_xp5AheadState;
    const struct Focal_RuntimePicturesState *pictures = &Focal_RuntimePictures_state;
    struct FM_StockDiagnosticsUi ui = {0, 0};
    inputs->time_ms = FM_FocalHost_timestampMs();
    inputs->ready = Focalized_xp5PrewarmState.stage == FOCALIZED_XP5_PREWARM_DONE && Focalized_xp5StockGlyphs();
    inputs->fujimod = Focalized_xp5StyleFujimod() != 0;
    inputs->closed = Focalized_SessionState() == FOCALIZED_SESSION_CLOSED;
    inputs->still = FM_StockDiagnostics_ui(&ui) && ui.screen == state->screen;
    inputs->glyph_serves = pictures->source_changed;
    inputs->glyphs_pending = Focal_RuntimePictures_glyphsPending() != 0;
    inputs->glyphs = Focalized_xp5GlyphsCached();
    inputs->places = Focalized_xp5AheadState.tabs ? Focalized_xp5AheadState.tabs - 1u +
        Focalized_xp5AheadState.tabs * (FOCALIZED_XP5_AHEAD_SCREENS - 1u) : 1u;
}

static void ahead_pass(void *unused)
{
    struct Focalized_Xp5AheadState *state = &Focalized_xp5AheadState;
    const struct Focalized_Xp5PrewarmState *warm = &Focalized_xp5PrewarmState;
    struct Focalized_Xp5AheadInputs inputs;
    enum Focalized_Xp5AheadStep step;
    uint32_t took;
    int ok = 1, turns = 0;
    (void)unused;
    state->posted = 0;
    ++state->passes;
    if (!Focalized_xp5AheadState.tabs) {
        /* The tabs are counted with the first question. */
        (void)Focalized_xp5AheadPlaceNodes(0, &(uint32_t){0}, &(uint32_t){0});
        if (!Focalized_xp5AheadState.tabs) return;
    }
    /* A place that asks for nothing more gives way to the next in the same
     * turn, and a place that is not there (a tab with fewer screens) is
     * passed over: only mounts take time. */
    for (;;) {
        uint32_t page, row;
        ahead_gather(&inputs);
        step = Focalized_xp5AheadDecide(state, &inputs, warm->key_ms, warm->keyed);
        if (step == FOCALIZED_XP5_AHEAD_ADVANCE && turns++ < 8)
            Focalized_xp5AheadTook(state, &inputs, step, 1);
        else if (step == FOCALIZED_XP5_AHEAD_PLACE && !Focalized_xp5AheadPlaceNodes(state->place, &page, &row) &&
                 turns++ < 8)
            Focalized_xp5AheadTook(state, &inputs, step, 0);
        else
            break;
    }
    if (step == FOCALIZED_XP5_AHEAD_NONE || step == FOCALIZED_XP5_AHEAD_ADVANCE) return;
    if (step == FOCALIZED_XP5_AHEAD_PLACE && !Focalized_xp5AheadPlaceNodes(state->place, &(uint32_t){0}, &(uint32_t){0}))
        return;
    if (FM_FocalHost_failed() || FM_FocalHost_tearingDown() || !FM_FocalHost_contextUsable()) return;
    if (!state->rested) {
        /* Stock's shooting display at rest, asked once after each key
         * (three of stock's settings reads); not at rest, the quiet time
         * runs again before the next question. */
        unsigned int screen = 0;
        if (!Focalized_xp5RestRead(&screen)) {
            ++state->not_at_rest;
            Focalized_xp5PrewarmState.key_ms = inputs.time_ms;
            Focalized_xp5PrewarmState.keyed = 1;
            return;
        }
        state->screen = screen;
        state->rested = 1;
    }
    switch (step) {
    case FOCALIZED_XP5_AHEAD_PLACE:
        if (!state->glyphs_before) state->glyphs_before = inputs.glyphs;
        state->aim = state->place + 1u;
        ok = FM_FocalHost_mountWarm() == 0;
        break;
    case FOCALIZED_XP5_AHEAD_LAYOUT:
        ok = FM_FocalHost_mountWarm() == 0;
        break;
    case FOCALIZED_XP5_AHEAD_RESTORE:
        state->aim = 0;
        if (state->displaced) (void)FM_FocalHost_mountWarm();
        break;
    default:
        break;
    }
    took = FM_FocalHost_timestampMs() - inputs.time_ms;
    if (took > state->step_ms_max) state->step_ms_max = took;
    ahead_gather(&inputs);
    Focalized_xp5AheadTook(state, &inputs, step, ok);
}

static void ahead_update(void)
{
    struct Focalized_Xp5AheadState *state = &Focalized_xp5AheadState;
    const struct Focalized_Xp5PrewarmState *warm = &Focalized_xp5PrewarmState;
    struct Focalized_Xp5AheadInputs inputs;
    if (state->finished || state->posted) return;
    ahead_gather(&inputs);
    if (Focalized_xp5AheadDecide(state, &inputs, warm->key_ms, warm->keyed) == FOCALIZED_XP5_AHEAD_NONE)
        return;
    state->posted = 1;
    ++state->posts;
    if (!FM_Tasks_onUi(ahead_pass, 0)) {
        state->posted = 0;
        --state->posts;
    }
}

void Focalized_xp5PrewarmUpdate(void)
{
    struct Focalized_Xp5PrewarmState *state = &Focalized_xp5PrewarmState;
    struct Focalized_Xp5PrewarmInputs inputs;
    if (state->stage == FOCALIZED_XP5_PREWARM_DONE) ahead_update();
    if (state->stage == FOCALIZED_XP5_PREWARM_DONE || state->stage == FOCALIZED_XP5_PREWARM_OFF)
        return;
    ++state->updates;
    if (state->posted)
        return;
    gather(&inputs);
    /* The quiet time starts when the settings are known: the camera has
     * just started, and whoever switched it on may be about to use it. */
    if (inputs.settings_known && !state->keyed) {
        state->key_ms = inputs.time_ms;
        state->keyed = 1;
    }
    if (Focalized_xp5PrewarmDecide(state, &inputs) == FOCALIZED_XP5_PREWARM_NONE) {
        state->put_off += inputs.settings_known ? 1u : 0u;
        return;
    }
    /* The step itself runs on stock's UI task, between two of its messages.
     * That task may run the pass before the post returns here. */
    state->posted = 1;
    ++state->posts;
    if (!FM_Tasks_onUi(pass, 0)) {
        state->posted = 0;
        --state->posts;
        ++state->post_refused;
    }
}

void Focalized_xp5PrewarmKey(void)
{
    struct Focalized_Xp5PrewarmState *state = &Focalized_xp5PrewarmState;
    state->key_ms = FM_FocalHost_timestampMs();
    state->keyed = 1;
    /* A place made ahead ends here: the session's start is the real one
     * for whatever this key opens. Two stores. */
    if (Focalized_xp5AheadState.aim) {
        Focalized_xp5AheadState.aim = 0;
        ++Focalized_xp5AheadState.keys;
    }
    Focalized_xp5AheadState.rested = 0;
}
