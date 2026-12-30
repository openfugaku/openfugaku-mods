#if defined(__arm__) && !defined(__SOFTFP__)
/* Data text (data_text_sources): no VFP or NEON, also where the build's flags vectorize. */
#pragma GCC target ("general-regs-only")
#endif

#include "include/fm_film_isp_snapshot.h"
#include "target/fm_film_look.h"
#include "x70mod.h"
#include <stddef.h>

/* The profile builders record in whatever context builds a profile, so nothing here allocates. */
enum { MATRIX = 1, CHROMA = 2, CURVE = 4, LUMA = 8, ALL = 15 };

static struct FM_FilmIspSnapshot snapshot X70_DATA_REGION_ZERO(film_isp_snapshot);
static unsigned int seen;       /* the groups that belong to snapshot.film_value */

/* A new override goes beside the one a builder may be reading. */
static struct isp_editor_override {
    int preview_with_recipe;
    struct xt20_film_recipe recipe;
} overrides[2] X70_DATA_REGION_ZERO(film_isp_overrides);
static unsigned int override_active;    /* 0: none, else 1 + index */
static unsigned int override_last;

static void zero_bytes(void *ptr, unsigned int bytes)
{
    unsigned char *p = (unsigned char *)ptr;
    for (unsigned int i = 0; i < bytes; ++i)
        p[i] = 0u;
}

int FM_FilmIsp_liveSnapshot(struct FM_FilmIspSnapshot *out)
{
    if (!out)
        return 0;
    if (__atomic_load_n(&seen, __ATOMIC_ACQUIRE) == ALL) {
        *out = snapshot;
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        /* A build that began meanwhile has taken its first group out again. */
        if (__atomic_load_n(&seen, __ATOMIC_RELAXED) == ALL) {
            out->valid = 1u;
            return 1;
        }
    }
    zero_bytes(out, (unsigned int)sizeof *out);
    return 0;
}

/* Before a group is written: 0 when the values are no stock film's. */
static int begin(unsigned int film_value, unsigned int group)
{
    const unsigned int now = __atomic_load_n(&seen, __ATOMIC_RELAXED);
    const int same = film_value == snapshot.film_value;
    __atomic_store_n(&seen, same && film_value != FM_FILM_ISP_NO_STOCK_FILM ? now & ~group : 0u, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    snapshot.film_value = (uint8_t)film_value;
    return film_value != FM_FILM_ISP_NO_STOCK_FILM;
}

static void end(unsigned int group)
{
    __atomic_fetch_or(&seen, group, __ATOMIC_RELEASE);
}

void FM_FilmIsp_recordMatrix(unsigned int film_value, const short matrix[9])
{
    if (!matrix || !begin(film_value, MATRIX))
        return;
    for (unsigned int i = 0; i < 9u; ++i)
        snapshot.matrix[i] = matrix[i];
    end(MATRIX);
}

static short sign_extend_13(short v)
{
    int x = (int)(unsigned short)v & 0x1fff;
    if (x >= 4096)
        x -= 8192;
    return (short)x;
}

void FM_FilmIsp_recordChroma(unsigned int film_value, const short chroma[4])
{
    if (!chroma || !begin(film_value, CHROMA))
        return;
    for (unsigned int i = 0; i < 4u; ++i)
        snapshot.chroma[i] = sign_extend_13(chroma[i]);
    end(CHROMA);
}

void FM_FilmIsp_recordCurve(unsigned int film_value, const unsigned short points[28])
{
    if (!points || !begin(film_value, CURVE))
        return;
    for (unsigned int i = 0; i < 28u; ++i)
        snapshot.points[i] = points[i];
    end(CURVE);
}

void FM_FilmIsp_recordLuma(unsigned int film_value, unsigned int luma_on,
                           const unsigned char bounds[4], const short corrections[5],
                           const unsigned short gains[5])
{
    if (!bounds || !corrections || !gains || !begin(film_value, LUMA))
        return;
    snapshot.luma_on = (uint8_t)(luma_on != 0u);
    for (unsigned int i = 0; i < 4u; ++i)
        snapshot.bounds[i] = bounds[i];
    for (unsigned int i = 0; i < 5u; ++i) {
        snapshot.corrections[i] = corrections[i];
        snapshot.gains[i] = gains[i];
    }
    end(LUMA);
}

void FM_FilmIsp_setEditorOverride(const FM_FilmLook *look, int preview_with_recipe)
{
    if (!look) {
        __atomic_store_n(&override_active, 0u, __ATOMIC_RELEASE);
        return;
    }
    const unsigned int next = override_last ^ 1u;
    overrides[next].preview_with_recipe = preview_with_recipe;
    overrides[next].recipe = look->recipe;
    override_last = next;
    __atomic_store_n(&override_active, next + 1u, __ATOMIC_RELEASE);
}

const struct xt20_film_recipe *FM_FilmIsp_editorOverride(int *preview_with_recipe)
{
    const unsigned int active = __atomic_load_n(&override_active, __ATOMIC_ACQUIRE);

    if (preview_with_recipe)
        *preview_with_recipe = active ? overrides[active - 1u].preview_with_recipe : 0;
    return active ? &overrides[active - 1u].recipe : NULL;
}

void FM_FilmIsp_clearEditorOverride(void)
{
    FM_FilmIsp_setEditorOverride(NULL, 0);
}
