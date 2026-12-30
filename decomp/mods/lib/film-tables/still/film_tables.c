/* The selected film's table over the RGB cube, applied to its stills by lib/lut3d's lut3d_rgb_delta as a still
 * pass (../README.md). The tables are this build's read-only data (generate.py); the pass reads a table-then-color
 * or per-color-level film's nodes where they are linked, and a film whose table it composes (composes) from its
 * packed table (packed.h), unpacked by build on a task when the setting changes. Away from COLOR 0, join first scales a table-then-color table's output chroma by
 * COLOR's level (rgb_with_color); a color-then-table table reads the plane COLOR already scaled and applies as it
 * is; a per-color-level film has one table per level, each holding COLOR itself, and join takes the still's; a
 * curves-then-table film ships its three channel curves, its color bank and at most one 3D table, and join
 * computes the still's table at COLOR's level (lib/film-derive). At COLOR SPACE sRGB a film in FILM_TABLES_SRGB
 * takes its table with the X100VI's conversion to sRGB composed at each node and the color-space mod's pass skips
 * the still (carries, below); the color-chrome law is composed into the same table, and COLOR CHROME's own pass
 * skips the still (color_folded).
 * A build without tables registers no pass. */
#include "fm_work.h"
#include "film_tables.generated.h"
#if FILM_TABLES_COUNT
#include "x70mod.h"
#include "fm_event.h"
#include "fm_tasks.h"
#include "fm_stack_budget.h"
#include "fm_camera_state.h"
#include "fm_still_exr2.h"
#include "x70_still_passes.h"
#include "fm_look_order.h"
#include "film_sims.h"
#include "fm_film_still.h"
#include "fm_film_still_exr2.h"
#include "fm_film_contribution.h"
#include "fm_film_provider.h"
#include "target/fm_film_look.h"
#include "lut3d.h"
#include "x70_color_chrome.h"
#include "fm_custom_setting.h"
#include "x70_color_chrome_setting.h"
#include "x70_spare_memory.h"
#include "film_derive.h"
#include "resident.h"
#include "x70_color_space.h"
#include "film_toe.h"
#include "packed.h"
#include "fm_log.h"
#include "x70_settings.h"
#include "fm_setting_applied.h"

#define FILM_TABLES_OWNER 385u
/* lut3d_rgb_delta's thresholds: a table's change varies little across a span, so 8 words share a lookup up to a sum
 * of 128 over four of them, and 4 words up to 128, unless the span's ends differ in chroma. */
#define SAD4 128u
#define SAD8 128u
#define COLOR_ZERO 128u            /* COLOR's chroma level at 0 */
#define TABLE_FIRST 0u           /* film_table.order */
#define COLOR_FIRST 1u
#define PER_LEVEL 2u
#define CURVES_FIRST 3u
#define CUBE FILM_TABLES_NODES   /* a composed table: the X100VI's 17 nodes an axis (cube17) */
#define NO_CHANGE LUT3D_RGB_NODE(512, 1024, 1024)
_Static_assert(FILM_TABLES_CURVE_SAMPLES == FILM_DERIVE_SAMPLES, "the generated curves are lib/film-derive's");

/* The still's table's axis tables and nodes, set during preparation (lib/still-passes/exr2/workers cleans them to memory before
 * core 1 reads them). */
static struct lut3d_rgb rgb_lut FM_CROSS_CORE;
FM_CORE1_INPUT(rgb_lut, FM_StillRunRowStage);
static bool retiring;
extern bool FM_StockSettingsExr2_filmPreviewing(void) __attribute__((weak));
/* A 17^3 table's node positions on each of R, G and B: the X100VI's own 3D tables'. */
#define K17 0, 16, 32, 48, 64, 80, 96, 112, 128, 144, 160, 176, 192, 208, 224, 240, 255
static const unsigned char cube17[3 * 17] = {K17, K17, K17};
/* A still's composed table over the RGB cube (17^3 words are 19,652 bytes, too many to keep in the mod region for
 * one film's COLOR levels): spare memory, cached, pinned until the row workers retire. */
#if FILM_TABLES_HAS_TABLE_THEN_COLOR
static unsigned int *leased;
#endif
/* This still's table carried the color-chrome law (and at COLOR SPACE sRGB the conversion after it): set at join,
 * until the run's end. */
static unsigned int law_in_table;

