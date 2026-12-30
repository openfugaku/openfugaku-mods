/* The X-Processor Pro film stage: a look on a stock slot.
 *
 * Stock maps each stored film value to a slot (film_slot_for_stored, hooked for every mod by
 * slot.c) and every film table is indexed by that slot. No X-T20 film uses slot 9; the X-H1 2.15 adds exactly one case
 * there, stored 18 -> slot 9, and gives slot 9 its ETERNA rows. A build whose film the
 * look source answers with a look gets slot 9 the same way, so
 * all stock tables stay in range and every other field keeps the stock processing of slot
 * 9. The film's own data then replaces the stock result in the per-build functions:
 *
 *   film_matrix_row_read       RGB matrix (9 x Q10), with stock's row adjustments
 *   film_chroma_base_read      chroma base row (4 x Q10), before stock's COLOR scaling
 *   film_curve_select          tone curve (28 u14 points)
 *   params_tone_fill           live-view tone slots 2 and 3, for films with a curve per channel
 *   still_tone_copy            the same for the still's own slots
 *   film_luma_band_build       luma bands (4 edges, 5 corrections, 5 gains)
 *   film_highlight_family_get  Highlight/Shadow curve family (ETERNA only, as the X-H1)
 *   highlight_shadow_curve_build  a film's own HIGHLIGHT TONE -1 (LEICA X), x100f-212 only
 *
 * The recipe active for a build is latched when the slot is computed, which the stock build
 * does first. Donors keep one latch. X-E3 scopes the recipe to the profile and execution context
 * for each qualified synchronous build, and restores its stock slot before returning.
 *
 * Card films (lib/films' xpp/cards.c) keep the stock slot (XT20_KEEP_SLOT: PROVIA's, since
 * their stored film is PROVIA), as card films on the X70 translate to PROVIA's group, and
 * leave each group their file does not give (XT20_KEEP_*) to the stock result.
 *
 * The look is copied when the slot is computed. Nothing here writes stored state.
 */
#include "x70mod.h"
#include "film_xt20.h"
#include "fm_hook.h"
#include "include/fm_film_xpp_private.h"
#include "fm_film_recipe.h"
#include "fm_film_active_look.h"
#include "fm_film_isp_snapshot.h"

FM_EVENT_DEFINE(FM_FilmXppStillBuilding);
FM_EVENT_DEFINE(FM_FilmXppTableAsked);
FM_EVENT_DEFINE(FM_FilmXppProfileBuilt);

typedef unsigned int stock2(unsigned int, unsigned int);

#ifdef XPP_STILL_PROFILE_SHOT_LINK_OFFSET
extern const char film_still_profile_slot_call[];
extern const volatile unsigned char ui_mode;
#endif

#define FILM_SLOT 9                 /* the X-H1's ETERNA slot; unused by stock shooting films */
#define PROFILE_SLOT 0x52
#ifdef XPP_FILM_PROFILE_SPECIAL       /* a target whose profile moved it (x100f-212: 0x140) */
#define PROFILE_SPECIAL XPP_FILM_PROFILE_SPECIAL
#else
#define PROFILE_SPECIAL 0x144       /* 1: stock's alternative branch, left stock */
#endif

/* Diagnostics, read by the tests. */
volatile unsigned int film_sims_slot_calls;
volatile unsigned int film_sims_applied;      /* builds that substituted data */
/* 0: no added film; the look's own number (FM_FilmLook.active) otherwise. */
volatile unsigned int film_sims_active;

#ifdef XPP_FILM_XE3_PROFILE_OWNERS
#include "fm_xpp_context.h"

extern const volatile unsigned char ui_mode[];
extern unsigned char film_live_profile[];

struct film_profile_owner {
    unsigned char *profile;
    struct FM_xpp_context context;
    unsigned int generation;
    const struct xt20_film_recipe *recipe; /* &look.recipe while a look applies */
    FM_FilmId film;
    FM_FilmLook look;
#ifdef XPP_FILM_RAW_XE3
    int converting;             /* look and film came with the RAW CONVERSION request */
    unsigned int raw_generation;
#endif
    unsigned char slot, stock_slot, bracket_ordinal;
};

enum {
    REC_MODE = 3, PLAY_MODE = 4, FILM_PROFILE_OWNERS = 4, STILL_PROFILE_OFFSET = 0x1674,
    SHOT_DRIVE = 0x350, SHOT_FILM_BRACKET = 5, SHOT_BRACKET_ORDINAL = 0x1868, BRACKET_FRAMES = 3,
    STORED_PROVIA = 0,
};
static X70_SHARED struct film_profile_owner profile_owners[FILM_PROFILE_OWNERS];
static X70_SHARED unsigned int claiming_profile;
X70_SHARED volatile unsigned int film_sims_xe3_profile_scopes, film_sims_xe3_profile_refused;
#ifdef XPP_FILM_CARD_SNAPSHOTS
/* One counter and last applied film per native bracket ordinal, zero for stock. */
X70_SHARED volatile unsigned int film_sims_xe3_bracket_frames[BRACKET_FRAMES];
X70_SHARED volatile unsigned int film_sims_xe3_bracket_identity[BRACKET_FRAMES];
#endif

static struct film_profile_owner *profile_begin(unsigned char *profile, unsigned int ordinal,
                                                unsigned int mode)
{
    struct FM_xpp_context context;
    struct film_profile_owner *free = 0;
    unsigned int i;

    if (*ui_mode != mode || !profile || !FM_xpp_context_current(&context)) return 0;
    if (__atomic_exchange_n(&claiming_profile, 1, __ATOMIC_ACQUIRE)) {
        __atomic_fetch_add(&film_sims_xe3_profile_refused, 1, __ATOMIC_RELAXED);
        return 0;
    }
    for (i = 0; i < FILM_PROFILE_OWNERS; i++) {
        struct film_profile_owner *owner = &profile_owners[i];
        const unsigned char *active = __atomic_load_n(&owner->profile, __ATOMIC_ACQUIRE);
        if (active == profile) {
            free = 0;
            break;
        }
        if (!active && !free) free = owner;
    }
    if (free) {
        /* Reject a reader spanning reuse of this slot, even for the same profile. */
        __atomic_fetch_add(&free->generation, 1, __ATOMIC_ACQ_REL);
        __atomic_store_n(&free->context.thread, context.thread, __ATOMIC_RELAXED);
        __atomic_store_n(&free->context.mode, context.mode, __ATOMIC_RELAXED);
        __atomic_store_n(&free->context.interrupts, context.interrupts, __ATOMIC_RELAXED);
        __atomic_store_n(&free->context.core, context.core, __ATOMIC_RELAXED);
        free->recipe = 0;
#ifdef XPP_FILM_RAW_XE3
        free->converting = 0;
#endif
        free->bracket_ordinal = ordinal;
        __atomic_store_n(&free->profile, profile, __ATOMIC_RELEASE);
        __atomic_fetch_add(&film_sims_xe3_profile_scopes, 1, __ATOMIC_RELAXED);
    } else {
        __atomic_fetch_add(&film_sims_xe3_profile_refused, 1, __ATOMIC_RELAXED);
    }
    __atomic_store_n(&claiming_profile, 0, __ATOMIC_RELEASE);
    return free;
}

