/* XPP adapter for a residual on the native still's canonical Y0 Y1 Cb Cr rows. */
#include <stdint.h>
#include "film_tables.generated.h"
#include "film_derive.h"
#include "fm_card_film_lut.h"
#include "fm_film_active_look.h"
#include "fm_film_recipe.h"
#include "fm_film_tables_events.h"
#include "fm_film_xpp.h"
#include "fm_film_tables_xpp.h"
#include "fm_lut_engine.h"
#include "fm_still_queries.h"
#include "fm_xpp_still_events.h"
#include "lut3d.h"
#include "xpp_still.h"
#include "xpp_still_binding.h"
#include "fm_look_order.h"
#if FILM_TABLES_HAS_PROFILE_PAIR
#include "fm_work.h"
#include "resident.h"
#include "x70mod.h"
#endif

FM_EVENT_DEFINE(FM_FilmTableLiveChanged);

extern const unsigned char *FM_Xt20Raw_captureRecord(const void *request);
extern int FM_Xt20Raw_conversionColor(void);
extern int FM_filmConversionId(void);
extern int FM_CardFilmLut_available(unsigned int id) __attribute__((weak));
extern int FM_CardFilmLut_copy(unsigned int id, unsigned int nodes[FM_CARD_FILM_LUT_NODES]) __attribute__((weak));

static volatile int live_film = -1;
static volatile unsigned int live_color = 4u;

#define FILM_SIMS_OWNER 105u
#define COLOR_THEN_TABLE 1u
#define PER_COLOR_LEVEL 2u
#define COLOR_ZERO 4
#define NO_TABLE ~0u          /* the grading alone */

/* The chain serializes all offers and binds private workspace only for a still. */
static struct {
    struct lut3d_rgb lut;
    unsigned int nodes[FM_CARD_FILM_LUT_NODES];
    bool exact, dither;
} *workspace;
static struct FilmLook {
    const unsigned int *built_in;
    unsigned int id, derived_key;
    const struct FM_FilmGrade *grade;
} look;
volatile unsigned int FM_XppFilmTable_rows;

/* Stock can develop another record before encoding the preceding frame.
 * Key each snapshot by both native record and frame. Stock-only frames
 * also publish, so reuse of a record never inherits a ported film. */
static struct CaptureLook {
    const unsigned char *record;
    unsigned int frame, color, fingerprint;
    uint32_t look_token;
    int film;
} captures[8];
static unsigned int capture_sequence, capture_next;
#if FILM_TABLES_COUNT
static const unsigned char levels[] = XPP_STILL_CAPTURE_COLOR_LEVELS;
#endif

static struct CaptureLook *find_capture(const unsigned char *record)
{
    for (unsigned int i = 0; i < sizeof captures / sizeof *captures; ++i)
        if (__atomic_load_n(&captures[i].record, __ATOMIC_RELAXED) == record)
            return &captures[i];
    return NULL;
}