static const struct film_table *table_of(unsigned int film)
{
    unsigned int i;
    for (i = 0; i < FILM_TABLES_COUNT; ++i)
        if (film_tables[i].film == film)
            return &film_tables[i];
    return 0;
}

/* The table of the picture being offered, and its development's record. */
static const struct film_table *nodes(const FM_StillShot *picture, FM_FilmStill *still)
{
    const struct x70_still_plane *plane = FM_StillExr2Plane(picture);
    if (plane->repeat || (plane->width & 15) || (plane->address & 7) || (plane->pitch & 7) ||
        !FM_FilmStill_read(picture, still))
        return 0;
    return table_of(still->film);
}

/* `film`'s table pass applies COLOR (with_color, or the level's own table), so its stage develops at COLOR 0. A
 * color-then-table film keeps COLOR in its stage. */
static void edit_color(const FM_FilmStageEdit *edit)
{
    const struct film_table *t = table_of(edit->film);
    if (t && t->order != COLOR_FIRST)
        edit->levels->color = COLOR_ZERO;
}
FM_FILM_CONTRIBUTION(film_table_color, FM_FILM_STAGE_COLOR, FM_FILM_ORDER_TABLES, edit_color);

static void color_folded(const struct FM_StillColorFoldedAsked *asked)
{
    FM_FilmStill still;
    *asked->folded |= nodes(asked->shot, &still) && law_in_table;
}
FM_ON(FM_StillColorFoldedAsked, color_folded);

static unsigned int clamp(int v)
{
    return v < 0 ? 0u : v > 255 ? 255u : (unsigned int)v;
}


/* A table-then-color table over the RGB cube at COLOR's level, composed for this still (lut3d_rgb_with_color:
 * exact, the X100VI applies COLOR to the table's output with no table after its 2x2). Without spare memory the still
 * takes COLOR 0's table rather than none. Only a build with such a table plans the buffer. */
#if FILM_TABLES_HAS_TABLE_THEN_COLOR
FM_MEMORY_PLAN(color_plan, "film-tables/color", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "film-table",
               FM_PLAN_CACHED, CUBE * 4u, 32, 1);
static const unsigned int *rgb_with_color(const struct film_table *t, unsigned int level)
{
    if (!level || level == COLOR_ZERO || !(leased = FM_PLAN_RESERVE(color_plan, t->rgb * t->rgb * t->rgb * 4u)))
        return t->nodes;
    lut3d_rgb_with_color(leased, t->nodes, t->rgb, t->rgb == 17 ? cube17 : 0, level);
    return leased;
}
#endif

/* A curves-then-table film's table, computed from its channel curves at COLOR's level, its bank and its 3D table
 * (film_derive.h) against the film's own still stage. It is never computed at the shot: lib/films reports the film,
 * COLOR level and color space the next still will develop with (FM_FilmStillNext) whenever live view takes its
 * settings (a dial, a menu, a custom setting, power-on) and when a development starts (RAW CONVERSION), and the
 * table is computed on a task of its own (about 4 M instructions) into a cached spare-memory lease, one of the last
 * three tables kept (resident.h). The computation's 6 KB of state is leased only while it runs.
 *
 * The conversion to sRGB in the table. A FILM_TABLES_SRGB film's still at COLOR SPACE sRGB (a working plane the
 * color-space mod would convert in a pass of its own) takes the same resident table with what the X100VI runs
 * between the film's table and its conversion composed at each node, and then lib/color-space's conversion: the
 * color-chrome law of the still's COLOR CHROME EFFECT and COLOR CHROME FX BLUE settings (lib/color-chrome's rows on
 * each node's rounded bytes, the luma drop kept; a FILM_TABLES_LAW film, REALA ACE, has its built-in law there at
 * OFF / OFF too). The color-space pass and the color-chrome pass then skip the still (film_tables_converts,
 * color_folded). A film with no stored table (ETERNA) gets the law and the conversion alone. At COLOR SPACE
 * Adobe RGB the working codes are the still's own, so no film converts; a FILM_TABLES_LAW film's table still takes
 * the color-chrome law there (its built-in law at OFF / OFF), and the color-chrome pass skips the still: REALA ACE
 * runs one walk at either color space. SMOOTH SKIN
 * EFFECT and GRAIN EFFECT, which no table can hold, run after the table on its sRGB codes. Per pixel the table's
 * picture is about 1 delta E from the exact passes. */