static void profile_end(struct film_profile_owner *owner)
{
    unsigned char *profile;

    if (!owner) return;
    profile = __atomic_load_n(&owner->profile, __ATOMIC_RELAXED);
    if (owner->recipe && profile[PROFILE_SLOT] == owner->slot)
        profile[PROFILE_SLOT] = owner->stock_slot;
    __atomic_store_n(&owner->profile, 0, __ATOMIC_RELEASE);
}

/* The synchronous owner alone consumes the recipe, including in an IRQ
 * callback that has no dispatch task ID. Other contexts can inspect only
 * the published identity, which must survive a complete slot lookup. */
static struct film_profile_owner *profile_owner(const unsigned char *profile)
{
    struct FM_xpp_context current;
    unsigned int i;

    if (!profile || !FM_xpp_context_current(&current)) return 0;
    for (i = 0; i < FILM_PROFILE_OWNERS; i++) {
        struct film_profile_owner *owner = &profile_owners[i];
        struct FM_xpp_context context;
        unsigned int generation = __atomic_load_n(&owner->generation, __ATOMIC_ACQUIRE);

        if (__atomic_load_n(&owner->profile, __ATOMIC_ACQUIRE) != profile)
            continue;
        context.thread = __atomic_load_n(&owner->context.thread, __ATOMIC_RELAXED);
        context.mode = __atomic_load_n(&owner->context.mode, __ATOMIC_RELAXED);
        context.interrupts = __atomic_load_n(&owner->context.interrupts, __ATOMIC_RELAXED);
        context.core = __atomic_load_n(&owner->context.core, __ATOMIC_RELAXED);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&owner->generation, __ATOMIC_RELAXED) == generation &&
            __atomic_load_n(&owner->profile, __ATOMIC_RELAXED) == profile &&
            FM_xpp_context_equal(&context, &current))
            return owner;
    }
    return 0;
}

typedef unsigned int live_profile_fn(unsigned int, unsigned int, unsigned int, unsigned int,
                                     unsigned int, unsigned int, unsigned int);

/* The three native REC producers use the same static profile. Wrap their
 * original AAPCS calls so only the duration of a build can own a recipe. */
#define LIVE_PROFILE_CALL(wrapper, site, build, retry_if_refused) \
    extern char site[]; \
    extern live_profile_fn build; \
    static unsigned int wrapper(unsigned int a0, unsigned int a1, unsigned int a2, unsigned int a3, \
                                unsigned int a4, unsigned int a5, unsigned int a6) \
    { \
        struct film_profile_owner *owner = profile_begin(film_live_profile, 0, REC_MODE); \
        unsigned int result = build(a0, a1, a2, a3, a4, a5, a6); \
        profile_end(owner); \
        if (retry_if_refused && !owner && *ui_mode == REC_MODE) \
            FM_FilmXpp_rebuildLive(); \
        return result; \
    } \
    FM_HOOK_BL(site, wrapper)

LIVE_PROFILE_CALL(film_xe3_live_profile, film_live_profile_call, film_build_live_profile, 1);
LIVE_PROFILE_CALL(film_xe3_live_preview_profile, film_live_preview_profile_call, film_build_live_preview_profile, 0);
LIVE_PROFILE_CALL(film_xe3_live_aux_profile, film_live_aux_profile_call, film_build_live_aux_profile, 0);

#ifdef XPP_FILM_RAW_XE3
extern char raw_develop_map_call[], raw_develop_transfer_call[];
extern const unsigned char raw_develop_descriptor[];
extern unsigned int raw_develop_map(unsigned int, unsigned int, unsigned int, unsigned int);
extern unsigned int raw_develop_transfer(const unsigned char *, const unsigned char *,
                                           unsigned int, unsigned int);

/* The playback worker prepares and transfers the native descriptor. The
 * still-profile worker takes its film snapshot exactly once. Both the shot
 * and profile addresses can be reused after cancel, so the UI and the next
 * native mapper invalidate an unclaimed snapshot by advancing the epoch. */
static X70_SHARED struct {
    struct FM_xpp_context producer;
    unsigned int generation;
    const unsigned char *shot;
    int ready;
    FM_FilmId film;
    FM_FilmLook look;
} raw_request;
static X70_SHARED unsigned int raw_generation, raw_request_lock;
X70_SHARED volatile unsigned int film_sims_xe3_raw_prepared, film_sims_xe3_raw_dispatched;
X70_SHARED volatile unsigned int film_sims_xe3_raw_claimed, film_sims_xe3_raw_applied;
X70_SHARED volatile unsigned int film_sims_xe3_raw_identity;

void FM_FilmXpp_conversionChanged(void)
{
    __atomic_fetch_add(&raw_generation, 1, __ATOMIC_ACQ_REL);
}

static int raw_request_current(unsigned int generation)
{
    return generation == __atomic_load_n(&raw_generation, __ATOMIC_ACQUIRE);
}

