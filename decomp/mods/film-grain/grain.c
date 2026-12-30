/* FILM GRAIN for X70 1.10: a GRAIN EFFECT row after FILM SIMULATION in the
 * SHOOTING MENU, reading OFF or ON and opening STRENGTH (OFF / WEAK / STRONG),
 * SIZE (SMALL / LARGE), as on the X100VI.
 *
 * Grain is added to the developed plane of a still's primary JPEG encode,
 * once per shot, before image_warp streams it into the encoder. Continuous
 * drive grains every frame too: the capture task waits on each frame's
 * encode request, so the burst is slower. */
#include "fm_event.h"
#include "fm_action_declare.h"
#include "fm_still_effect_availability.h"
#include "fm_menu_declare.h"
#include "fm_features.h"
#include "x70mod.h"
#include "api.h"
#include "media/metadata.h"
#include "capture/frame/current_frame_processing_requests.h"
#include "x70_menu.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "x70_grain.h"
#include "fm_custom_setting.h"
#include "x70_still_passes.h"
#include "fm_look_order.h"
#include "fm_still_exr2.h"
#include "fm_film_still.h"
#include "../lib/settings/generated/grain.generated.h"
#include "x70_effect_arena.h"
#include "x70_makernote.h"
#include "native_state_target.h"
#include "fm_raw_conversion.h"
#include "ui/record/ui_input_settings.h"
#include "fm_jpeg_output.h"
#include "grain_exr2.h"
#include "grain_view.h"
#include "fm_log.h"
#include "grain_gate.h"

extern struct x70_menu_node ui_shooting_menu_node;
void metadata_submit_compression(struct metadata_request *request);
extern struct metadata_async_state metadata_request_state;

/* The developed plane of a full-size shot: the
 * prebuild's geometry and the largest source. */
#define PLANE_WIDTH 4896u
#define PLANE_HEIGHT 3264u
#define PLANE_PITCH 9888u
#define UNCACHED_ALIAS (1u << 30)

/* The status stamp is a research build option (mod.json "options"). */
#ifndef FILM_GRAIN_STATUS
#define FILM_GRAIN_STATUS 0
#endif
/* Timing research builds (mod.json "options") cycle grain shots through
 * timing_cycle and stamp each shot's entry on a seventh line. */
#ifndef FILM_GRAIN_TIMING
#define FILM_GRAIN_TIMING 0
#endif
#if FILM_GRAIN_TIMING && !FILM_GRAIN_STATUS
#error "FILM_GRAIN_TIMING stamps its entry: build it with FILM_GRAIN_STATUS=1"
#endif

/* Settings, as choice indices. grain_exr2.h maps them to engine values. */
X70_SHARED volatile int film_grain_graininess;     /* 0 OFF, 1 WEAK, 2 STRONG, 3 AUTO */
X70_SHARED volatile int film_grain_size;          /* 0 SMALL, 1 LARGE */
/* RAW CONVERSION's GRAIN EFFECT, set from the converted RAF's MakerNote when
 * the conversion opens (OFF without one). Stills are captured only in the
 * shooting mode (3); outside it only RAW conversions develop them, with these. */
X70_SHARED volatile int film_grain_raw_graininess, film_grain_raw_size;
#define SHOOTING_MODE 3
static int playback(void)
{
    return FUJIMOD_NATIVE_MODE() != SHOOTING_MODE;
}
static int effective_graininess(void)
{
    if (FM_FEATURE_HIDDEN())
        return 0;
    return playback() ? film_grain_raw_graininess : film_grain_graininess;
}
static int effective_size(void)
{
    if (FM_FEATURE_HIDDEN())
        return 0;
    return playback() ? film_grain_raw_size : film_grain_size;
}
/* The last still whose passes ran, as its development recorded it (lib/film-engine). */
X70_SHARED static FM_FilmStill still;
X70_SHARED static bool still_known;

/* A grain shot's primary JPEG reserves this many times stock's bytes (lib/encoder), so its first
 * attempt's quantization fits: SMALL grain about doubles a FINE JPEG (grain.md, "The X100VI's per-pixel
 * law"), burst frames too. Without an owned allocation, the grain shot's
 * acceptance bound rises by SIZE_PERCENT, clamped to the encoder capacity minus 1/50 of it; a retry after an
 * overflow aims at 95% of the bound, as stock aims at 95% of its own. */
#define OUTPUT_FACTOR 2u
#define SIZE_PERCENT 12u
#define CAPACITY_MARGIN_DIVISOR 50u

static void prebuild(void);
static char settings_buffer[128];