static int carries(const struct film_table *t, unsigned int space)
{
    return t && space == FM_FILM_CODES_TO_SRGB && FILM_TABLES_SRGB(t->film);
}

/* The still's color-chrome levels, effect | blue << 4, or NO_LAW where the color-chrome pass would not run its law
 * either: without the mod, with its feature hidden, or with a level out of range. */
#define NO_LAW 0x80u
static unsigned int chrome_levels(void)
{
    int levels[FM_CUSTOM_SETTING_VALUES_MAX];
    if (!x70_still_pass_enabled(FM_LOOK_COLOR) || !FM_CustomSetting_current(FM_CUSTOM_COLOR_CHROME, levels))
        return NO_LAW;
    return (unsigned int)levels[0] | (unsigned int)levels[1] << 4;
}

/* The toe in the table. A still away from the default settings (lib/films/toe, film_toe_plain) has the X100VI gain
 * row's lookup ahead of its film's table. For a film with a row here over the RGB cube the composed table starts
 * with that lookup (film_derive_before: the lookup at each node, then the film's table read at the result), and
 * lib/films/toe's pass leaves the still alone (film_tables_toe); a film with no stored table gets the lookup alone.
 * At the default settings the toe is dropped, so no still pays a walk for the toe.
 *
 * What a computed table is of; its key is a hash of the rest (never 0; 0 is a still that reads its film's stored
 * nodes, or none). */
struct request {
    unsigned int key;
    unsigned char film, level, to_srgb, toe, law, chrome;    /* chrome: with law, chrome_levels() */
    struct FM_FilmStillGain gain;        /* with toe: the development's gain stage */
};
/* The latest FM_FilmStillNext and the current still's: a computation takes the one its key names. */
static struct request hinted, shot;
#pragma weak film_toe_plain
#pragma weak film_toe_table_of

static unsigned int hash(const struct request *r)
{
    const unsigned char *p = (const unsigned char *)r;
    unsigned int h = 2166136261u, i;
    for (i = sizeof r->key; i != sizeof *r; ++i)
        h = (h ^ p[i]) * 16777619u;
    return h | 1u;
}

static int composes(const struct film_table *t)
{
    return t && t->rgb == 17 && (t->order == CURVES_FIRST || t->order == COLOR_FIRST);
}

static unsigned int ask(struct request *r, const struct film_table *t, unsigned int film, unsigned int level,
                        unsigned int space, const struct FM_FilmStillGain *gain)
{
    unsigned int to_srgb = (unsigned int)carries(t, space),
                 law = to_srgb || (t && space == FM_FILM_CODES_ADOBE_RGB && FILM_TABLES_LAW(t->film) &&
                                   chrome_levels() != NO_LAW);
    /* A film with no table of its own takes the toe only into a table it has anyway (the conversion's): otherwise
     * lib/films/toe's pass applies it, exact, as a stage of whatever walk runs. */
    unsigned int i, toe = gain && &film_toe_plain && &film_toe_table_of && !film_toe_plain(gain) && t &&
                          (t->nodes || t->packed || t->order == CURVES_FIRST || to_srgb);
    r->key = 0;
    if (!composes(t) || film - FILM_FIRST >= FILM_COUNT || !(t->order == CURVES_FIRST || t->packed || law || toe))
        return 0;
    for (i = sizeof r->key; i != sizeof *r; ++i)
        ((unsigned char *)r)[i] = 0;
    r->film = (unsigned char)film;
    r->level = (unsigned char)(t->order == CURVES_FIRST && level ? level : COLOR_ZERO);
    r->to_srgb = to_srgb != 0;
    r->toe = (unsigned char)toe;
    r->law = (unsigned char)law;
    r->chrome = (unsigned char)(law ? chrome_levels() : 0);
    if (toe)
        r->gain = *gain;
    return r->key = hash(r);
}

/* A whole copy of the request `key` names: another task may be rewriting it. */
static int take(struct request *out, const struct request *from, unsigned int key)
{
    *out = *from;
    return out->key == key && hash(out) == key;
}

/* Every table buffer is held while a film with a table is selected. A build
 * computes the nodes (base, derive, unpack, toe), releases them, then folds
 * the chrome law: the two steps never hold their buffers together. */