static unsigned int film_xe3_raw_map(unsigned int a0, unsigned int a1,
                                    unsigned int a2, unsigned int a3)
{
    if (*ui_mode == PLAY_MODE) {
        unsigned int generation = __atomic_add_fetch(&raw_generation, 1, __ATOMIC_ACQ_REL);
        struct FM_xpp_context context;

        if (FM_xpp_context_current(&context) && context.thread && !context.interrupts &&
            !__atomic_exchange_n(&raw_request_lock, 1, __ATOMIC_ACQUIRE)) {
            const FM_FilmDevelopment development = {.purpose = FM_FILM_RAW_CONVERSION, .stored = STORED_PROVIA};
            int added = FM_FilmEngine_ask(&development, &raw_request.film, &raw_request.look) == FM_FILM_ADDED;

            __atomic_store_n(&raw_request.shot, 0, __ATOMIC_RELEASE);
            raw_request.ready = 0;
            if (added && raw_request_current(generation)) {
                raw_request.producer = context;
                raw_request.generation = generation;
                raw_request.ready = 1;
                __atomic_fetch_add(&film_sims_xe3_raw_prepared, 1, __ATOMIC_RELAXED);
            }
            __atomic_store_n(&raw_request_lock, 0, __ATOMIC_RELEASE);
        }
    }
    return raw_develop_map(a0, a1, a2, a3);
}
FM_HOOK_BL(raw_develop_map_call, film_xe3_raw_map);

static unsigned int film_xe3_raw_transfer(const unsigned char *shot, const unsigned char *descriptor,
                                          unsigned int a2, unsigned int a3)
{
    unsigned int generation = __atomic_load_n(&raw_generation, __ATOMIC_ACQUIRE);
    unsigned int result = raw_develop_transfer(shot, descriptor, a2, a3);
    struct FM_xpp_context context;

    if (*ui_mode != PLAY_MODE || !shot || descriptor != raw_develop_descriptor ||
        !FM_xpp_context_current(&context) ||
        __atomic_exchange_n(&raw_request_lock, 1, __ATOMIC_ACQUIRE))
        return result;

    if (raw_request.ready && !raw_request.shot &&
        raw_request.generation == generation && raw_request_current(generation) &&
        FM_xpp_context_equal(&raw_request.producer, &context)) {
        __atomic_store_n(&raw_request.shot, shot, __ATOMIC_RELEASE);
        __atomic_fetch_add(&film_sims_xe3_raw_dispatched, 1, __ATOMIC_RELAXED);
    }
    __atomic_store_n(&raw_request_lock, 0, __ATOMIC_RELEASE);
    return result;
}
FM_HOOK_BL(raw_develop_transfer_call, film_xe3_raw_transfer);

static struct film_profile_owner *raw_profile_begin(const unsigned char *shot, unsigned char *profile)
{
    struct film_profile_owner *owner = 0;

    if (__atomic_load_n(&raw_request.shot, __ATOMIC_ACQUIRE) != shot) return 0;
    if (__atomic_exchange_n(&raw_request_lock, 1, __ATOMIC_ACQUIRE)) {
        /* Refuse an ambiguous handoff so a later reuse cannot claim it. */
        FM_FilmXpp_conversionChanged();
        return 0;
    }
    if (raw_request.shot == shot) {
        __atomic_store_n(&raw_request.shot, 0, __ATOMIC_RELEASE);
        if (raw_request.ready && raw_request_current(raw_request.generation)) {
            owner = profile_begin(profile, 0, PLAY_MODE);
            if (owner) {
                owner->raw_generation = raw_request.generation;
                owner->film = raw_request.film;
                owner->look = raw_request.look;
                owner->converting = 1;
                __atomic_fetch_add(&film_sims_xe3_raw_claimed, 1, __ATOMIC_RELAXED);
            }
        }
        raw_request.ready = 0;
    }
    __atomic_store_n(&raw_request_lock, 0, __ATOMIC_RELEASE);
    return owner;
}
#endif

extern char film_still_profile_call[];
extern unsigned int film_build_still_profile(const unsigned char *, unsigned int,
                                             unsigned int, unsigned char *);

static unsigned int film_xe3_still_profile(const unsigned char *shot, unsigned int a1,
                                          unsigned int a2, unsigned char *record)
{
    struct film_profile_owner *owner = 0;
    unsigned int result;
    if (shot && record) {
        if (*ui_mode == REC_MODE) {
            if (shot[SHOT_DRIVE] != SHOT_FILM_BRACKET) {
                owner = profile_begin(record + STILL_PROFILE_OFFSET, 0, REC_MODE);
            }
#ifdef XPP_FILM_CARD_SNAPSHOTS
            else {
                /* Native brackets reuse the record across the one-based ordinals. */
                unsigned int ordinal = shot[SHOT_BRACKET_ORDINAL] |
                    ((unsigned int)shot[SHOT_BRACKET_ORDINAL + 1] << 8);
                if (ordinal >= 1 && ordinal <= BRACKET_FRAMES)
                    owner = profile_begin(record + STILL_PROFILE_OFFSET, ordinal, REC_MODE);
            }
#endif
        }
#ifdef XPP_FILM_RAW_XE3
        else if (*ui_mode == PLAY_MODE) {
            owner = raw_profile_begin(shot, record + STILL_PROFILE_OFFSET);
        }
#endif
    }
    result = film_build_still_profile(shot, a1, a2, record);
    profile_end(owner);
    return result;
}
FM_HOOK_BL(film_still_profile_call, film_xe3_still_profile);
#else
/* No conversion request outlives its build. */
void FM_FilmXpp_conversionChanged(void) {}

/* The build's latch and the slot its builders use. With the live LUT engine linked, each core latches its own
 * build: a prepared LUT's still and the live view are built on different cores at once. The latch holds the
 * engine's copy of the look, so whoever owns the look may replace it under the builders. */
struct FilmLatch {
    const struct xt20_film_recipe *recipe;      /* &look.recipe while a look applies */
    unsigned int slot;
    FM_FilmId film;                             /* whose copy look is, for a film that is busy */
    bool copied;
    FM_FilmLook look;
    /* The grade this build develops with, a photo's or a conversion's, and how much of it these stages take. */
    const struct FM_FilmGrade *isp_grade;
    struct FM_LookPlan isp_plan;
    unsigned char stock_film;   /* the stored film stock's readers give this build, or FM_FILM_ISP_NO_STOCK_FILM */
};
static struct FilmLatch latches[4];

static unsigned int core(void)
{
    unsigned int mpidr;
    __asm__ volatile ("mrc p15, 0, %0, c0, c0, 5" : "=r" (mpidr));
    return mpidr & 3;
}
#endif

#ifndef XPP_FILM_XE3_PROFILE_OWNERS
static struct FilmLatch *current_latch(void)
{
    return FM_FilmEngine_developsConcurrently() ? &latches[core()] : latches;
}

