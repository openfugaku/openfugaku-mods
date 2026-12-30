/* Replace only encoded matrix and tone points in the owned REC publication. */
#pragma GCC target("general-regs-only")
#if XPP_PREPARED_LUT && XPP_THUMB_MODS
#pragma no_long_calls
#endif
#include "fm_event.h"
#include "fm_film_live_recipe.h"
#include "xpp_live_color.h"
#include "film_live_override.h"
#include "live.h"

#ifdef XPP_PREPARED_LUT
enum { LIVE_MATRIX = 0x300, TONE_FIRST = 0x400, TONE_STRIDE = 0x3c, TONE_POINTS_BYTES = 56 };
struct LutSnapshot {
    struct FM_FilmLiveRecipe recipe;
#ifdef XPP_PREPARED_LUT
    unsigned int neutral_state;
#endif
};
static struct LutSnapshot snapshots[2];
static struct film_live_override_state policy_state;

#ifdef XPP_PREPARED_LUT
#include <string.h>

extern const volatile unsigned int kernel_tick_count;
enum { NEUTRAL_WRITING = 1, NEUTRAL_ENABLED = 2, NEUTRAL_GENERATION = 4 };
union NeutralWords {
    struct FM_LutLiveBase base;
    unsigned int words[sizeof(struct FM_LutLiveBase) / sizeof(unsigned int)];
};
static union NeutralWords neutral;
static unsigned int neutral_state, neutral_revision;
static unsigned int completed_lock, completed_state, completed_tick;