#if FILM_GRAIN_TIMING
/* Grain shot n takes entry (n - 1) % 4: the lib/grain variant and the first
 * encode attempt's quality value (0: stock). 95 is the value the X-E2S's
 * STRONG SMALL retry chose against the raised bound; starting there may save that retry. */
static const struct { unsigned char variant, quality; } timing_cycle[4] = {
    {X70_GRAIN_VARIANT_DEFAULT, 0},
    {X70_GRAIN_VARIANT_TINY_TABLE, 0},
    {X70_GRAIN_VARIANT_NO_PRELOAD, 0},
    {X70_GRAIN_VARIANT_DEFAULT, 95},
};
static unsigned int timing_shots, timing_entry, timing_quality;
#endif

static int grain_decode(const char *text, int length)
{
    settings_grain_t candidate;
    if (json_parse_settings_grain_with_len(text, length, &candidate))
        return -22;
    if (candidate.roughness < SETTINGS_GRAIN_ROUGHNESS_OFF || candidate.roughness > SETTINGS_GRAIN_ROUGHNESS_AUTO ||
        candidate.size < SETTINGS_GRAIN_SIZE_SMALL || candidate.size > SETTINGS_GRAIN_SIZE_LARGE)
        return -22;
    /* Each enum run starts at its first choice, so the offsets are the menu's choice indices. */
    film_grain_graininess = candidate.roughness - SETTINGS_GRAIN_ROUGHNESS_OFF;
    film_grain_size = candidate.size - SETTINGS_GRAIN_SIZE_SMALL;
    prebuild();
    return 1;
}
static int grain_encode(struct x70_json_writer *writer)
{
    settings_grain_t candidate;
    json_defaults_settings_grain(&candidate);
    static const settings_grain_roughness_t roughness[GRAININESS_COUNT] = {
        SETTINGS_GRAIN_ROUGHNESS_OFF, SETTINGS_GRAIN_ROUGHNESS_WEAK, SETTINGS_GRAIN_ROUGHNESS_STRONG,
        SETTINGS_GRAIN_ROUGHNESS_AUTO};
    static const settings_grain_size_t size[SIZE_COUNT] = {SETTINGS_GRAIN_SIZE_SMALL, SETTINGS_GRAIN_SIZE_LARGE};
    candidate.roughness = roughness[film_grain_graininess];
    candidate.size = size[film_grain_size];
    return json_emit_settings_grain(&candidate, 0, writer);
}
X70_SHARED struct x70_settings_file film_grain_settings =
    X70_SETTINGS_SECTION("grain", grain_decode, grain_encode, settings_buffer, sizeof settings_buffer, 0);

static const struct FM_ActionChoiceDeclaration graininess_choices[] = {
    {"OFF", 0}, {"WEAK", 1}, {"STRONG", 2}, {"AUTO", 3},
};
static const struct FM_ActionChoiceDeclaration size_choices[] = {
    {"SMALL", 0}, {"LARGE", 1},
};

/* GRAIN EFFECT reads OFF, AUTO, or ON for WEAK and STRONG, as stock on/off rows do. */
void FilmGrain_effectText(struct FM_Text *out)
{
    const char *text;
    unsigned int index = 0;
    if (film_grain_graininess == GRAININESS_AUTO)
        text = "AUTO";
    else
        text = film_grain_graininess > 0 && film_grain_graininess < GRAININESS_COUNT ? "ON" : "OFF";
    while (text[index] && index + 1 < sizeof out->utf8) {
        out->utf8[index] = text[index];
        ++index;
    }
    out->utf8[index] = 0;
    out->resource = 0;
}

/* STRENGTH, or ROUGHNESS on the bodies whose stock menu names it that
 * (FM_FILM_GRAIN_ROUGHNESS_LABEL, a selection option). */
#if FM_FILM_GRAIN_ROUGHNESS_LABEL
#define GRAININESS_LABEL "ROUGHNESS"
#else
#define GRAININESS_LABEL "STRENGTH"
#endif
extern const struct x70_menu_item film_grain_graininess_item, film_grain_size_item;
static void changed_graininess(uint32_t item, int value)
{
    (void)item;
    (void)value;
    (void)x70_menu_redraw_after_choice_close(&film_grain_graininess_item);
    prebuild();
}
static void changed_size(uint32_t item, int value)
{
    (void)item;
    (void)value;
    (void)x70_menu_redraw_after_choice_close(&film_grain_size_item);
    prebuild();
}
FM_STILL_EFFECT_ACTION_ENABLED(FilmGrain_stillEffectEnabled,
                              FM_StillEffectMode_RAW_ONLY |
                              FM_StillEffectMode_HEIF)
