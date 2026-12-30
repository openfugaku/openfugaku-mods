#include "include/fm_film_active_look.h"
#include "x70mod.h"
#include <stddef.h>
#include <stdint.h>


enum {
    COMMIT_SLOTS = 4,
    PREVIEW_SLOTS = 2,
    SLOT_MASK = COMMIT_SLOTS - 1u,
    GEN_MASK = 0x3fffffffu
};

struct active_look_pool {
    struct FM_FilmGrade committed[COMMIT_SLOTS];
    uint32_t slot_token[COMMIT_SLOTS];
    struct FM_FilmGrade preview[PREVIEW_SLOTS];
};

/* Placed by the link: a chosen look always reaches the photo, and a snapshot in flight stays valid. */
static struct active_look_pool look_pool X70_DATA_REGION_LATE(film_active_look);
static uint32_t committed_token;
static uint32_t commit_cursor;
static uint32_t commit_gen;
static const struct FM_FilmGrade *preview_look;
static unsigned int preview_active;
static unsigned int preview_cursor;

static int look_is_neutral(const struct FM_FilmGrade *look)
{
    return !look || (!look->curves && !look->mixed && !look->graded);
}

static uint32_t next_gen(void)
{
    uint32_t gen = (commit_gen + 1u) & GEN_MASK;
    if (!gen)
        gen = 1u;
    commit_gen = gen;
    return gen;
}

void FM_FilmActiveLook_set(const struct FM_FilmGrade *look)
{
    struct active_look_pool *const pool = &look_pool;
    uint32_t slot;
    uint32_t token;

    if (look_is_neutral(look)) {
        __atomic_store_n(&committed_token, 0u, __ATOMIC_RELEASE);
        return;
    }
    slot = commit_cursor & SLOT_MASK;
    commit_cursor = (commit_cursor + 1u) & SLOT_MASK;
    token = (next_gen() << 2) | slot;

    /* Invalidate the ring slot while rewriting so any stale reader sees NULL. */
    __atomic_store_n(&pool->slot_token[slot], 0u, __ATOMIC_RELEASE);
    pool->committed[slot] = *look;
    pool->committed[slot].developed = 0u;
    __atomic_store_n(&pool->slot_token[slot], token, __ATOMIC_RELEASE);
    __atomic_store_n(&committed_token, token, __ATOMIC_RELEASE);
}

void FM_FilmActiveLook_setParams(const struct FM_FilmLookParams *params)
{
    struct active_look_pool *const pool = &look_pool;
    uint32_t slot;
    uint32_t token;

    if (FM_film_look_params_isNeutral(params)) {
        __atomic_store_n(&committed_token, 0u, __ATOMIC_RELEASE);
        return;
    }
    slot = commit_cursor & SLOT_MASK;
    commit_cursor = (commit_cursor + 1u) & SLOT_MASK;
    token = (next_gen() << 2) | slot;

    __atomic_store_n(&pool->slot_token[slot], 0u, __ATOMIC_RELEASE);
    FM_film_look_compile(params, &pool->committed[slot]);
    pool->committed[slot].developed = 0u;
    __atomic_store_n(&pool->slot_token[slot], token, __ATOMIC_RELEASE);
    __atomic_store_n(&committed_token, token, __ATOMIC_RELEASE);
}

void FM_FilmActiveLook_setPreview(const struct FM_FilmGrade *look)
{
    struct active_look_pool *const pool = &look_pool;
    unsigned int slot;

    if (look_is_neutral(look)) {
        __atomic_store_n(&preview_look, (const struct FM_FilmGrade *)NULL, __ATOMIC_RELEASE);
        __atomic_store_n(&preview_active, 1u, __ATOMIC_RELEASE);
        return;
    }
    slot = preview_cursor & 1u;
    preview_cursor = (preview_cursor + 1u) & 1u;
    pool->preview[slot] = *look;
    pool->preview[slot].developed = 0u;
    /* Publish pointer before preview_active so readers never see an uninitialized override. */
    __atomic_store_n(&preview_look, &pool->preview[slot], __ATOMIC_RELEASE);
    __atomic_store_n(&preview_active, 1u, __ATOMIC_RELEASE);
}

void FM_FilmActiveLook_clearPreview(void)
{
    __atomic_store_n(&preview_active, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&preview_look, (const struct FM_FilmGrade *)NULL, __ATOMIC_RELEASE);
}

uint32_t FM_FilmActiveLook_snapshot(void)
{
    return __atomic_load_n(&committed_token, __ATOMIC_ACQUIRE);
}

int FM_FilmActiveLook_isActive(void)
{
    return FM_FilmActiveLook_snapshot() != 0u;
}

const struct FM_FilmGrade *FM_FilmActiveLook_resolve(uint32_t token)
{
    struct active_look_pool *const pool = &look_pool;
    uint32_t slot;

    if (!token)
        return NULL;
    slot = token & SLOT_MASK;
    if (__atomic_load_n(&pool->slot_token[slot], __ATOMIC_ACQUIRE) != token)
        return NULL;
    return &pool->committed[slot];
}

const struct FM_FilmGrade *FM_FilmActiveLook_live(void)
{
    if (__atomic_load_n(&preview_active, __ATOMIC_ACQUIRE))
        return __atomic_load_n(&preview_look, __ATOMIC_ACQUIRE);
    return FM_FilmActiveLook_resolve(FM_FilmActiveLook_snapshot());
}