static unsigned int read_neutral(union NeutralWords *copy, unsigned int *revision)
{
    unsigned int state = __atomic_load_n(&neutral_state, __ATOMIC_ACQUIRE);
    if (!(state & NEUTRAL_ENABLED)) return 0;
    *revision = __atomic_load_n(&neutral_revision, __ATOMIC_RELAXED);
    for (unsigned int i = 0; i < sizeof copy->words / sizeof *copy->words; ++i)
        copy->words[i] = __atomic_load_n(&neutral.words[i], __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    return state == __atomic_load_n(&neutral_state, __ATOMIC_RELAXED) ? state : 0;
}

unsigned int FM_LutsProvider_matchingNeutral(const struct FM_LutLiveBase *base)
{
    union NeutralWords current;
    unsigned int revision;
    return read_neutral(&current, &revision) && !memcmp(&current.base, base, sizeof *base)
        ? revision : 0;
}

void FM_Lv3dProduct_neutral(const unsigned int *request)
{
    unsigned int state = __atomic_load_n(&neutral_state, __ATOMIC_ACQUIRE);
    unsigned int wanted = __atomic_load_n(request, __ATOMIC_ACQUIRE);
    if (!wanted) return;
    if ((state & NEUTRAL_ENABLED) && __atomic_load_n(&neutral_revision, __ATOMIC_RELAXED) == wanted) {
        /* Asked again: the native publication has not followed yet. */
        if (__atomic_load_n(&completed_state, __ATOMIC_ACQUIRE) != state) FM_LutLive_refresh();
        return;
    }
    union NeutralWords copy;
    if (!FM_LutEngine_neutralSnapshot(wanted, &copy.base)) return;
    unsigned int generation = (state & ~(NEUTRAL_ENABLED | NEUTRAL_WRITING)) + NEUTRAL_GENERATION;
    if (!__atomic_compare_exchange_n(&neutral_state, &state, generation | NEUTRAL_WRITING,
                                     0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return;
    for (unsigned int i = 0; i < sizeof copy.words / sizeof *copy.words; ++i)
        __atomic_store_n(&neutral.words[i], copy.words[i], __ATOMIC_RELAXED);
    __atomic_store_n(&neutral_revision, wanted, __ATOMIC_RELAXED);
    state = generation | NEUTRAL_WRITING;
    if (__atomic_compare_exchange_n(&neutral_state, &state, generation | NEUTRAL_ENABLED,
                                    0, __ATOMIC_RELEASE, __ATOMIC_RELAXED))
        FM_LutLive_refresh();
}

int FM_Lv3dProduct_suspend(void)
{
    unsigned int old = __atomic_load_n(&neutral_state, __ATOMIC_ACQUIRE);
    unsigned int next;
    do {
        next = (old & ~(NEUTRAL_ENABLED | NEUTRAL_WRITING)) + NEUTRAL_GENERATION;
    } while (!__atomic_compare_exchange_n(&neutral_state, &old, next, 0,
                                          __ATOMIC_ACQ_REL, __ATOMIC_RELAXED));
    return !!(old & (NEUTRAL_ENABLED | NEUTRAL_WRITING));
}

int FM_Lv3dProduct_restore(unsigned int *ticket)
{
    return film_live_request_tracked_refresh(ticket);
}

int FM_Lv3dProduct_restored(unsigned int ticket, unsigned int *tick)
{
    return film_live_refresh_ready(ticket, tick);
}

unsigned int FM_Lv3dProduct_publication(unsigned int *tick)
{
    unsigned int state = __atomic_load_n(&completed_state, __ATOMIC_ACQUIRE);
    unsigned int revision = __atomic_load_n(&neutral_revision, __ATOMIC_RELAXED);
    *tick = __atomic_load_n(&completed_tick, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    return state && state == __atomic_load_n(&neutral_state, __ATOMIC_RELAXED) ? revision : 0;
}

static int published(const void *snapshot)
{
    const struct LutSnapshot *values = snapshot;
    unsigned int state = values->neutral_state;
    if (!state || __atomic_load_n(&completed_state, __ATOMIC_ACQUIRE) == state) return 1;
    if (!__sync_bool_compare_and_swap(&completed_lock, 0, 1)) return 0;
    if (state == __atomic_load_n(&neutral_state, __ATOMIC_ACQUIRE) &&
        state != __atomic_load_n(&completed_state, __ATOMIC_RELAXED)) {
        __atomic_store_n(&completed_tick, kernel_tick_count, __ATOMIC_RELAXED);
        __atomic_store_n(&completed_state, state, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&completed_lock, 0, __ATOMIC_RELEASE);
    return 1;
}
#endif

static int active(void)
{
    return FM_LutEngine_liveSnapshot(0);
}

static const void *snapshot(unsigned int slot)
{
    struct LutSnapshot *values = &snapshots[slot];
#ifdef XPP_PREPARED_LUT
    unsigned int revision, product = FM_Lv3dProduct_request(&revision, 0);
    union NeutralWords copy;
    values->neutral_state = (product && !(product & 0x00080000u)) ? read_neutral(&copy, &revision) : 0;
    if (values->neutral_state) {
        memcpy(values->recipe.matrix, copy.base.matrix, sizeof copy.base.matrix);
        memcpy(values->recipe.points, copy.base.points, sizeof copy.base.points);
        return values;
    }
#endif
    return FM_LutEngine_liveSnapshot(&values->recipe) ? values : 0;
}

static unsigned int word(const void *snapshot, unsigned int address, unsigned int stock)
{
    const struct FM_FilmLiveRecipe *values = &((const struct LutSnapshot *)snapshot)->recipe;
    const unsigned int offset = address - FILM_LIVE_COLOR_BASE;
    unsigned int encoded, mask;
    if (offset - LIVE_MATRIX < 24) {
        unsigned int index = (offset - LIVE_MATRIX) / 8 * 3;
        encoded = (unsigned short)values->matrix[index + (offset & 4 ? 2 : 0)] & 0x1fffu;
        mask = 0x1fffu;
        if (!(offset & 4)) {
            encoded |= ((unsigned short)values->matrix[index + 1] & 0x1fffu) << 16;
            mask |= 0x1fff0000u;
        }
    } else {
        unsigned int tone_offset = offset - TONE_FIRST;
        if (tone_offset >= 3 * TONE_STRIDE) return stock;
        unsigned int slot = tone_offset / TONE_STRIDE;
        unsigned int within = tone_offset % TONE_STRIDE;
        if (within >= TONE_POINTS_BYTES) return stock;
        unsigned int index = within / 2;
        encoded = values->points[slot][index] | (unsigned int)values->points[slot][index + 1] << 16;
        mask = 0x3fff3fffu;
    }
    return (stock & ~mask) | encoded;
}

static void register_policy(void)
{
    static const struct film_live_override policy = {
        .priority = 20, .active = active, .snapshot = snapshot, .snapshot_word = word,
#ifdef XPP_PREPARED_LUT
        .snapshot_published = published,
#endif
    };
    (void)film_register_live_override(&policy, &policy_state);
}
FM_ON(FM_BootSettings, register_policy);

void FM_LutLive_refresh(void)
{
    (void)film_live_request_refresh();
}
#endif