/* A new build: nothing the latch has of the one before. */
static void begin_build(unsigned int stored)
{
    struct FilmLatch *latch = current_latch();
    latch->isp_grade = 0;
    latch->isp_plan = (struct FM_LookPlan){0, 0, 0};
    latch->stock_film = (unsigned char)stored;
}
#endif

#ifdef XPP_STILL_PROFILE_SHOT_LINK_OFFSET
/* Whether the grade develops here or in the still's table, which starts from the film's own table. */
static void plan_grade(const FM_FilmLook *look, int film, int color, const struct FM_FilmGrade *grade)
{
    struct FM_FilmXppTable table = {false, look && look->prepared};
    struct FM_LookPlan plan;
    if (!grade) return;
    FM_FilmXppTableAsked_emit(&(struct FM_FilmXppTableAsked){film, color, &table});
    plan = FM_LookPipeline_plan(table.film && !table.prepared, table.prepared, 1, grade);
    if (plan.isp_curves || plan.isp_mix) {
        struct FilmLatch *latch = current_latch();
        latch->isp_grade = grade;
        latch->isp_plan = plan;
    }
}
#endif

static const struct xt20_film_recipe *profile_recipe(const unsigned char *profile)
{
#ifdef XPP_FILM_XE3_PROFILE_OWNERS
    struct film_profile_owner *owner = profile_owner(profile);
    if (!owner || !owner->recipe || profile[PROFILE_SLOT] != owner->slot)
        return 0;
    return profile[PROFILE_SPECIAL] == 1 ? 0 : owner->recipe;
#else
    const struct FilmLatch *latch = current_latch();
    const struct xt20_film_recipe *recipe = latch->recipe;
    return recipe && profile[PROFILE_SLOT] == latch->slot && profile[PROFILE_SPECIAL] != 1 ? recipe : 0;
#endif
}

/* The recipe, unless it leaves this group to stock. */
static const struct xt20_film_recipe *replacing(const unsigned char *profile, unsigned int group)
{
    const struct xt20_film_recipe *recipe = profile_recipe(profile);
    return recipe && !(recipe->keep & group) ? recipe : 0;
}

/* film_slot_for_stored(slot, stored), through slot.c: a selected film takes
 * slot 9; a recipe that keeps the stock slot lets stock compute it and then acts on that slot.
 * `look` is the latch's own copy, or 0. */
static int select_look(unsigned int *args, const FM_FilmLook *look)
{
    const struct xt20_film_recipe *recipe = look ? &look->recipe : 0;
    unsigned char *slot = (unsigned char *)args[0];
#ifdef XPP_FILM_XE3_PROFILE_OWNERS
    struct film_profile_owner *owner = profile_owner((const unsigned char *)(args[0] - PROFILE_SLOT));
    if (!owner) return 0;
#else
    struct FilmLatch *latch = current_latch();
#endif
    film_sims_slot_calls++;
    if (!recipe) {
#ifdef XPP_FILM_XE3_PROFILE_OWNERS
        owner->recipe = 0;
#else
        latch->recipe = 0;
#endif
        film_sims_active = 0;
        return 0;
    }
#ifdef XPP_FILM_XE3_PROFILE_OWNERS
    FM_FilmXpp_stockSlot((unsigned int)&owner->stock_slot, args[1]);
#endif
    if (recipe->keep & XT20_KEEP_SLOT) {
        /* A recipe with a base (LEICA X on Classic Chrome) asks stock for the slot of that stored film. */
        args[0] = FM_FilmXpp_stockSlot(args[0], recipe->base ? recipe->base : args[1]);
    } else {
        *slot = FILM_SLOT;
    }
#ifdef XPP_FILM_XE3_PROFILE_OWNERS
    owner->slot = *slot;
    owner->recipe = recipe;
#else
    latch->slot = *slot;
    latch->recipe = recipe;
    /* What stock's readers now give belongs to the recipe's base, or, in the slot that no stock film uses, to none. */
    if (!(recipe->keep & XT20_KEEP_SLOT)) latch->stock_film = FM_FILM_ISP_NO_STOCK_FILM;
    else if (recipe->base) latch->stock_film = recipe->base;
#endif
    film_sims_active = look->active;
    return 1;
}

/* Copy the look of a development into the build's latch; 0 for the camera's own. A film whose look is busy keeps
 * this latch's last copy of it. */
static const FM_FilmLook *latch_look(const FM_FilmDevelopment *development, const unsigned char *profile)
{
#ifdef XPP_FILM_XE3_PROFILE_OWNERS
    struct film_profile_owner *owner = profile_owner(profile);
    FM_FilmAnswer answer;
    if (!owner) return 0;
    answer = FM_FilmEngine_ask(development, &owner->film, &owner->look);
    /* The live service builds again once the film's owner is done. */
    if (answer == FM_FILM_BUSY && development->purpose != FM_FILM_STILL) FM_FilmXpp_rebuildLive();
    return answer == FM_FILM_ADDED ? &owner->look : 0;
#else
    struct FilmLatch *latch = current_latch();
    FM_FilmId film;
    (void)profile;
    FM_FilmAnswer answer = FM_FilmEngine_ask(development, &film, &latch->look);
    if (answer == FM_FILM_BUSY)
        return latch->copied && latch->film == film ? &latch->look : 0;
    if (answer != FM_FILM_ADDED)
        return 0;
    latch->film = film;
    latch->copied = true;
    return &latch->look;
#endif
}