/* RESIDENT_ENTRIES kept, and the one being built: a replacement or the still's own, never both (resident.c). */
FM_MEMORY_PLAN(resident_plan, "film-tables/resident", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "film-table",
               FM_PLAN_CACHED, CUBE * 4u, 32, RESIDENT_ENTRIES + 1u);
static void *reserve(unsigned int key)
{
    (void)key;
    return FM_PLAN_RESERVE(resident_plan, CUBE * 4u);
}

/* out: t's packed table, or no change where it has none. Its 29 KB of scratch is leased while it runs. */
static int unpack(const struct film_table *t, unsigned int *out)
{
    unsigned char *scratch;
    unsigned int i;
    int status;
    if (!t->packed) {
        for (i = 0; i != CUBE; ++i)
            out[i] = NO_CHANGE;
        return 0;
    }
    FM_MEMORY_PLAN(unpack_plan, "film-tables/unpack", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "film-table,table-build=nodes,nodes-step=unpack",
                   FM_PLAN_CACHED, FILM_TABLES_PACKED_SCRATCH, 32, 1);
    if (!(scratch = FM_PLAN_RESERVE(unpack_plan, FILM_TABLES_PACKED_SCRATCH)))
        return -12;
    status = film_tables_unpack(t->packed, t->packed_size, scratch, out);
    x70_spare_memory_release(scratch);
    return status;
}

static int derive(const struct film_table *t, unsigned int film, unsigned int level, unsigned int *out)
{
    FM_FilmLook look;
    FM_FilmId developed;
    const struct film_recipe *recipe = &look.recipe;
    struct film_derive_stage stage;
    struct film_derive *state;
    unsigned int *later = 0;
    int status;
    /* The film's working-code recipe, whatever COLOR SPACE is. */
    if (FM_FilmEngine_ask(&(FM_FilmDevelopment){.purpose = FM_FILM_STILL, .stored = film, .color_space = FM_FILM_ADOBE_RGB},
                          &developed, &look) != FM_FILM_ADDED)
        return -22;
    /* Its 3D table is unpacked into a lease of its own, read while the nodes are computed. */
    FM_MEMORY_PLAN(later_plan, "film-tables/derive-table", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "film-table,table-build=nodes",
                   FM_PLAN_CACHED, CUBE * 4u, 32, 1);
    FM_MEMORY_PLAN(state_plan, "film-tables/derive-state", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "film-table,table-build=nodes,nodes-step=derive",
                   FM_PLAN_CACHED, sizeof *state, 32, 1);
    if (t->packed && (!(later = FM_PLAN_RESERVE(later_plan, CUBE * 4u)) || unpack(t, later))) {
        x70_spare_memory_release(later);
        return -12;
    }
    if (!(state = FM_PLAN_RESERVE(state_plan, sizeof *state))) {
        x70_spare_memory_release(later);
        return -12;
    }
    stage.chroma = recipe->chroma;
    stage.bounds = recipe->bounds;
    stage.corrections = recipe->corrections;
    stage.gains = recipe->gains;
    stage.segments = recipe->segments;
    stage.points = recipe->points;
    status = film_derive_prepare(state, &stage, t->curves);
    if (!status)
        film_derive_nodes(state, level, t->bank, later, t->rgb, cube17, out);
    x70_spare_memory_release(state);
    x70_spare_memory_release(later);
    return status;
}

static void to_srgb(void *context, int ycc[3])
{
    (void)context;
    x70_color_space_color(X70_COLOR_SPACE_TO_SRGB, ycc);
}

/* The color-chrome rows on a node's bytes; the node keeps its fractions and takes the luma drop. */
static void law_of(void *context, int ycc[3])
{
    unsigned int y = clamp((ycc[0] + 128) >> 8);
    unsigned int word = y | y << 8 | clamp(128 + ((ycc[1] + 128) >> 8)) << 16 | clamp(128 + ((ycc[2] + 128) >> 8)) << 24;
    if (!x70_chrome_rows(context, (unsigned char *)&word, 1, 1, 4))
        ycc[0] -= (int)(y - (word & 0xffu)) * 256;
}

/* The color-chrome law of `levels` (chrome_levels) for the film's working codes, composed after the nodes: REALA
 * ACE's bank for a FILM_TABLES_LAW film, the ordinary one otherwise, which has nothing to apply at OFF / OFF. Its
 * 66 KB of tables are leased while it runs (x70_chrome_prepare, about 5.5 M instructions). */
