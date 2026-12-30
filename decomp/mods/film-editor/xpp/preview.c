/* X-T20 live-only publication. The native color shadow and the still
 * development path keep their committed film. */
#include "x70mod.h"
#include "fm_event.h"
#include "film_sims.h"
#include "film_body_xt20.h"
#include "film_live_override.h"
#include "xpp_live_color.h"
#include "editor.h"

/* Default REC profile on X-T20 2.11. Captured from native color publication
 * with stock PROVIA, COLOR/HIGHLIGHT/SHADOW 0 and DR100. See README.md. */
const struct film_recipe FM_FilmEditor_provia = {
    .matrix = {1033, -87, 78, -72, 1155, -59, 76, -275, 1223},
    .chroma = {1076, 1399, -42, 111},
    .gains = {256, 256, 256, 256, 256},
    .segments = {2, 2, 3, 4, 5, 5, 5, 6, 6},
    .points = {0, 197, 955, 1138, 1389, 1643, 1901, 2460, 3048, 3573,
               4753, 5527, 6239, 7618, 8648, 9535, 10409, 11109, 11695,
               12297, 12738, 13163, 13986, 14554, 15070, 15576, 16026, 16383},
};

/* The UI is the only writer. The publisher can take at most one snapshot
 * per reserved slot. A concurrent edit defers publication for one service. */
enum { RECIPE_WORDS = sizeof(film_body_recipe) / sizeof(unsigned int) };
union preview_recipe {
    film_body_recipe recipe;
    unsigned int words[RECIPE_WORDS];
};
_Static_assert(sizeof(film_body_recipe) % 4 == 0, "whole publication words");
static X70_SHARED unsigned int sequence;
static X70_SHARED unsigned int staged[RECIPE_WORDS];
static union preview_recipe copies[2];

void FM_FilmEditor_preview(const struct film_recipe *recipe)
{
    union preview_recipe next;
    unsigned int i;
    if (recipe) {
        FM_FilmCard_convert(recipe, &next.recipe);
        __atomic_add_fetch(&sequence, 1, __ATOMIC_ACQ_REL);
        for (i = 0; i < RECIPE_WORDS; ++i)
            __atomic_store_n(&staged[i], next.words[i], __ATOMIC_RELAXED);
        __atomic_add_fetch(&sequence, 1, __ATOMIC_RELEASE);
    }
    (void)film_live_request_refresh();
}

static const void *snapshot(unsigned int slot)
{
    unsigned int i, before = __atomic_load_n(&sequence, __ATOMIC_ACQUIRE);
    if (!before || (before & 1) || slot >= sizeof copies / sizeof copies[0])
        return 0;
    for (i = 0; i < RECIPE_WORDS; ++i)
        copies[slot].words[i] = __atomic_load_n(&staged[i], __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    return before == __atomic_load_n(&sequence, __ATOMIC_RELAXED) ? &copies[slot].recipe : 0;
}

static unsigned int pair(int lo, int hi, unsigned int mask)
{
    return ((unsigned int)lo & mask) | (((unsigned int)hi & mask) << 16);
}

/* The native color-unit descriptor offsets and masks are shared with the RAW
 * View publication policy and live-preview/encode.py. */
static unsigned int word(const void *copy, unsigned int address, unsigned int stock)
{
    const film_body_recipe *r = copy;
    unsigned int offset = address - FILM_LIVE_COLOR_BASE, mask = 0, bits = 0;
    if (offset >= 0x300 && offset < 0x318) {
        unsigned int row = (offset - 0x300) / 8;
        const short *matrix = (r->keep & XT20_KEEP_MATRIX) ? FM_FilmEditor_provia.matrix : r->matrix;
        const short *m = matrix + 3 * row;
        mask = offset & 4 ? 0x1fff : 0x1fff1fff;
        bits = offset & 4 ? pair(m[2], 0, 0x1fff) : pair(m[0], m[1], 0x1fff);
    } else if (offset >= 0x400 && offset < 0x4b4) {
        unsigned int within = (offset - 0x400) % 0x3c;
        unsigned int channel = (offset - 0x400) / 0x3c;
        const unsigned short *points = (r->keep & XT20_KEEP_CURVE) ? FM_FilmEditor_provia.points :
            !r->channels || channel == 0 ? r->points : channel == 1 ? r->points2 : r->points3;
        if (within < 56) {
            points += within / 2;
            mask = 0x3fff3fff;
            bits = pair(points[0], points[1], 0x3fff);
        }
    } else if (offset == 0x504 || offset == 0x508) {
        const short *chroma = (r->keep & XT20_KEEP_CHROMA) ? FM_FilmEditor_provia.chroma : r->chroma;
        mask = 0x1fff1fff;
        bits = offset == 0x504 ? pair(chroma[0], chroma[2], 0x1fff) : pair(chroma[1], chroma[3], 0x1fff);
    } else if (offset == 0x540 && !(r->keep & XT20_KEEP_LUMA)) {
        unsigned int i;
        mask = ~0u;
        for (i = 0; i < 4; ++i) bits |= (unsigned int)r->bounds[i] << (8 * i);
    } else if (offset >= 0x544 && offset <= 0x554 && !(r->keep & XT20_KEEP_LUMA)) {
        unsigned int i = (offset - 0x544) / 4;
        mask = 0x03ff07ff;
        bits = ((unsigned int)r->corrections[i] & 0x7ff) | ((unsigned int)r->gains[i] << 16);
    } else if (offset == 0xa58 || offset == 0xa5c) {
        mask = offset == 0xa58 ? 0x77777777 : 7;
        bits = offset == 0xa58 ? 0x65554322u : 6;
    }
    return (stock & ~mask) | (bits & mask);
}

static void register_preview(void)
{
    static struct film_live_override_state state;
    static const struct film_live_override policy = {
        .priority = 40, .active = FM_FilmEditor_previewAllowed,
        .snapshot = snapshot, .snapshot_word = word,
    };
    (void)film_register_live_override(&policy, &state);
}
FM_ON(FM_BootSettings, register_preview);
