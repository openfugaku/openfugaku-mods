/* The hooks of processing.c with curve-channels/curve.c on the X-T30 II's recipes: the arithmetic, and live and still
 * builds kept apart. No firmware or hardware executes in this harness. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "film_xt30ii.h"
#include "fm_film_xp4_private.h"
#include "target/fm_film_look.h"

unsigned char live_profile[0x200];
static unsigned char still_profile[0x200], matrix[20], curve[0xc4], luma[0x80];
static long long chroma[4];
static unsigned int live_stack[2048], still_stack[2048];
static unsigned int selected;
static const unsigned char segments[10] = {3,3,4,5,6,6,6,7,6,6};
int film_slot_hook(unsigned int *args);
int film_matrix_hook(unsigned int *args);
int film_curve_hook(unsigned int *args);
int film_chroma_build_hook(unsigned int *args);
int film_chroma_hook(unsigned int *args);
int film_luma_hook(unsigned int *args);
#define PTR(p) ((unsigned int)(uintptr_t)(p))

volatile int film_lut_selected = -1;
static int live_builds;
const FM_FilmLook *FM_FilmXp4_look(unsigned int stored, FM_FilmPurpose purpose, FM_FilmId *film)
{
    static FM_FilmLook looks[XT30II_FILM_COUNT];        /* one copy per film, as the engine keeps */
    unsigned int index = selected - 0x20;
    (void)purpose;
    if (stored || index >= XT30II_FILM_COUNT) return 0;
    looks[index] = (FM_FilmLook){.recipe = xt30ii_film_recipes[index], .active = (uint8_t)(1 + index)};
    *film = selected;
    return &looks[index];
}
static void live_built(const struct FM_FilmXp4LiveBuilt *event) { live_builds += event->lut_row == -1; }
FM_ON(FM_FilmXp4LiveBuilt, live_built);
FM_EVENT_DEFINE(FM_FilmXp4LiveBuilt);
unsigned int test_stock_film_matrix_hook(unsigned int out, unsigned int profile)
{
    (void)profile;
    memset((void *)(uintptr_t)out, 0x5a, sizeof matrix);
    return 71;
}
unsigned int test_stock_film_curve_hook(unsigned int profile, unsigned int row, unsigned int dr, unsigned int out)
{
    (void)profile; (void)row; (void)dr;
    memset((void *)(uintptr_t)out, 0x5a, sizeof curve);
    memcpy((unsigned char *)(uintptr_t)out + 0xba, segments, 10);
    return 72;
}
unsigned int test_stock_film_luma_hook(unsigned int profile, unsigned int out)
{
    (void)profile;
    memset((void *)(uintptr_t)out, 0x5a, sizeof luma);
    return 73;
}
static void latch(unsigned char *profile, unsigned int key, unsigned int stored)
{
    unsigned int *args = live_stack + 64;
    selected = key;
    profile[0x59] = 1;
    args[0] = PTR(profile + 0x5a); args[1] = stored;
    assert(film_slot_hook(args) == 0);
}
static void curves(unsigned char *profile)
{
    unsigned int *args = live_stack + 64;
    args[0] = PTR(profile); args[1] = args[2] = 0; args[3] = PTR(curve);
    assert(film_curve_hook(args) == 1 && args[0] == 72);
}
int main(void)
{
    unsigned int *args = live_stack + 64, *inner = live_stack;
    unsigned int *other = still_stack + 64, *other_inner = still_stack;
    unsigned short *points = (unsigned short *)curve;
    short *values = (short *)(matrix + 2);
    /* A still latching another film cannot change the live film's three curves. */
    latch(live_profile, 0x20, 0);
    latch(still_profile, 0x21, 0);
    curves(live_profile);
    assert(points[15] == 9437);
    assert(*(unsigned short *)(curve + 0x3e + 30) == 9353);
    assert(*(unsigned short *)(curve + 0x7c + 30) == 9243);
    assert(!memcmp(curve + 0xba, segments, 10));
    curves(still_profile);
    assert(points[15] == 9536);
    assert(!memcmp(curve, curve + 0x3e, 62) && !memcmp(curve, curve + 0x7c, 62));

    args[0] = PTR(matrix); args[1] = PTR(live_profile);
    assert(film_matrix_hook(args) == 1 && args[0] == 71);
    assert(matrix[0] == 1 && values[0] == 1208 && values[1] == 41);
    live_profile[0x4a] = 0x18;
    live_profile[0x6f] = 7; live_profile[0x93] = 1; live_profile[0x92] = 10; live_profile[0x94] = 50;
    args[0] = PTR(matrix);
    film_matrix_hook(args);
    assert(values[0] == 512 && values[1] == 0 && values[2] == 0 && values[3] == -55);
    live_profile[0x4a] = live_profile[0x6f] = 0;

    /* Interleaved still/live chroma reads consume only their enclosing stack's row. */
    args[0] = PTR(live_profile);
    other[0] = PTR(still_profile);
    film_chroma_build_hook(args); film_chroma_build_hook(other);
    other_inner[0] = PTR(chroma);
    assert(film_chroma_hook(other_inner) == 1);
    assert(chroma[0] == 1048 && chroma[1] == -39 && chroma[2] == 199 && chroma[3] == 1537);
    inner[0] = PTR(chroma);
    assert(film_chroma_hook(inner) == 1);
    assert(chroma[0] == 1236 && chroma[1] == 140 && chroma[2] == -90 && chroma[3] == 1361);
    assert(film_chroma_hook(inner) == 0);

    args[0] = PTR(live_profile); args[1] = PTR(luma);
    assert(film_luma_hook(args) == 1 && args[0] == 73);
    assert(luma[4] == 1 && luma[0x5c] == 50 && luma[0x5f] == 250);
    assert(*(short *)(luma + 0x64) == -150 && *(unsigned short *)(luma + 0x66) == 285);
    live_profile[0x79] = 1;
    args[0] = PTR(live_profile); film_luma_hook(args);
    assert(luma[4] == 0x5a && luma[0x5c] == 0x5a);

    live_profile[0x136] = 1;
    curves(live_profile);
    assert(points[15] == 0x5a5a);
    live_profile[0x136] = 0;
    live_profile[0x144] = 7;
    args[0] = PTR(matrix); args[1] = PTR(live_profile); film_matrix_hook(args);
    assert(matrix[0] == 0x5a && values[0] == 0x5a5a);
    live_profile[0x144] = 0;
    /* Stored 2 shares PROVIA's slot but must clear the added-film latch. */
    latch(live_profile, 0x20, 2);
    curves(live_profile);
    assert(points[15] == 0x5a5a);
    curves(still_profile);
    assert(points[15] == 9536);
    assert(live_builds == 2);
    return 0;
}