FM_STILL_EFFECT_MENU_STATUS(FilmGrain_stillEffectStatus,
                            FM_StillEffectMode_RAW_ONLY |
                            FM_StillEffectMode_HEIF)

FM_ACTION(film_grain_graininess, .label = GRAININESS_LABEL,
          .value = &film_grain_graininess, FM_CHOICES(graininess_choices),
          .enabled = FilmGrain_stillEffectEnabled,
          .changed = changed_graininess, .settings = &film_grain_settings);
FM_ACTION(film_grain_size, .label = "SIZE", .value = &film_grain_size,
          FM_CHOICES(size_choices), .enabled = FilmGrain_stillEffectEnabled,
          .changed = changed_size,
          .settings = &film_grain_settings);
FM_MENU(film_grain_effect, PAGE("GRAIN EFFECT", TEXT(FilmGrain_effectText),
                                STATUS(FilmGrain_stillEffectStatus)));
FM_MENU_ATTACH(film_grain_effect, AFTER(shooting_film_simulation));
FM_MENU(film_grain_graininess, VALUE(film_grain_graininess));
FM_MENU_ATTACH(film_grain_graininess, IN(film_grain_effect), ORDER(1));
FM_MENU(film_grain_size, VALUE(film_grain_size));
FM_MENU_ATTACH(film_grain_size, IN(film_grain_effect), ORDER(2));

/* GRAIN EFFECT as a custom setting (lib/custom-settings): roughness Off,
 * Weak and Strong are the menu's OFF, WEAK and STRONG; size Small and Large
 * are SMALL and LARGE. AUTO has no carried value. */
int film_grain_custom_current(int *values)
{
    int setting = film_grain_graininess, grain_size = film_grain_size;
    if (setting < 0 || setting >= GRAININESS_AUTO || grain_size < 0 || grain_size >= SIZE_COUNT)
        return 0;
    values[0] = setting;
    values[1] = grain_size;
    return 1;
}
/* Off is Off / Small (custom_canonical): a setting with grain off puts the
 * size back to SMALL, so a LARGE from the setting before does not carry over
 * into a later GRAIN EFFECT ON. */
void film_grain_custom_apply(const int *values, int persist)
{
    film_grain_graininess = values[0];
    film_grain_size = values[0] ? values[1] : 0;
    if (persist) {
        FM_NativeSettingsRequestSave(&film_grain_settings, 0);
        prebuild();
    } else FM_NativeSettingsPublish(&film_grain_settings);
}
/* Off has no size: every Off is Off / Small. */
static void custom_canonical(int *values)
{
    if (!values[0]) values[1] = 0;
}
/* The exact settings, AUTO included, for a preview to put back. */
unsigned int film_grain_custom_snapshot(void)
{
    return (unsigned int)film_grain_graininess | (unsigned int)film_grain_size << 8;
}
void film_grain_custom_restore(unsigned int snapshot)
{
    film_grain_graininess = (int)(snapshot & 0xff);
    film_grain_size = (int)(snapshot >> 8 & 0xff);
    FM_NativeSettingsPublish(&film_grain_settings);
}
static const char *const custom_roughness[] = {"OFF", "WEAK", "STRONG"};
static const char *const custom_sizes[] = {"SMALL", "LARGE"};
static const struct FM_CustomValue custom_values[] = {
    {"GRAIN EFFECT ROUGHNESS", "GRAIN EFFECT", custom_roughness, &film_grain_graininess_item,
     "film_grain_graininess"},
    {"GRAIN EFFECT SIZE", "GRAIN SIZE", custom_sizes, &film_grain_size_item, "film_grain_size"},
};
FM_CUSTOM_SETTING(grain_effect) = {
    .values = custom_values, .current = film_grain_custom_current, .apply = film_grain_custom_apply,
    .canonical = custom_canonical, .snapshot = film_grain_custom_snapshot, .restore = film_grain_custom_restore,
};

static void start(void) { x70_settings_start(&film_grain_settings, 300); }
FM_ON(FM_BootScreenOn, start);

/* lib/still-passes arms one run per primary compression start and calls
 * this pass (after the color passes) at the primary's begin. */
static const struct metadata_request *raise_request;
/* Last shot, for tests and the status stamp: what ran and how long. */
X70_SHARED unsigned int film_grain_last_skipped, film_grain_shots;   /* skipped: 3 the plane already has grain,
                                                                       4 core 1 stopped in a store job */