static void still_building(const struct FM_FilmXppStillBuilding *still)
{
    const unsigned char *record = still->shot;
    unsigned int frame = *(const unsigned short *)(record + XPP_STILL_CAPTURE_FRAME_OFFSET);
    unsigned int sequence = __atomic_load_n(&capture_sequence, __ATOMIC_RELAXED);
    if ((sequence & 1u) || !__atomic_compare_exchange_n(&capture_sequence, &sequence, sequence + 1u, 0,
                                                        __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
        return;
    struct CaptureLook *entry = find_capture(record);
    if (!entry)
        entry = &captures[capture_next++ % (sizeof captures / sizeof *captures)];
    __atomic_store_n(&entry->record, record, __ATOMIC_RELAXED);
    __atomic_store_n(&entry->frame, frame, __ATOMIC_RELAXED);
    __atomic_store_n(&entry->film, still->film, __ATOMIC_RELAXED);
    __atomic_store_n(&entry->color, still->color, __ATOMIC_RELAXED);
    __atomic_store_n(&entry->fingerprint, still->fingerprint, __ATOMIC_RELAXED);
    __atomic_store_n(&entry->look_token, still->grade, __ATOMIC_RELAXED);
    __atomic_store_n(&capture_sequence, sequence + 2u, __ATOMIC_RELEASE);
}
FM_ON(FM_FilmXppStillBuilding, still_building);

static int film_for_capture(const unsigned char *record, int *color,
                            unsigned int *fingerprint, uint32_t *look_token)
{
    if (look_token) *look_token = 0;
    if (!record || record[XPP_STILL_CAPTURE_DRIVE_OFFSET] == XPP_STILL_PROFILE_FILM_BRACKET)
        return -1;
    unsigned int frame = *(const unsigned short *)(record + XPP_STILL_CAPTURE_FRAME_OFFSET);
    unsigned int sequence = __atomic_load_n(&capture_sequence, __ATOMIC_ACQUIRE);
    if (sequence & 1u)
        return -1;
    const struct CaptureLook *entry = find_capture(record);
    if (!entry || __atomic_load_n(&entry->frame, __ATOMIC_RELAXED) != frame)
        return -1;
    int film = __atomic_load_n(&entry->film, __ATOMIC_RELAXED);
    *color = (int)__atomic_load_n(&entry->color, __ATOMIC_RELAXED);
    if (fingerprint) *fingerprint = __atomic_load_n(&entry->fingerprint, __ATOMIC_RELAXED);
    uint32_t token = __atomic_load_n(&entry->look_token, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (sequence != __atomic_load_n(&capture_sequence, __ATOMIC_RELAXED))
        return -1;
    if (look_token) *look_token = token;
    return film;
}

unsigned int FM_XppFilmTable_captureFingerprint(const unsigned char *record)
{
    int color;
    unsigned int fingerprint;
    return film_for_capture(record, &color, &fingerprint, NULL) < 0 ? 0 : fingerprint;
}

static void answer_capture_fingerprint(const struct FM_XppFilmTableCaptureFingerprintAsked *asked)
{
    *asked->fingerprint = FM_XppFilmTable_captureFingerprint(asked->shot);
    *asked->answered = 1;
}
FM_ON(FM_XppFilmTableCaptureFingerprintAsked, answer_capture_fingerprint);

#if FILM_TABLES_HAS_PROFILE_PAIR
static unsigned int derived_key(unsigned int film, unsigned int color)
{
    if (color < sizeof levels)
        for (unsigned int i = 0; i < FILM_TABLES_COUNT; ++i)
            if (film_tables[i].film == film && film_tables[i].profile_pair)
                return (i << 8) | levels[color];
    return 0;
}

/* The stored tables, and the one being built to replace one of them or a still's own copy (resident.c). */
enum { TABLES = RESIDENT_ENTRIES + 1u };
static unsigned int table_storage[TABLES][FM_CARD_FILM_LUT_NODES] X70_DATA_REGION_LATE(film_tables) __attribute__((aligned(64)));
static unsigned char table_taken[TABLES];

static void *reserve_table(unsigned int key)
{
    (void)key;
    for (unsigned int k = 0; k < TABLES; ++k)
        if (!__atomic_exchange_n(&table_taken[k], 1, __ATOMIC_ACQUIRE))
            return table_storage[k];
    return 0;
}

static void release_table(void *storage)
{
    for (unsigned int k = 0; k < TABLES; ++k)
        if (storage == table_storage[k])
            __atomic_store_n(&table_taken[k], 0, __ATOMIC_RELEASE);
}

static int build_table(unsigned int key, unsigned int *out)
{
    const struct film_table *table = &film_tables[key >> 8];
    film_derive_profiles(table->profile_pair, key & 255, table->nodes, table->rgb, FM_Lut3dPreparedKnots, out);
    return 0;
}

static void film_table_work_fn(void)
{
    resident_work();
    const struct FM_FilmTableLiveChanged changed = {
        __atomic_load_n(&live_film, __ATOMIC_RELAXED),
        __atomic_load_n(&live_color, __ATOMIC_RELAXED),
    };
    FM_FilmTableLiveChanged_emit(&changed);
}

FM_WORK_DEFINE(film_table_work, film_table_work_fn, FM_PHASE_MAIN);
FM_WORK_DEFINE(film_table_release, resident_release, FM_PHASE_MAIN);

static void schedule_table(void)
{
    (void)FM_Work_schedule(&film_table_work);
}

static void schedule_release(void)
{
    (void)FM_Work_scheduleAfter(&film_table_release, 2000);
}

extern int dispatch_delay_request(int ticks);
/* The still's task sleeps, so the work task finishes its build. */
static void wait_for_work(void)
{
    (void)dispatch_delay_request(1);
}

extern int dispatch_get_milliseconds(int *milliseconds);
static unsigned int milliseconds(void)
{
    int now = 0;
    (void)dispatch_get_milliseconds(&now);
    return (unsigned int)now;
}

static void initialize_resident(void)
{
    static const struct resident_ops resident = {reserve_table, release_table, build_table, schedule_table,
                                                 schedule_release, wait_for_work, milliseconds};
    resident_init(&resident);
}
FM_ON(FM_BootSettings, initialize_resident);
#endif

static void profile_built(const struct FM_FilmXppProfileBuilt *profile)
{
    int film = profile->film;
    unsigned int color = profile->color_index <= 8u ? 8u - profile->color_index : COLOR_ZERO;
    int prev_film = __atomic_exchange_n(&live_film, film, __ATOMIC_RELEASE);
    unsigned int prev_color = __atomic_exchange_n(&live_color, color, __ATOMIC_RELEASE);
#if FILM_TABLES_HAS_PROFILE_PAIR
    resident_want(derived_key((unsigned int)film, color));
#endif
    if (prev_film != film || prev_color != color) {
        const struct FM_FilmTableLiveChanged changed = { film, color };
        FM_FilmTableLiveChanged_emit(&changed);
    }
}
FM_ON(FM_FilmXppProfileBuilt, profile_built);

static const unsigned int *built_in(unsigned int film, int color)
{
#if FILM_TABLES_COUNT
    for (unsigned int i = 0; i < FILM_TABLES_COUNT; ++i) {
        const struct film_table *table = &film_tables[i];
        if (table->film != film || table->rgb != 17 || !table->nodes)
            continue;
        if (table->order == COLOR_THEN_TABLE)
            return table->nodes;
        if (table->order != PER_COLOR_LEVEL || color < 0 || color >= (int)sizeof levels)
            return NULL;
        for (unsigned int j = 0; j < table->level_count; ++j)
            if (table->levels[j] == levels[color])
                return table->nodes + j * FM_CARD_FILM_LUT_NODES;
    }
#else
    (void)film;
    (void)color;
#endif
    return NULL;
}

/* Copy the active live film's sRGB 17^3 residual table (built-in, derived or a card film's)
 * into `out`, returning 1 when a table applies and 0 when the film has none.
 * Called on FM_PHASE_MAIN by the live-effects LUT composer. */
int FM_XppFilmTable_liveNodes(unsigned int out[FM_CARD_FILM_LUT_NODES], unsigned int *key_out)
{
    int film = __atomic_load_n(&live_film, __ATOMIC_ACQUIRE);
    if (key_out) *key_out = 0;
    return film >= 0 && FM_XppFilmTable_nodes((unsigned int)film, __atomic_load_n(&live_color, __ATOMIC_ACQUIRE),
                                              out, key_out);
}

int FM_XppFilmTable_nodes(unsigned int film, unsigned int color, unsigned int out[FM_CARD_FILM_LUT_NODES],
                          unsigned int *key_out)
{
    if (key_out) *key_out = 0;
    if (FM_FilmIsPreparedLut((int)film))
        return 0;
    const unsigned int *nodes = built_in(film, (int)color);
    if (nodes) {
        if (out)
            for (unsigned int i = 0; i < FM_CARD_FILM_LUT_NODES; ++i)
                out[i] = nodes[i];
        if (key_out)
            *key_out = 0x10000u | (film << 8) | (color & 0xffu);
        return 1;
    }
#if FILM_TABLES_HAS_PROFILE_PAIR
    unsigned int dk = derived_key(film, color);
    if (dk) {
        if (out)
            (void)build_table(dk, out);
        if (key_out)
            *key_out = 0x20000u | (dk & 0xffffu);
        return 1;
    }
#endif
    if (FM_CardFilmLut_available && FM_CardFilmLut_available(film)) {
        if (out && !FM_CardFilmLut_copy(film, out)) return 0;
        if (key_out) *key_out = 0x40000000u ^ FM_CardFilmLut_crc(film);
        return 1;
    }
    return 0;
}

static void table_asked(const struct FM_FilmXppTableAsked *asked)
{
    if (asked->film < 0) return;
    const int color = asked->color == FM_FILM_XPP_CONVERSION_COLOR ? FM_Xt20Raw_conversionColor() : asked->color;
    if (FM_FilmIsPreparedLut(asked->film)) asked->table->prepared = true;
    else asked->table->film = FM_XppFilmTable_nodes((unsigned int)asked->film, (unsigned int)color, NULL, NULL);
}
FM_ON(FM_FilmXppTableAsked, table_asked);

int FM_XppFilmTable_isPrepared(const FM_XppStillSource *source)
{
    if (source->origin == FM_STILL_RAW_CONVERSION)
        return FM_FilmIsPreparedLut(FM_filmConversionId());
    int color = -1;
    const unsigned char *record = source->capture_record;
    if (!record) record = FM_Xt20Raw_captureRecord(source->request);
    return FM_FilmIsPreparedLut(film_for_capture(record, &color, 0, NULL));
}

static void answer_is_prepared(const struct FM_XppFilmTableIsPreparedAsked *asked)
{
    *asked->prepared = FM_XppFilmTable_isPrepared(asked->source);
    *asked->answered = 1;
}
FM_ON(FM_XppFilmTableIsPreparedAsked, answer_is_prepared);

static const void *latch(const FM_StillShot *shot)
{
    if (shot->drive != FM_STILL_SINGLE)
        return NULL;
    const FM_XppStillSource *source = FM_XppStillSourceOf(shot);
    int film, color = -1;
    const struct FM_FilmGrade *grade = NULL;
    if (shot->origin == FM_STILL_RAW_CONVERSION) {
        film = FM_filmConversionId();
        color = FM_FilmIsPreparedLut((unsigned int)film) ? COLOR_ZERO : FM_Xt20Raw_conversionColor();
        grade = FM_FilmXpp_conversionGrade();
    } else {
        uint32_t look_token = 0;
        const unsigned char *record = source->capture_record;
        if (!record)
            record = FM_Xt20Raw_captureRecord(source->request);
        film = film_for_capture(record, &color, 0, &look_token);
        grade = FM_FilmActiveLook_resolve(look_token);
    }
    int user_lut = film >= 0 && FM_FilmIsPreparedLut((unsigned int)film);
    look.derived_key = 0;
#if FILM_TABLES_HAS_PROFILE_PAIR
    if (film >= 0 && !user_lut)
        look.derived_key = derived_key((unsigned int)film, (unsigned int)color);
#endif
    look.built_in = (film >= 0 && !user_lut) ? built_in((unsigned int)film, color) : NULL;
    int card_lut = !user_lut && film >= 0 && FM_CardFilmLut_available && FM_CardFilmLut_available((unsigned int)film);
    int base_lut = !user_lut && (look.built_in != NULL || look.derived_key != 0 || card_lut);
    const struct FM_LookPlan plan = FM_LookPipeline_plan(base_lut, user_lut, 1, grade);
    look.grade = plan.table_look ? grade : NULL;
    if (!base_lut && !user_lut && !look.grade)
        return NULL;
    look.id = (base_lut || user_lut) ? (unsigned int)film : NO_TABLE;
    return &look;
}

static void bind_workspace(void *storage)
{
    workspace = storage;
}

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    return shot->settings != NULL;
}

static bool steep_edge(unsigned int first, unsigned int second)
{
    int luma = (int)((first >> 11) & 1023u) - (int)((second >> 11) & 1023u);
    int cb = (int)(first & 2047u) - (int)(second & 2047u);
    int cr = (int)(first >> 21) - (int)(second >> 21);
    return luma >= 64 || luma <= -64 || cb >= 128 || cb <= -128 || cr >= 128 || cr <= -128;
}

static bool steep_table(const unsigned int *nodes)
{
    /* A sixteen-code change along an edge in at least ten percent of
     * the lower cell corners is too steep for constant-delta spans. */
    const unsigned int side = LUT3D_RGB_MAX, cells = side - 1;
    unsigned int steep = 0;
    for (unsigned int b = 0; b < cells; ++b)
        for (unsigned int g = 0; g < cells; ++g)
            for (unsigned int r = 0; r < cells; ++r) {
                const unsigned int *node = nodes + r + side * (g + side * b);
                if (steep_edge(node[0], node[1]) || steep_edge(node[0], node[side]) ||
                    steep_edge(node[0], node[side * side]))
                    if (++steep * 10 >= cells * cells * cells) return true;
            }
    return false;
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *description,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)state;
    (void)scratch_bytes;
    const struct FilmLook *selected = shot->settings;
    const unsigned int *nodes = selected->built_in;
    FM_XppFilmTable_rows = 0;
    if (!workspace || (description->width & 1u))
        return false;
#if FILM_TABLES_HAS_PROFILE_PAIR
    if (selected->derived_key) {
        nodes = resident_join(selected->derived_key);
        if (!nodes) {
            resident_finish();
            return false;
        }
        for (unsigned int i = 0; i < FM_CARD_FILM_LUT_NODES; ++i)
            workspace->nodes[i] = nodes[i];
        resident_finish();
        nodes = workspace->nodes;
    }
#endif
    if (!nodes && selected->id == NO_TABLE) {
        for (unsigned int i = 0; i < FM_CARD_FILM_LUT_NODES; ++i)
            workspace->nodes[i] = LUT3D_RGB_NODE(128u * 4u, 128u * 8u, 128u * 8u);
        nodes = workspace->nodes;
    }
    if (!nodes) {
        if (!FM_CardFilmLut_copy || !FM_CardFilmLut_copy(selected->id, workspace->nodes))
            return false;
        nodes = workspace->nodes;
    }
    workspace->dither = FM_FilmIsPreparedLut(selected->id);
    if (workspace->dither) {
        unsigned int opacity = FM_LutEngine_opacity();
        if (!opacity && !selected->grade) return false;
        if (opacity < 100u) {
            if (nodes != workspace->nodes) {
                for (unsigned int i = 0; i < FM_CARD_FILM_LUT_NODES; ++i)
                    workspace->nodes[i] = nodes[i];
                nodes = workspace->nodes;
            }
            lut3d_rgb_scale_opacity(workspace->nodes, nodes, FM_CARD_FILM_LUT_NODES, opacity);
        }
    }
    if (selected->grade) {
        if (nodes != workspace->nodes)
            for (unsigned int i = 0; i < FM_CARD_FILM_LUT_NODES; ++i)
                workspace->nodes[i] = nodes[i];
        nodes = workspace->nodes;
        film_derive_then(workspace->nodes, LUT3D_RGB_MAX, FM_Lut3dPreparedKnots, FM_film_look_ycc,
                         (void *)selected->grade);
        workspace->dither = true;       /* a tint's slow slopes would show bands */
    }
    workspace->exact = workspace->dither &&
        (FM_LutEngine_stillMax() || steep_table(nodes));
    if (lut3d_rgb_init(&workspace->lut, nodes, LUT3D_RGB_MAX, FM_Lut3dPreparedKnots, 96u, 192u))
        return false;
    if (workspace->exact)
        for (unsigned int axis = 0; axis < 3; ++axis)
            for (unsigned int code = 240; code < 255; ++code)
                workspace->lut.axis[axis][code] += 4u << 23; /* nearest Q5 in the 15-code top cell */
    return true;
}

static void rows(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)state;
    (void)scratch;
    unsigned int pairs = view->rect.width / 2;
    unsigned int shared = workspace->exact ? 0 : pairs & ~7u;
    for (unsigned int y = 0; y < view->rect.height; ++y) {
        unsigned int *first = (void *)(view->pixels + y * view->stride);
        if (workspace->dither) {
            lut3d_rgb_still_dither(&workspace->lut, first, first + pairs,
                                  view->rect.x / 2u, view->rect.y + y, workspace->exact);
        } else {
            if (shared) lut3d_rgb_delta(&workspace->lut, first, first + shared, LUT3D_ROUND_NEAREST);
            if (shared < pairs)
                lut3d_rgb_exact(&workspace->lut, first + shared, first + pairs, LUT3D_ROUND_NEAREST);
        }
    }
    FM_XppFilmTable_rows += view->rect.height;
}

static const FM_StillStage stages[] = {{.kind = FM_STILL_ROW_LOCAL, .run.rows = rows}};
static const FM_StillPass pass = {
    .stages = stages, .stage_count = 1, .active = active, .prepare = prepare,
};
FM_STILL_PASS(film_table, FILM_SIMS_OWNER, FM_LOOK_FILM_TABLE, .pass = &pass, .latch = latch,
              .table_bytes = sizeof *workspace, .lend_tables = bind_workspace);