static int with_law(const struct film_table *t, unsigned int levels, unsigned int *out)
{
    struct x70_chrome_tables *tables;
    struct x70_chrome_config config;
    int status = x70_chrome_setting(FILM_TABLES_LAW(t->film) ? X70_CHROME_REALA_ACE_WORKING : X70_CHROME_ORDINARY_WORKING,
                                    x70_chrome_family_law(x70_chrome_film_family(t->film)), levels & 15u, levels >> 4,
                                    &config);
    if (status != 1)
        return status;      /* 0: nothing applies */
    FM_MEMORY_PLAN(law_plan, "film-tables/chrome-law", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "film-table,table-build=law",
                   FM_PLAN_CACHED, sizeof *tables, 32, 1);
    if (!(tables = FM_PLAN_RESERVE(law_plan, sizeof *tables)))
        return -12;
    status = x70_chrome_prepare(&config, tables);
    if (!status)
        film_derive_then(out, 17, cube17, law_of, tables);
    x70_spare_memory_release(tables);
    return status;
}

/* The lookup at a color: luma and the chroma factor read between the codes. */
static void toe_of(void *context, int ycc[3])
{
    const struct film_toe_table *t = context;
    unsigned int y = (unsigned int)ycc[0] >> 8, next = y < 255 ? y + 1 : 255;
    int part = ycc[0] & 255, k = t->chroma[y] + ((((int)t->chroma[next] - (int)t->chroma[y]) * part + 128) >> 8);
    ycc[0] = t->luma[y] * 256 + ((int)t->luma[next] - (int)t->luma[y]) * part;
    ycc[1] = (ycc[1] * k + 128) >> 8;
    ycc[2] = (ycc[2] * k + 128) >> 8;
}

/* out: the development's lookup, then `base`. The lookup and its working storage (2 KB) are leased while it runs. */
static int with_toe(const struct FM_FilmStillGain *gain, const unsigned int *base, unsigned int *out)
{
    struct toe_work { struct film_toe_table table; unsigned short controls[FILM_TOE_CONTROLS]; unsigned int scratch[256]; };
    FM_MEMORY_PLAN(toe_plan, "film-tables/toe", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "film-table,table-build=nodes,nodes-step=toe",
                   FM_PLAN_CACHED, sizeof(struct toe_work), 32, 1);
    struct toe_work *w = FM_PLAN_RESERVE(toe_plan, sizeof *w);
    unsigned int i;
    if (!w)
        return -12;
    if (film_toe_table_of(gain, &w->table, w->controls, w->scratch))
        film_derive_before(base, 17, cube17, toe_of, &w->table, out);
    else
        for (i = 0; i != CUBE; ++i)
            out[i] = base[i];
    x70_spare_memory_release(w);
    return 0;
}

/* One build's leases: `base` (the toe's input) for the whole node step; the derived table's own unpacked table
 * (`later`) through derive; then one of the unpack scratch, derive's state and the toe's lookup at a time
 * (`nodes-step`); the color-chrome law after the nodes (`table-build=law`). */
static int build(unsigned int key, unsigned int *out)
{
    struct request r;
    const struct film_table *t;
    unsigned int *base = out;
    int status;
    if (!take(&r, &shot, key) && !take(&r, &hinted, key))
        return -11;
    t = table_of(r.film);
    if (!composes(t))
        return -22;
    /* The toe reads the film's table between its nodes: the table goes to a second lease first. */
    FM_MEMORY_PLAN(base_plan, "film-tables/toe-base", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "film-table,table-build=nodes",
                   FM_PLAN_CACHED, CUBE * 4u, 32, 1);
    if (r.toe && !(base = FM_PLAN_RESERVE(base_plan, CUBE * 4u)))
        return -12;
    if (t->order == CURVES_FIRST)
        status = derive(t, r.film, r.level, base);
    else
        status = unpack(t, base);
    if (r.toe) {
        if (!status)
            status = with_toe(&r.gain, base, out);
        x70_spare_memory_release(base);
    }
    if (!status && r.law && r.chrome != NO_LAW && with_law(t, r.chrome, out))
        return -22;
    if (!status && r.to_srgb)
        film_derive_then(out, 17, cube17, to_srgb, 0);
    return status;
}