int FM_FilmXpp_selectSlot(unsigned int *args, FM_FilmPurpose purpose)
{
    const FM_FilmLook *look = 0;
    FM_FilmDevelopment development = {.purpose = purpose, .stored = args[1]};
    const unsigned char *profile = (const unsigned char *)(args[0] - PROFILE_SLOT);

#ifndef XPP_FILM_XE3_PROFILE_OWNERS
    begin_build(args[1]);
#else
    struct film_profile_owner *owner = profile_owner(profile);
#ifdef XPP_FILM_RAW_XE3
    if (owner && owner->converting) {
        int applied = select_look(args, args[1] == STORED_PROVIA &&
                                  raw_request_current(owner->raw_generation) ? &owner->look : 0);
        if (applied) {
            __atomic_store_n(&film_sims_xe3_raw_identity, owner->film, __ATOMIC_RELAXED);
            __atomic_fetch_add(&film_sims_xe3_raw_applied, 1, __ATOMIC_RELEASE);
        }
        return applied;
    }
#endif
#ifdef XPP_FILM_CARD_SNAPSHOTS
    if (owner && owner->bracket_ordinal) {
        unsigned int index = owner->bracket_ordinal - 1u;
        int applied;

        /* Native non-PROVIA processing keeps its stock result. */
        development.purpose = FM_FILM_STILL;
        development.bracket = owner->bracket_ordinal;
        applied = select_look(args, args[1] == STORED_PROVIA ? latch_look(&development, profile) : 0);
        __atomic_store_n(&film_sims_xe3_bracket_identity[index], applied ? owner->film : 0, __ATOMIC_RELAXED);
        __atomic_fetch_add(&film_sims_xe3_bracket_frames[index], 1, __ATOMIC_RELEASE);
        return applied;
    }
#endif
#endif
    if (FM_FilmXpp_isConversion(args[-1]))
        development.purpose = FM_FILM_RAW_CONVERSION;
#ifdef XPP_STILL_PROFILE_SHOT_LINK_OFFSET
    else if (args[-1] == (unsigned int)film_still_profile_slot_call + 4 && purpose == FM_FILM_LIVE_VIEW)
        development.purpose = FM_FILM_STILL;
#endif
    look = latch_look(&development, profile);
    if (look && look->prepared)
        args[1] = 0; /* A prepared look keeps PROVIA's native slot. */
#ifdef XPP_STILL_PROFILE_SHOT_LINK_OFFSET
    if (XPP_STILL_MODE_ALLOWED(ui_mode) && args[-1] == (unsigned int)film_still_profile_slot_call + 4) {
        const unsigned char *options = (const void *)args[2];
        const unsigned char *member = *(const unsigned char *const *)(options + XPP_STILL_PROFILE_SHOT_LINK_OFFSET);
        struct FM_FilmXppStillBuilding building = {
            .color = options[XPP_STILL_PROFILE_COLOR_OFFSET],
            .film = look ? (int)current_latch()->film : FM_FILM_XPP_STOCK,
            .grade = FM_FilmActiveLook_snapshot(),
        };
#ifdef XPP_PREPARED_LUT
        if (look && look->prepared) {
            building.color = XPP_PREPARED_LUT_NEUTRAL;
            building.fingerprint = look->fingerprint;
        }
#endif
        plan_grade(look, building.film, (int)building.color, FM_FilmActiveLook_resolve(building.grade));
        if (member) {
            building.shot = member - XPP_STILL_PROFILE_SHOT_MEMBER_OFFSET;
            FM_FilmXppStillBuilding_emit(&building);
        }
    } else if (ui_mode == 4 && purpose != FM_FILM_MOVIE) {
        FM_FilmId film;
        plan_grade(look, FM_FilmConversion_film(&film) ? (int)film : FM_FILM_XPP_STOCK, FM_FILM_XPP_CONVERSION_COLOR,
                   FM_FilmXpp_conversionGrade());
    }
#endif
    return select_look(args, look);
}

unsigned int FM_FilmXpp_bracketSlot(unsigned int out, unsigned int stored, unsigned int ordinal)
{
    unsigned int args[] = {out, stored};
    const FM_FilmDevelopment development = {.purpose = FM_FILM_STILL, .stored = stored, .bracket = ordinal};
#ifndef XPP_FILM_XE3_PROFILE_OWNERS
    /* A bracket frame is its film alone, without the grade of a photo. */
    begin_build(stored);
#endif
    return select_look(args, latch_look(&development, (const unsigned char *)(out - PROFILE_SLOT))) ? args[0] : FM_FilmXpp_stockSlot(out, stored);
}

/* film_matrix_row_read(out, profile): stock first (it picks the row and reads it), then the
 * film's coefficients through the same two adjustments stock makes after reading a row:
 * profile +0x46 == 0x18 makes the first row identity, and +0x67 == 7 with +0x99 set
 * scales every coefficient by a percentage of the step at +0x98 (lib/film-recipe). out is
 * {u8 1, 9 x s16}. The three scale bytes (step, on, own) are consecutive. */
#ifdef XPP_FILM_PROFILE_SCALE_STEP    /* a target whose profile moved them (xt2-441: 0x9a) */
#define SCALE_STEP XPP_FILM_PROFILE_SCALE_STEP
#else
#define SCALE_STEP 0x98
#endif
enum { PROFILE_IDENTITY_ROW = 0x46, PROFILE_SCALE_MODE = 0x67, PROFILE_SCALE_STEP = SCALE_STEP,
       PROFILE_SCALE_ON = SCALE_STEP + 1, PROFILE_SCALE_OWN = SCALE_STEP + 2 };

static unsigned int stock_film_for_profile(const unsigned char *profile)
{
#ifdef XPP_FILM_XE3_PROFILE_OWNERS
    return profile[PROFILE_SLOT];
#else
    (void)profile;
    return current_latch()->stock_film;
#endif
}

/* The recipe that replaces this group: in live view, the film editor's before the selected film's. */
static const struct xt20_film_recipe *active_recipe(const unsigned char *profile, unsigned int group)
{
    if (FM_FilmXpp_isLiveProfile(profile)) {
        const struct xt20_film_recipe *override = FM_FilmIsp_editorOverride(0);
        if (override)
            return (override->keep & group) ? 0 : override;
    }
    return replacing(profile, group);
}

/* The grade over stock's values or the film's, a photo's or the RAW editor's for a conversion, and the parts of it
 * that develop here. Live view has its own (FM_FilmXpp_liveGrade). */
static const struct FM_FilmGrade *build_grade(const unsigned char *profile, struct FM_LookPlan *plan)
{
#ifndef XPP_FILM_XE3_PROFILE_OWNERS
    const struct FilmLatch *latch = current_latch();
    if (FM_FilmXpp_isLiveProfile(profile) || !latch->isp_grade) return 0;
    *plan = latch->isp_plan;
    return latch->isp_grade;
#else
    const struct FM_FilmGrade *grade = FM_FilmXpp_conversionGrade();
    (void)profile;
    if (!grade) return 0;
    *plan = (struct FM_LookPlan){.isp_curves = grade->curves != 0, .isp_mix = grade->mixed != 0};
    return grade;
#endif
}