/* RAW+JPEG starts and begins the same primary request twice for one
 * developed plane: the RAF's 1920-pixel preview, then the
 * JPEG. lib/still-passes marks the plane after
 * all its passes and calls them again with repeat set for the second
 * encode, so a capture's plane is grained once; the RAF preview's source
 * contains the JPEG's, so the preview has the grain too. */
X70_SHARED unsigned int film_grain_last_zoom;     /* Q12 zoom of the last grained shot: 4096 at 28 mm */
/* The last still's encoded window, grained or not: cached address and pitch.
 * Walkthroughs read an OFF shot's plane there to predict its grain. */
X70_SHARED unsigned int film_grain_last_window[2];
X70_SHARED struct x70_grain_result film_grain_last;

/* The engine's settings, or 0 for no grain. ACROS's built-in grain comes
 * from the encoded plane's still development (lib/films), so a prebuild
 * after a shot builds for the last encoded frame's film and ISO. With LARGE
 * grain the SMALL pair stays white beside it, as on the X100VI (x70_grain_run.pair). */
/* x70_grain_run.soft of the last shot, for walkthroughs. */
X70_SHARED volatile unsigned int film_grain_soft;
/* x70_grain_run.strength and .pair of the last shot, 0 without grain, for walkthroughs. */
X70_SHARED volatile unsigned int film_grain_strength, film_grain_pair;
/* Stills whose development asked core 1 to build their pair's share (still_develops), for walkthroughs. */
X70_SHARED volatile unsigned int film_grain_wanted;

static void look_run(struct x70_grain_run *run, const struct FM_GrainExr2Look *look)
{
    run->plane = 0;
    run->pitch = PLANE_PITCH;
    run->width = PLANE_WIDTH;
    run->height = PLANE_HEIGHT;
    run->strength = look->strength;
    run->size = look->size;
    run->seed = 0;
    run->variant = X70_GRAIN_VARIANT_DEFAULT;
    run->zoom = 0;
    run->soft = look->soft;
    run->pair = look->pair;
}

/* The run for a still of ACROS (or not), ISO class and NOISE REDUCTION option. */
static int settings_run_for(struct x70_grain_run *run, unsigned int acros, unsigned int iso_class,
                            unsigned int noise_reduction)
{
    struct FM_GrainExr2Look look;
    if (!FM_GrainExr2_look(effective_graininess(), effective_size(), acros, iso_class, noise_reduction, &look))
        return 0;
    look_run(run, &look);
    return 1;
}

/* The last still pass's values, ISO 200 and NOISE REDUCTION 0 before the first. */
static void last_still(unsigned int *acros, unsigned int *iso_class, unsigned int *noise_reduction)
{
    *acros = still_known ? still.monochrome_detail : 0;
    *iso_class = still_known ? still.iso_class : 1;
    *noise_reduction = still_known ? still.noise_reduction : 2;
}

/* The still whose passes run: its values are the last ones published. */
static int settings_run(struct x70_grain_run *run)
{
    unsigned int acros, iso_class, noise_reduction;
    last_still(&acros, &iso_class, &noise_reduction);
    return settings_run_for(run, acros, iso_class, noise_reduction);
}

/* The next still, whose own values are not known yet (FM_GrainExr2_expected). */
static int expected_run(struct x70_grain_run *run)
{
    struct FM_GrainExr2Look look;
    unsigned int acros, iso_class, noise_reduction;
    last_still(&acros, &iso_class, &noise_reduction);
    if (!FM_GrainExr2_expected(effective_graininess(), effective_size(), acros, iso_class, noise_reduction, &look))
        return 0;
    look_run(run, &look);
    return 1;
}

/* A development starts, with that still's values: ACROS's share beside LARGE follows its ISO class
 * and NOISE REDUCTION, which the settings prebuild only knows from the last shot. Core 1 builds this still's share
 * during its development, so its GRAIN pass does not wait for a build on CPU0. It may run on another task than the
 * passes: it raises its flag, then backs off from a pass or a settings build; those back off from it, and a pass
 * waits for it (it never waits itself). */
static void still_develops(const struct FM_FilmStillNext *next)
{
    const FM_FilmStill *develops = next->still;
    struct x70_grain_run run;
    if (!develops || !settings_run_for(&run, develops->monochrome_detail, develops->iso_class,
                                       develops->noise_reduction))
        return;
    wanting = 1;
    __asm__ volatile("dmb" ::: "memory");
    if (!film_grain_applying && !film_grain_building && x70_grain_want(&run))
        ++film_grain_wanted;
    __asm__ volatile("dmb" ::: "memory");
    wanting = 0;
}
FM_ON(FM_FilmStillNext, still_develops);