/* A build computes for tens of milliseconds, so it runs on a task of its own below the UI task (priority 5). On the
 * timer task it kept the UI task from its message queue, which stock fills from an interrupt twice a millisecond:
 * the queue dropped the beep's completion and shooting never resumed (X-E2S 1.11, COLOR CHROME STRONG after a
 * NOSTALGIC Neg. still). The timer task only wakes it. Everything that changes the stored tables outside a still
 * runs here, one at a time. */
#define BUILDER_PRIORITY 10u
/* The deepest build (derive) takes 832 bytes with the task's own frames, 916 measured with what the kernel saves
 * on X-E2S 1.11. */
#define BUILDER_STACK 2048 /* a plain number: FM_STACK_TASK below writes it into the object for the build's stack check */
static unsigned char builder_stack[BUILDER_STACK] __attribute__((aligned(8)));
static FM_TaskId builder;
static unsigned int build_due, release_due;

static void builder_entry(void *unused)
{
    (void)unused;
    for (;;) {
        if (__sync_fetch_and_and(&release_due, 0u))
            resident_release();
        if (__sync_fetch_and_and(&build_due, 0u))
            resident_work();
        /* A wake that comes before the task parks is kept: the park returns at once. */
        if (!FM_Tasks_park(builder, 0))
            return;
    }
}
FM_STACK_TASK(builder_entry, BUILDER_STACK);

/* Started once the camera runs. A build asked for before that stays due, and the task begins with it. */
static void start_builder(void)
{
    static const struct FM_TaskConfig config = {
        .channel = 0, .priority = BUILDER_PRIORITY, .stack_bytes = BUILDER_STACK, .entry = builder_entry,
        .context = 0, .stack = builder_stack, .name = "film tables", .cores = 1
    };
    if (!builder && FM_CameraState_normalMode(FM_CameraState_mode()) && !FM_Tasks_start(&config, &builder))
        FM_Log_text("film table task not started", 0);
}
FM_ON(FM_CameraStateChanged, start_builder);

static void wake_to_build(void)
{
    (void)__sync_fetch_and_or(&build_due, 1u);
    (void)FM_Tasks_wake(builder);
}
static void wake_to_release(void)
{
    (void)__sync_fetch_and_or(&release_due, 1u);
    (void)FM_Tasks_wake(builder);
}
FM_WORK_DEFINE(film_tables_build, wake_to_build, FM_PHASE_MAIN);
FM_WORK_DEFINE(film_tables_release, wake_to_release, FM_PHASE_MAIN);
static unsigned int preview_key;
static void schedule(void)
{
    /* OK still has two bursts of record notifications to drain as the
     * picker closes. Give them that turn before preparing the accepted
     * look. This delays only speculation, never development. */
    if (preview_key && preview_key == hinted.key)
        (void)FM_Work_scheduleAfter(&film_tables_build, 250);
    else
        (void)FM_Work_schedule(&film_tables_build);
}
static void schedule_release(void)
{
    (void)FM_Work_scheduleAfter(&film_tables_release, 2000);
}
extern int dispatch_delay_ticks(int ticks);
/* The still's task sleeps, so the builder finishes. */
static void wait_for_builder(void)
{
    (void)dispatch_delay_ticks(1);
}
extern void dispatch_get_ticks(int *milliseconds);
static unsigned int milliseconds(void)
{
    int now = 0;
    dispatch_get_ticks(&now);
    return (unsigned int)now;
}
static const struct resident_ops resident = {reserve, x70_spare_memory_release, build, schedule, schedule_release,
                                             wait_for_builder, milliseconds};

/* A live report the FILM SIMULATION picker's preview held back (FM_FilmStillNext). */
static unsigned int preview_owed;
/* Live view's latest report, asked again when a setting it does not take changes (settings_changed). */
static struct {
    unsigned int film, level, working_space, reported, has_gain;
    struct FM_FilmStillGain gain;
} live;

/* The film, COLOR level, color space and gain stage the next still develops with. Live view's report
 * (development 0) of a gain stage away from the default settings is not taken: its options are not the
 * development's, whose own report follows. */