static int mix_grade(unsigned char *out, const unsigned char *profile)
{
    struct FM_LookPlan plan = {0, 0, 0};
    const struct FM_FilmGrade *grade = build_grade(profile, &plan);
    const struct FM_FilmGrade *live = FM_FilmXpp_liveGrade(profile);
    if (grade && plan.isp_mix) FM_film_matrix_mix((short *)(out + 2), grade->mix);
    if (live && live->mixed) FM_film_matrix_mix((short *)(out + 2), live->mix);
    return 1;
}

void film_matrix_hook_stock(void);
int film_matrix_hook(unsigned int *args)
{
    unsigned char *out = (unsigned char *)args[0];
    const unsigned char *profile = (const unsigned char *)args[1];
    const struct xt20_film_recipe *recipe;

    args[0] = FM_ENTRY_ARGS_STOCK(film_matrix_hook, stock2)(args[0], args[1]);
    if (FM_FilmXpp_isLiveProfile(profile))
        FM_FilmIsp_recordMatrix(stock_film_for_profile(profile), (const short *)(out + 2));
    recipe = active_recipe(profile, XT20_KEEP_MATRIX);
    if (!recipe)
        return mix_grade(out, profile);
    FM_film_matrix_substitute((short *)(out + 2), recipe->matrix, profile[PROFILE_IDENTITY_ROW] == 0x18,
                              FM_film_matrix_scale_percent(profile[PROFILE_SCALE_MODE], profile[PROFILE_SCALE_ON],
                                                           profile[PROFILE_SCALE_STEP], profile[PROFILE_SCALE_OWN]));
    film_sims_applied++;
    return mix_grade(out, profile);
}
FM_HOOK_ENTRY_ARGS(film_matrix_row_read, film_matrix_hook);

#ifdef XPP_FILM_XE3_PROFILE_OWNERS
extern char film_chroma_base_call[];
extern unsigned int film_chroma_base_read(unsigned int, unsigned int);

unsigned int film_xe3_chroma_for_profile(unsigned int out, unsigned int row, const unsigned char *profile)
{
    const struct xt20_film_recipe *recipe;
    if (FM_FilmXpp_isLiveProfile(profile)) {
        unsigned int result = film_chroma_base_read(out, row);
        const long long *vals = (const long long *)out;
        short stock_chroma[4] = { (short)vals[0], (short)vals[3], (short)vals[1], (short)vals[2] };
        FM_FilmIsp_recordChroma(stock_film_for_profile(profile), stock_chroma);
        recipe = active_recipe(profile, XT20_KEEP_CHROMA);
        if (!recipe) return result;
        FM_film_chroma_base((long long *)out, recipe->chroma);
        return result;
    }
    recipe = replacing(profile, XT20_KEEP_CHROMA);
    if (!recipe) return film_chroma_base_read(out, row);
    FM_film_chroma_base((long long *)out, recipe->chroma);
    return out;
}

/* The sole stock chroma base call retains the actual profile in r4 on
 * both selectors. Pass it explicitly while keeping the native row, output
 * and LR. Native post-read COLOR scaling still runs unchanged. */
__attribute__((naked, used)) static void film_xe3_chroma_call(void)
{
    __asm__ volatile ("mov r2, r4\n"
                      "b film_xe3_chroma_for_profile\n");
}
FM_HOOK_BL(film_chroma_base_call, film_xe3_chroma_call);
#else
/* The donor select hook arms its core for the following stock base read. */
static volatile unsigned char chroma_armed[4];
static volatile unsigned char chroma_live[4];
static volatile unsigned char chroma_stock_film[4];
static const struct xt20_film_recipe *volatile chroma_override[4];

void film_chroma_select_hook_stock(void);
int film_chroma_select_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    unsigned int c = core();

    if (FM_FilmXpp_isLiveProfile(profile)) {
        const struct xt20_film_recipe *override = FM_FilmIsp_editorOverride(0);
        chroma_live[c] = 1;
        chroma_stock_film[c] = (unsigned char)stock_film_for_profile(profile);
        chroma_override[c] = override;
        chroma_armed[c] = override ? !(override->keep & XT20_KEEP_CHROMA)
                                   : (replacing(profile, XT20_KEEP_CHROMA) != 0);
    } else {
        chroma_live[c] = 0;
        chroma_override[c] = 0;
        chroma_armed[c] = replacing(profile, XT20_KEEP_CHROMA) != 0;
    }
#ifdef XPP_FILM_PROFILE_COLOR_INDEX_OFFSET
    int film = profile_recipe(profile) ? (int)current_latch()->film : FM_FILM_XPP_STOCK;
    if (ui_mode == 3 && film != FM_FILM_XPP_STOCK)
        FM_FilmLiveDeveloping_emit(&(struct FM_FilmLiveDeveloping){(FM_FilmId)film});
    if (XPP_STILL_MODE_ALLOWED(ui_mode) || ui_mode == 4)
        FM_FilmXppProfileBuilt_emit(&(struct FM_FilmXppProfileBuilt){film, profile[XPP_FILM_PROFILE_COLOR_INDEX_OFFSET]});
#endif
    return 0;
}
FM_HOOK_ENTRY_ARGS(film_chroma_row_select, film_chroma_select_hook);

void film_chroma_hook_stock(void);
int film_chroma_hook(unsigned int *args)
{
    long long *out = (long long *)args[0];
    unsigned int c = core();
    unsigned int live = chroma_live[c];
    unsigned int armed = chroma_armed[c];
    const struct xt20_film_recipe *override = chroma_override[c];
    const struct xt20_film_recipe *recipe = override ? override : current_latch()->recipe;

    chroma_live[c] = 0;
    chroma_armed[c] = 0;
    chroma_override[c] = 0;

    if (live) {
        short stock_chroma[4];
        args[0] = FM_ENTRY_ARGS_STOCK(film_chroma_hook, stock2)(args[0], args[1]);
        stock_chroma[0] = (short)out[0];
        stock_chroma[1] = (short)out[3];
        stock_chroma[2] = (short)out[1];
        stock_chroma[3] = (short)out[2];
        FM_FilmIsp_recordChroma(chroma_stock_film[c], stock_chroma);
        if (!armed || !recipe)
            return 1;
        FM_film_chroma_base(out, recipe->chroma);
        return 1;
    }
    if (!armed || !recipe)
        return 0;
    FM_film_chroma_base(out, recipe->chroma);
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_chroma_base_read, film_chroma_hook);
#endif