/* Builds the store when a setting changes or loads, so a
 * shot only runs the pixel loop, and returns the store's memory when grain is off.
 * A last still without grain (AUTO below ISO 800) keeps the store of the menu's SIZE
 * ready for the next: an ISO change then costs only the table.
 * The build shares buffers with a shot's pass, which waits for it (grain_gate.h). */
static void build_expected(void)
{
    struct x70_grain_run run;
    if (expected_run(&run))
        (void)x70_grain_prebuild(&run);
    else
        x70_grain_release();
}
static void prebuild(void)
{
    FM_GrainGate_build(build_expected);
}

#if FILM_GRAIN_STATUS
/* Status stamp (research builds): six hex lines in the top left of the shot.
 *   0 grain elapsed counts      1 CPU0 cache counts     2 CPU0 loop counts
 *   3 plane address
 *   4 settings: GRAININESS | SIZE << 4 (menu indices) | engine strength (12 bits) << 8 |
 *     engine size << 20 | skipped << 24
 *   5 encode: attempt << 24 | option << 16 | quality value (history_20),
 *     rewritten before every attempt, so the JPEG shows its own attempt.
 *   6 (FILM_GRAIN_TIMING) entry 1..4 << 16 | first quality << 8 | variant,
 *     0 without grain.
 * Every armed primary is stamped, OFF included. */
static struct metadata_request *stamp_request;
#define STAMP_LINES (6 + FILM_GRAIN_TIMING)
static unsigned int stamp_plane, stamp_values[STAMP_LINES];
static void stamp(void)
{
    x70_grain_status_stamp(stamp_plane, PLANE_PITCH, stamp_values, STAMP_LINES);
}
/* Each attempt (begin's and every retry's metadata_submit_compression) has
 * chosen its quality value and uploaded its tables when it initializes
 * image_warp, which then reads the plane again. */
int film_grain_warp_initialize(void)
{
    struct metadata_request *request = metadata_request_state.request_28;
    if (request && request == stamp_request) {
        stamp_values[5] = request->index_08 << 24 | (request->option_18 & 0xff) << 16 |
                          ((unsigned int)request->history_20[request->index_08].value & 0xffff);
        stamp();
    }
    return image_warp_initialize();
}
FM_HOOK_CALL(metadata_submit_compression, image_warp_initialize, 1, film_grain_warp_initialize);
#endif

static void grain_applied(const struct x70_still_plane *plane)
{
    if (plane->capture_flags)
        *plane->capture_flags |= FM_STILL_CAPTURE_GRAIN;
    raise_request = plane->request;
}

static void encode_reached(const struct FM_StillEncodeReached *encode)
{
    if (encode->order == FM_LOOK_TEXTURE)
        raise_request = (struct metadata_request *)encode->request;
}
FM_ON(FM_StillEncodeReached, encode_reached);

typedef struct {
    const struct x70_still_plane *plane;
    struct x70_grain_run setup;
} GrainLook;

typedef struct {
    FM_StillRect saved;
    struct x70_grain_run setup;
    const struct x70_still_plane *plane;
    bool pinned;
} GrainShot;

extern unsigned int x70_grain_dcache_geometry(void);
static bool retiring;

static void unpin(void)
{
    __asm__ volatile("dmb" ::: "memory");
    film_grain_applying = 0;
    retiring = false;
}

#if FILM_GRAIN_STATUS
static void record_stamp(const struct x70_still_plane *plane, const struct x70_grain_run *setup, bool applied)
{
    if (!plane->request && plane->repeat)
        return;
    stamp_request = plane->request;
    stamp_plane = plane->address & ~UNCACHED_ALIAS;
    stamp_values[0] = applied ? film_grain_last.elapsed : 0;
    stamp_values[1] = applied ? film_grain_last.cache : 0;
    stamp_values[2] = applied ? film_grain_last.loop : 0;
    stamp_values[3] = plane->address;
    stamp_values[4] = ((unsigned int)effective_graininess() & 15) | ((unsigned int)effective_size() & 15) << 4 |
                      (setup ? setup->strength & 0xfff : 0) << 8 | (setup ? setup->size & 0xf : 0) << 20 |
                      (film_grain_last_skipped & 0xff) << 24;
    stamp_values[5] = 0;
#if FILM_GRAIN_TIMING
    stamp_values[6] = applied ? (unsigned int)timing_cycle[timing_entry].variant |
                                (unsigned int)timing_cycle[timing_entry].quality << 8 | (timing_entry + 1u) << 16
                              : 0;
#endif
    stamp();
}
#endif