static void wanted(unsigned int film, unsigned int level, unsigned int working_space,
                   const struct FM_FilmStillGain *gain, unsigned int development)
{
    static unsigned int reported;
    const struct film_table *t = table_of(film);
    struct request r;
    if (!development && gain && &film_toe_plain && !film_toe_plain(gain))
        return;
    if (!development) {
        live.film = film, live.level = level, live.working_space = working_space, live.reported = 1;
        live.has_gain = gain != 0;
        if (gain)
            live.gain = *gain;
    }
    /* Live view reports on every frame: only a change of what it asks for is taken. */
    ask(&r, t, film, level, working_space, gain);
    if (development || r.key != preview_key)
        preview_key = 0;
    if (!development && r.key == reported)
        return;
    if (!development) {
        /* A still-only table is not worth building while the picker
         * previews another film. Leave
         * reported unchanged so the first live report after OK builds
         * the chosen table. Development always takes its own request. */
        if (FM_StockSettingsExr2_filmPreviewing && FM_StockSettingsExr2_filmPreviewing()) {
            preview_owed = 1;
            preview_key = r.key;
            return;
        }
        reported = r.key;
        preview_owed = 0;
    }
    hinted.key = 0;
    hinted = r;
    resident_want(r.key);
    preview_key = 0;
}

static void next_still(const struct FM_FilmStillNext *next)
{
    wanted(next->film, next->color_level, next->codes, next->gain, next->development);
}
FM_ON(FM_FilmStillNext, next_still);

/* COLOR CHROME EFFECT and FX BLUE are in the table's key, but live view takes no settings when they change: without
 * this the next half-press noticed the change and built the table inside the shot, on the timer task then, and the shot never
 * started on the X-E2S (color-chrome/shooting_menu/reala_ace in the emulator). So the table is built when the setting
 * is saved, before the shot. The settings event also arrives at startup (a mod restoring its saved choice), where
 * asking would reach main-phase code (on the EXR II the still passes' enabled query prepares the shot in
 * lib/effect-arena), so the ask is work, run at the main phase. */
static void ask_again(void);
FM_WORK_DEFINE(film_tables_ask_again, ask_again, FM_PHASE_MAIN);
static void ask_again(void)
{
    /* Stock applies the chosen film while the picker still previews it, so the ask waits for the preview to end. */
    if (preview_owed && FM_StockSettingsExr2_filmPreviewing && FM_StockSettingsExr2_filmPreviewing()) {
        (void)FM_Work_scheduleAfter(&film_tables_ask_again, 100);
        return;
    }
    if (live.reported)
        wanted(live.film, live.level, live.working_space, live.has_gain ? &live.gain : 0, 0);
}
static void settings_changed(const struct FM_SettingsChanged *event)
{
    (void)event;
    if (live.reported)
        (void)FM_Work_schedule(&film_tables_ask_again);
}
FM_ON(FM_SettingsChanged, settings_changed);

/* While the FILM SIMULATION picker previews a film its reports are not taken, and once OK commits the film the X70's
 * live view reports nothing more: the next half-press built the table on the timer task inside the shot, which never
 * started (film-sims/table_fold/raw_jpeg_srgb in the emulator). Stock applying the film asks again. */
static void setting_applied(const struct FM_SettingApplied *applied)
{
    (void)applied;
    if (preview_owed)
        (void)FM_Work_schedule(&film_tables_ask_again);
}
FM_ON(FM_SettingApplied, setting_applied);

/* The offered still's request (0: its film's stored nodes, or no table). */
static unsigned int still_key(const struct film_table *t, const FM_FilmStill *still)
{
    unsigned int level = t->order == COLOR_FIRST ? COLOR_ZERO : still->color_level;
    return ask(&shot, t, still->film, level, still->codes, still->gain);
}

/* The color-space mod: the current still's film takes its conversion to sRGB from its table, so the mod's pass
 * never runs for it. There is no pass behind the table: a still whose composed table could not be had (its lease
 * or a working lease refused) keeps its working codes and is counted here. The table's memory is a resident
 * lease, taken when the film is selected at COLOR SPACE sRGB and returned when it is the oldest of four (resident.h). */
X70_SHARED unsigned int film_tables_missing;
static void edit_levels(const FM_FilmStageEdit *edit)
{
    if (FILM_TABLES_SRGB(edit->film) && composes(table_of(edit->film)))
        edit->levels->converts = true;
}
FM_FILM_CONTRIBUTION(film_table_levels, FM_FILM_STAGE_LEVELS, FM_FILM_ORDER_TABLES, edit_levels);

static void run_finished(const struct FM_StillRunFinished *event)
{
    (void)event;
    law_in_table = 0;
}
FM_ON(FM_StillRunFinished, run_finished);