/* film_curve_select(profile, points, a, b): stock first, then the film's points. */
enum { TONE_KNOTS = 28 };
typedef unsigned int stock4(unsigned int, unsigned int, unsigned int, unsigned int);

void film_curve_hook_stock(void);
int film_curve_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    unsigned short *points = (unsigned short *)args[1];
    const struct xt20_film_recipe *recipe;

    args[0] = FM_ENTRY_ARGS_STOCK(film_curve_hook, stock4)(args[0], args[1], args[2], args[3]);
    if (FM_FilmXpp_isLiveProfile(profile))
        FM_FilmIsp_recordCurve(stock_film_for_profile(profile), points);
    recipe = active_recipe(profile, XT20_KEEP_CURVE);
    if (recipe)
        FM_film_tone_knots(points, recipe->points, TONE_KNOTS);
    /* The RGB curve here reaches all three slots; the channels' own follow in the still copy. */
    struct FM_LookPlan plan = {0, 0, 0};
    const struct FM_FilmGrade *grade = build_grade(profile, &plan);
    if (grade && plan.isp_curves && (grade->curves & 1u))
        FM_film_tone_transfer(points, TONE_KNOTS, grade->tone[0]);
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_curve_select, film_curve_hook);

/* Films with three curves (Classic Neg., Nostalgic Neg.). Stock copies slot 1's curve to all
 * three tone slots and the scalars, which the channels share as on the X100VI; slots 2 and 3
 * are then replaced. Slot order is R, G, B, as tone-channel-probe measured. Live view and a
 * still's JPEG use separate slots: params_tone_fill fills the live-view ones, still_tone_copy
 * the still's own. */
#define PARAMS_TONE2 0xa8           /* tone slots 2 and 3; slot 1 comes from film_curve_select */
#define PARAMS_TONE3 0xe4
#define STILL_TONE1 0x4a
#define STILL_TONE2 0x86            /* the same in a still's params */
#define STILL_TONE3 0xc2

static const struct xt20_film_recipe *three_curves(const unsigned char *profile)
{
    const struct xt20_film_recipe *recipe = active_recipe(profile, XT20_KEEP_CURVE);

    return recipe && recipe->channels ? recipe : 0;
}

static void fill_slots(const struct xt20_film_recipe *recipe, unsigned short *two, unsigned short *three)
{
    FM_film_tone_knots(two, recipe->points2, TONE_KNOTS);
    FM_film_tone_knots(three, recipe->points3, TONE_KNOTS);
}

/* params_tone_fill(profile, params): the live-view slots. */
#define PARAMS_TONE1 0x6c
void film_tone_fill_hook_stock(void);
int film_tone_fill_hook(unsigned int *args)
{
    const struct FM_FilmGrade *live = FM_FilmXpp_liveGrade((const unsigned char *)args[0]);
    const struct xt20_film_recipe *recipe = three_curves((const unsigned char *)args[0]);

    if (recipe && (recipe->keep & XT20_KEEP_LIVE_CHANNELS)) recipe = 0;
    if (live && !live->curves) live = 0;
    if (!recipe && !live)
        return 0;
    FM_ENTRY_ARGS_STOCK(film_tone_fill_hook, stock4)(args[0], args[1], args[2], args[3]);
    unsigned short *const slots[3] = {(unsigned short *)(args[1] + PARAMS_TONE1),
        (unsigned short *)(args[1] + PARAMS_TONE2), (unsigned short *)(args[1] + PARAMS_TONE3)};
    if (recipe) fill_slots(recipe, slots[1], slots[2]);
    for (unsigned int i = 0; live && i < 3; ++i) {
        if (live->curves & 1u) FM_film_tone_transfer(slots[i], TONE_KNOTS, live->tone[0]);
        if (live->curves & (2u << i)) FM_film_tone_transfer(slots[i], TONE_KNOTS, live->tone[1 + i]);
    }
    return 1;
}
FM_HOOK_ENTRY_ARGS(params_tone_fill, film_tone_fill_hook);

/* still_tone_copy(profile, params): the still's own slots. */
void film_still_tone_hook_stock(void);
int film_still_tone_hook(unsigned int *args)
{
    const struct xt20_film_recipe *recipe = three_curves((const unsigned char *)args[0]);

    struct FM_LookPlan plan = {0, 0, 0};
    const struct FM_FilmGrade *grade = build_grade((const unsigned char *)args[0], &plan);

    if (grade && !plan.isp_curves) grade = 0;
    if (!recipe && !grade)
        return 0;
    FM_ENTRY_ARGS_STOCK(film_still_tone_hook, stock4)(args[0], args[1], args[2], args[3]);
    unsigned short *slots[3] = {(unsigned short *)(args[1] + STILL_TONE1),
        (unsigned short *)(args[1] + STILL_TONE2), (unsigned short *)(args[1] + STILL_TONE3)};
    if (recipe)
        fill_slots(recipe, slots[1], slots[2]);
    for (unsigned int i = 0; grade && i < 3; ++i) {
        if (recipe && i && (grade->curves & 1u))
            FM_film_tone_transfer(slots[i], TONE_KNOTS, grade->tone[0]);
        if (grade->curves & (2u << i))
            FM_film_tone_transfer(slots[i], TONE_KNOTS, grade->tone[1 + i]);
    }
    return 1;
}
FM_HOOK_ENTRY_ARGS(still_tone_copy, film_still_tone_hook);

/* film_luma_band_build(profile, params): stock first, then the film's bands. */
enum { PARAMS_LUMA_ENABLE = 0x05, PARAMS_LUMA_EDGES = 0x60, PARAMS_LUMA_PAIRS = 0x64 };