static const void *latch(const FM_StillShot *shot)
{
    const struct x70_still_plane *plane = FM_StillExr2Plane(shot);
    static GrainLook look;
    still_known = FM_FilmStill_read(shot, &still);
    if (retiring && !FM_StillExr2RowsBusy())
        unpin();
    if (FM_FEATURE_HIDDEN())
        return NULL;
    bool enabled = settings_run(&look.setup);
    film_grain_soft = enabled && look.setup.soft;
    film_grain_strength = enabled ? look.setup.strength : 0u;
    film_grain_pair = enabled ? look.setup.pair : 0u;
    look.plane = plane;
    film_grain_last_window[0] = (plane->address & ~UNCACHED_ALIAS) + plane->window_y * plane->pitch + plane->window_x * 2;
    film_grain_last_window[1] = plane->pitch;
    film_grain_last_skipped = plane->repeat ? 3 : 0;
    if (plane->repeat && enabled)
        raise_request = plane->request;
#if FILM_GRAIN_STATUS
    if (!enabled || plane->repeat)
        record_stamp(plane, enabled ? &look.setup : NULL, false);
#endif
    return enabled && !plane->repeat ? &look : NULL;
}

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->settings != NULL;
}

static void sleep_tick(void)
{
    (void)dispatch_delay_ticks(1);
}

static bool prepare_shot(void *self, const FM_StillShot *shot, const FM_StillDescription *description,
                         void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)scratch_bytes;
    const GrainLook *look = shot->settings;
    GrainShot *run = state;
    run->plane = look->plane;
    run->setup = look->setup;
    run->saved = description->saved;
    run->pinned = true;
    FM_GrainGate_shot(sleep_tick);
    ++film_grain_shots;
    run->setup.plane = film_grain_last_window[0];
    run->setup.pitch = look->plane->pitch;
    run->setup.width = run->saved.width;
    run->setup.height = run->saved.height;
    if ((run->setup.plane | run->setup.pitch) & 3u || (run->setup.width & 1u) ||
        run->setup.pitch < run->setup.width * 2u)
        return false;
    run->setup.zoom = description->saved_scale_q12;
    run->setup.seed = (profile_read_counter() + 1u) * 2654435761u ^ film_grain_shots * 40503u;
    film_grain_last_zoom = run->setup.zoom;
#if FILM_GRAIN_TIMING
    timing_entry = timing_shots++ % 4u;
    run->setup.variant = timing_cycle[timing_entry].variant;
    timing_quality = timing_cycle[timing_entry].quality;
#endif
    unsigned int ticks;
    film_grain_last.start = x70_grain_timer_counts(&ticks);
    film_grain_last.cache = film_grain_last.loop = film_grain_last.elapsed = 0;
    film_grain_last.geometry = x70_grain_dcache_geometry();
    if (x70_grain_prebuild(&run->setup))
        return true;
    if (x70_grain_core1_stopped()) {
        /* A fault: the bug report's log shows it with the shot count. */
        if (film_grain_last_skipped != 4)
            FM_Log_text("film grain: core 1 stopped in a store job", film_grain_shots);
        film_grain_last_skipped = 4;
    }
    return false;
}

static void grain_rows(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    const GrainShot *run = state;
    grain_view(&run->setup, run->saved, view);
}
FM_CORE1_CODE(grain_rows);  /* a still row stage: core 1's bands run it too */

/* Tiles count from the raster's left edge, and are the engine's only where the window's do too. */
static FM_StillTile grain_tile(void *self, const void *state)
{
    (void)self;
    const GrainShot *run = state;
    FM_StillTile tile;
    if (!FM_GrainTile_size(&tile.rows, &tile.width) || run->saved.x % tile.width)
        return (FM_StillTile){0, 0};
    return tile;
}

static void cleanup(void *self, void *state, FM_StillOutcome outcome)
{
    (void)self;
    const GrainShot *run = state;
    bool applied = outcome == FM_STILL_COMPLETED;
    if (applied) {
        unsigned int ticks;
        film_grain_last.elapsed = film_grain_last.loop = x70_grain_timer_counts(&ticks) - film_grain_last.start;
        grain_applied(run->plane);
    }
#if FILM_GRAIN_STATUS
    record_stamp(run->plane, &run->setup, applied);
#endif
    if (run->pinned) {
        if (FM_StillExr2RowsBusy())
            retiring = true;
        else
            unpin();
    }
}