/* A per-color-level film's table for COLOR's level; COLOR 0's when the level is not one of its own. */
static const unsigned int *level_table(const struct film_table *t, unsigned int level)
{
    unsigned int i, zero = 0, each = t->rgb * t->rgb * t->rgb;
    for (i = 0; i < t->level_count; ++i) {
        if (t->levels[i] == level)
            return t->nodes + i * each;
        if (t->levels[i] == COLOR_ZERO)
            zero = i;
    }
    return t->nodes + zero * each;
}

/* lib/films/toe: this still's film table composes the toe, so its pass leaves the still alone. */
int film_tables_toe(const FM_StillShot *picture)
{
    FM_FilmStill still;
    const struct film_table *t = nodes(picture, &still);
    return t && still_key(t, &still) && shot.toe;
}

typedef struct {
    const struct film_table *table;
    unsigned int level, key;
    bool law, to_srgb;
} FilmTableLook;

static void release_tables(void)
{
#if FILM_TABLES_HAS_TABLE_THEN_COLOR
    x70_spare_memory_release(leased);
    leased = 0;
#endif
    resident_finish();
    retiring = false;
}

static const void *latch(const FM_StillShot *picture)
{
    FM_FilmStill still;
    if (retiring && !FM_StillExr2RowsBusy())
        release_tables();
    const struct film_table *t = nodes(picture, &still);
    if (!t)
        return NULL;
    static FilmTableLook look;
    unsigned int level = t->order == COLOR_FIRST ? COLOR_ZERO : still.color_level;
    unsigned int key = still_key(t, &still);
    look = (FilmTableLook){t, level, key, shot.law, shot.to_srgb};
    return key || t->nodes || t->packed || t->order == CURVES_FIRST ? &look : NULL;
}

static bool active(void *self, const FM_StillShot *picture)
{
    (void)self;
    return picture->settings != NULL;
}

static bool prepare(void *self, const FM_StillShot *picture, const FM_StillDescription *description,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)description;
    (void)state;
    (void)scratch_bytes;
    const FilmTableLook *look = picture->settings;
    const struct film_table *found = look->table;
    unsigned int key = look->key;
    const unsigned int *table;
    unsigned int late = resident_late;
    law_in_table = 0;
    if (key)
        resident_want(key);
    table = key ? resident_join(key)
                : found->order == PER_LEVEL ? level_table(found, look->level)
#if FILM_TABLES_HAS_TABLE_THEN_COLOR
                : found->order == TABLE_FIRST ? rgb_with_color(found, look->level)
#endif
                : found->nodes;
    if (resident_late != late)
        FM_Log_text("film table not ready, computed in the shot: film", look->table->film);
    if (!table && key) {
        /* No composed table even after the stored ones were released: the still keeps its working codes. Never
         * silent: counted for every film, and logged with the film. */
        ++film_tables_missing;
        FM_Log_text("film table missing: film", look->table->film);
        key = 0;
    }
    if (!table || lut3d_rgb_init(&rgb_lut, table, found->rgb, found->rgb == 17 ? cube17 : 0, SAD4, SAD8))
        return false;
    law_in_table = key && look->law;
    return true;
}

static void rows(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)state;
    (void)scratch;
    unsigned int y, pairs = view->rect.width / 2u;
    for (y = 0; y < view->rect.height; ++y) {
        unsigned int *first = (void *)(view->pixels + y * view->stride);
        lut3d_rgb_delta(&rgb_lut, first, first + pairs, lut3d_delta_round(view->rect.y + y));
    }
}

static void cleanup(void *self, void *state, FM_StillOutcome outcome)
{
    (void)self;
    (void)state;
    (void)outcome;
    /* An isolated worker can still read these nodes until its job retires. */
    if (FM_StillExr2RowsBusy())
        retiring = true;
    else
        release_tables();
}

static const FM_StillStage stages[] = {{.kind = FM_STILL_ROW_LOCAL, .per_pixel = true, .run.rows = rows}};
static const FM_StillPass pass = {
    .stages = stages, .stage_count = 1, .active = active, .prepare = prepare, .cleanup = cleanup,
};
FM_STILL_PASS(film_tables, FILM_TABLES_OWNER, FM_LOOK_FILM_TABLE, .pass = &pass, .latch = latch);

static void start(void)
{
    resident_init(&resident);
}
FM_ON(FM_BootSettings, start);
#endif