void film_luma_hook_stock(void);
int film_luma_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    unsigned char *params = (unsigned char *)args[1];
    const struct xt20_film_recipe *recipe;

    args[0] = FM_ENTRY_ARGS_STOCK(film_luma_hook, stock4)(args[0], args[1], args[2], args[3]);
    if (FM_FilmXpp_isLiveProfile(profile)) {
        const unsigned short *pairs = (const unsigned short *)(params + PARAMS_LUMA_PAIRS);
        short corrections[5];
        unsigned short gains[5];
        for (unsigned int i = 0; i < 5u; ++i) {
            corrections[i] = (short)pairs[2 * i];
            gains[i] = pairs[2 * i + 1];
        }
        FM_FilmIsp_recordLuma(stock_film_for_profile(profile), params[PARAMS_LUMA_ENABLE],
                              params + PARAMS_LUMA_EDGES, corrections, gains);
    }
    recipe = active_recipe(profile, XT20_KEEP_LUMA);
    if (!recipe)
        return 1;
    FM_film_luma_bands(params + PARAMS_LUMA_ENABLE, params + PARAMS_LUMA_EDGES,
                       (unsigned short *)(params + PARAMS_LUMA_PAIRS), recipe->luma, recipe->bounds,
                       recipe->corrections, recipe->gains);
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_luma_band_build, film_luma_hook);

#if !defined(XPP_FILM_SIMS_ALLOW) || (XPP_FILM_SIMS_ALLOW & 1u)
/* Only ETERNA (film-sims' film 0) has a Highlight/Shadow family: a target header whose film
 * allow-list leaves it out (XPP_FILM_SIMS_ALLOW) builds without this hook. */
/* film_highlight_family_get(profile, -, family): the X-H1's family for ETERNA. */
void film_family_hook_stock(void);
int film_family_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    unsigned char *family = (unsigned char *)args[2];
    const struct xt20_film_recipe *recipe;

    args[0] = FM_ENTRY_ARGS_STOCK(film_family_hook, stock4)(args[0], args[1], args[2], args[3]);
    recipe = profile_recipe(profile);
    if (recipe && recipe->highlight_family)
        *family = recipe->highlight_family;
    return 1;
}
FM_HOOK_ENTRY_ARGS(film_highlight_family_get, film_family_hook);
#endif  /* XPP_FILM_SIMS_ALLOW: the ETERNA family hook */

#ifdef XPP_FILM_TONE_SHAPE
/* A film that carries HIGHLIGHT TONE -1 itself (keep & XT20_HIGHLIGHT_LOWER: LEICA X, the X70's baked Highlight -1).
 * highlight_shadow_curve_build(profile, enable, out[22]) builds the hardware Highlight/Shadow stage (22 x u16 Q9)
 * for live view and for each still pass; on its merge path (profile +0x8b = 0xfd after it) that is
 * highlight_shadow_curve_merge(family, shadow slider +0x50, highlight slider +0x4f, class, out). Stock first; then,
 * for the latched film's profile, every point is scaled by merge(slider + 1) / merge(slider) at the same family,
 * shadow and class (sliders 0..8 = +4..-4, so Highlight -1 is the next slider up). At whole steps that is exactly
 * stock's curve one step lower; a camera HIGHLIGHT setting stacks on it, and a tone-steps half step keeps its blend
 * scaled by the same ratio. The scene/filter variants and the flat paths are left stock, as is every other film:
 * one byte test and return. No setting, bank or NAND value is touched. */
extern char highlight_shadow_curve_merge[], tone_shape_mode_get[], tone_shape_class_get[];
extern char film_highlight_family_get[];
typedef void merge_fn(unsigned int, unsigned int, unsigned int, unsigned int, unsigned short *);
typedef void tone_get_fn(const unsigned char *, unsigned char *);
typedef void family_get_fn(const unsigned char *, unsigned int, unsigned char *);
typedef unsigned int stock3(unsigned int, unsigned int, unsigned int);
enum { PROFILE_HIGHLIGHT = 0x4f, PROFILE_SHADOW = 0x50, PROFILE_TONE_PATH = 0x8b, TONE_PATH_MERGE = 0xfd,
       TONE_POINTS = 22, TONE_SLIDER_MAX = 8 };
volatile unsigned int film_sims_highlight_builds;     /* diagnostics: builds whose Highlight the film moved */

void film_tone_shape_hook_stock(void);
int film_tone_shape_hook(unsigned int *args)
{
    const unsigned char *profile = (const unsigned char *)args[0];
    unsigned short *out = (unsigned short *)args[2], at[TONE_POINTS], moved[TONE_POINTS];
    const struct xt20_film_recipe *recipe;
    unsigned char mode, cls, family;
    unsigned int slider, shadow;

    args[0] = FM_ENTRY_ARGS_STOCK(film_tone_shape_hook, stock3)(args[0], args[1], args[2]);
    recipe = profile_recipe(profile);
    if (!recipe || !(recipe->keep & XT20_HIGHLIGHT_LOWER) || profile[PROFILE_TONE_PATH] != TONE_PATH_MERGE)
        return 1;
    slider = profile[PROFILE_HIGHLIGHT] + 1u;
    shadow = profile[PROFILE_SHADOW];
    if (slider > TONE_SLIDER_MAX || profile[PROFILE_HIGHLIGHT] > TONE_SLIDER_MAX)
        return 1;
    ((tone_get_fn *)tone_shape_mode_get)(profile, &mode);
    ((tone_get_fn *)tone_shape_class_get)(profile, &cls);
    ((family_get_fn *)film_highlight_family_get)(profile, mode, &family);
    ((merge_fn *)highlight_shadow_curve_merge)(family, shadow, profile[PROFILE_HIGHLIGHT], cls, at);
    ((merge_fn *)highlight_shadow_curve_merge)(family, shadow, slider, cls, moved);
    FM_film_tone_rescale(out, at, moved, TONE_POINTS);
    film_sims_highlight_builds++;
    return 1;
}
FM_HOOK_ENTRY_ARGS(highlight_shadow_curve_build, film_tone_shape_hook);
#endif

bool FM_FilmEngine_developing(const void *build, FM_FilmId *film)
{
#ifdef XPP_FILM_XE3_PROFILE_OWNERS
    (void)build;
    (void)film;
    return false;
#else
    const unsigned char *profile = build;
    const struct FilmLatch *latch = current_latch();
    if (!latch->recipe || (profile && profile[PROFILE_SLOT] != latch->slot))
        return false;
    *film = latch->film;
    return true;
#endif
}

bool FM_FilmXpp_isPrepared(void)
{
#ifdef XPP_FILM_XE3_PROFILE_OWNERS
    return false;
#else
    const struct FilmLatch *latch = current_latch();
    return latch->recipe && latch->look.prepared;
#endif
}