static const FM_StillStage stages[] = {{.kind = FM_STILL_ROW_LOCAL, .run.rows = grain_rows, .tile = grain_tile}};
static const FM_StillPass pass = {
    .state_bytes = sizeof(GrainShot), .state_alignment = __alignof__(GrainShot),
    .stages = stages, .stage_count = 1,
    .active = active, .prepare = prepare_shot, .cleanup = cleanup,
};

/* After a shot outside continuous drive, while stock compresses: core 1 rebuilds the store from the shot's
 * seed (lib/grain). Frames of a burst share one store, each read at its own seeded offsets, so no renewal
 * competes with the next frame's development; the next shot outside continuous drive renews it from the last
 * grained frame's seed. The same flags as prebuild keep a settings build from releasing the store meanwhile. */
static void shot_finished(const struct FM_StillRunFinished *event)
{
    if (event->burst || film_grain_applying)
        return;
    film_grain_applying = 1;
    __asm__ volatile("dmb" ::: "memory");
    if (!film_grain_building && !wanting)
        x70_grain_shot_done();
    __asm__ volatile("dmb" ::: "memory");
    film_grain_applying = 0;
}
FM_ON(FM_StillRunFinished, shot_finished);

/* A frame's output opens before its passes, so before that still's film and ISO are known. */
static unsigned int grain_output(unsigned int stock)
{
    struct x70_grain_run run;
    return expected_run(&run) ? stock * OUTPUT_FACTOR : 0;
}
FM_STILL_PASS(grain, FM_FEATURE_KEY, FM_LOOK_TEXTURE, .pass = &pass, .latch = latch);

static void enroll(void)
{
    (void)FM_StillJpeg_registerDemand(grain_output);
}
FM_ON(FM_BootScreenOn, enroll);


/* begin has computed the primary's capacity, acceptance bound and retry
 * target: raise the bound and the target for a grain shot before its first
 * attempt. */
void film_grain_begin_submit(struct metadata_request *request)
{
    if (request == raise_request && request->kind_0c == 1) {
        struct metadata_channel *channel = &request->channel_a0;
        unsigned int capacity = jpeg_owned_output_capacity(channel->capacity_0c);
        if (capacity > channel->desired_10) {
            jpeg_prepare_output_bound(request, capacity);
        } else {
            unsigned int limit = channel->desired_10 - channel->desired_10 / CAPACITY_MARGIN_DIVISOR;
            unsigned int bound = channel->reserved_14;
            unsigned int raised = bound / 100u * (100u + SIZE_PERCENT) + bound % 100u * (100u + SIZE_PERCENT) / 100u;
            channel->reserved_14 = raised > limit ? limit : raised;
            *request->target_14 = (int)channel->reserved_14 * 95 / 100;
        }
#if FILM_GRAIN_TIMING
        /* The first attempt reads its quality value from input_10 (movie_request_value). */
        if (timing_quality) {
            unsigned int stock = request->input_10->unknown_00;
            request->input_10->unknown_00 = timing_quality;
            timing_quality = 0;
            raise_request = 0;
            metadata_submit_compression(request);
            request->input_10->unknown_00 = stock;
            return;
        }
#endif
    }
#if FILM_GRAIN_TIMING
    timing_quality = 0;
#endif
    raise_request = 0;
    metadata_submit_compression(request);
}
FM_HOOK_CALL(metadata_begin_compression, metadata_submit_compression, 1, film_grain_begin_submit);

/* MakerNote grain tags (lib/makernote).
 * The X100VI's GrainEffectRoughness (0/32/64, the strength applied: AUTO
 * writes its level times 4, 32 per WEAK, so 0 below ISO 800; ACROS's own grain
 * writes 0) and GrainEffectSize (0 when the shot records no grain, 16 SMALL,
 * 32 LARGE), and MAKER_GRAIN_SETTING with the setting itself (GRAININESS | SIZE << 4), so RAW
 * CONVERSION restores AUTO. */
#define MAKER_ROUGHNESS 0x1047
#define MAKER_SIZE 0x104c
#define MAKER_GRAIN_SETTING 0x1f01
#define MAKER_ENTRIES_MAX 512

/* The photo whose passes run, or the one whose MakerNote is being written. */
static unsigned int grain_roughness(int maker)
{
    int graininess = effective_graininess();
    unsigned int iso_class = 1, acros = 0;
    if (graininess == GRAININESS_AUTO) {
        FM_FilmStill shot = still;
        if (maker ? FM_FilmStill_readForMetadata(&shot) : still_known) {
            acros = shot.monochrome_detail;
            iso_class = shot.iso_class;
        }
    }
    return FM_GrainExr2_roughness(graininess, acros, iso_class);
}
static void note_roughness(const struct FM_StillCaptureNoteAsked *asked)
{
    *asked->flags |= grain_roughness(0) << FM_STILL_CAPTURE_ROUGHNESS_SHIFT;
}
FM_ON(FM_StillCaptureNoteAsked, note_roughness);

static unsigned int shot_roughness(void)
{
    unsigned int capture = FM_StillCaptureMakerFlags;
    return capture ? capture >> FM_STILL_CAPTURE_ROUGHNESS_SHIFT : grain_roughness(1);
}

static unsigned int shot_size(void)
{
    return shot_roughness() ? (effective_size() ? 32u : 16u) : 0u;
}
static unsigned int shot_setting(void)
{
    return (unsigned int)(effective_graininess() & 0xf) | (unsigned int)(effective_size() & 0xf) << 4;
}
X70_SHARED static struct x70_makernote_tag maker_tags[3] = {
    {0, MAKER_ROUGHNESS, X70_MAKERNOTE_LONG, shot_roughness},
    {0, MAKER_SIZE, X70_MAKERNOTE_SHORT, shot_size},
    {0, MAKER_GRAIN_SETTING, X70_MAKERNOTE_SHORT, shot_setting},
};

/* The MakerNote GRAIN EFFECT setting of the last image playback parsed, or
 * -1: RAW CONVERSION opens on the RAF whose header it parsed last. */
static int parsed_setting = -1;
static void read_setting(unsigned char *directory, unsigned char *tiff, struct exif_parser *parser, int result)
{
    (void)tiff; (void)parser;
    parsed_setting = x70_makernote_short_value(directory, result, MAKER_GRAIN_SETTING);
}
X70_SHARED static struct x70_makernote_reader maker_reader = {0, read_setting};
static void register_makernote(void)
{
    unsigned int i;
    for (i = 0; i < sizeof maker_tags / sizeof maker_tags[0]; ++i)
        (void)x70_makernote_add(&maker_tags[i]);
    (void)x70_makernote_read(&maker_reader);
}
FM_ON(FM_BootSettings, register_makernote);

/* RAW CONVERSION > GRAIN EFFECT: one choice of GRAININESS and SIZE, as a
 * page closing back to RAW CONVERSION leaves its list without input (stock
 * pickers such as FILM SIMULATION return cleanly). It opens with the shot's
 * setting, as stock opens its other rows. */
#define RAW_CHOICES 7
static const struct FM_ActionChoiceDeclaration raw_choices[] = {
    {"OFF", 0}, {"WEAK SMALL", 1}, {"WEAK LARGE", 2}, {"STRONG SMALL", 3}, {"STRONG LARGE", 4},
    {"AUTO SMALL", 5}, {"AUTO LARGE", 6}
};
X70_SHARED volatile int film_grain_raw_choice;
static void raw_split(int choice)
{
    film_grain_raw_graininess = choice > 0 && choice < RAW_CHOICES ? (choice + 1) / 2 : 0;
    film_grain_raw_size = choice > 0 && choice < RAW_CHOICES ? (choice - 1) & 1 : 0;
}

static void raw_open(const struct FM_RawConversionOpened *event)
{
    int graininess = parsed_setting & 0xf, size = parsed_setting >> 4 & 0xf;
    if (parsed_setting < 0 || graininess >= GRAININESS_COUNT || size >= SIZE_COUNT)
        graininess = size = 0;
    film_grain_raw_choice = graininess ? graininess * 2 - 1 + size : 0;
    (void)event;
    raw_split(film_grain_raw_choice);
}
FM_ON(FM_RawConversionOpened, raw_open);

extern const struct x70_menu_item film_grain_raw_item;
static void changed_raw(uint32_t item, int value)
{
    (void)item;
    raw_split(value);
    (void)x70_menu_redraw_after_choice_close(&film_grain_raw_item);
    prebuild();
}
/* After monochromatic-color's RAW CONVERSION row (ORDER 10); the old
 * RAW CONVERSION keys put MONOCHROMATIC COLOR before GRAIN EFFECT. */
FM_ACTION(film_grain_raw, .label = "GRAIN EFFECT", .value = &film_grain_raw_choice,
          FM_CHOICES(raw_choices), .changed = changed_raw);
FM_MENU(film_grain_raw, VALUE(film_grain_raw));
FM_MENU_ATTACH(film_grain_raw, AFTER(raw_film_simulation), ORDER(20));
FM_FEATURE("GRAIN EFFECT");
