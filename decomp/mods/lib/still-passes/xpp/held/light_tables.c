#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
/* The light pass's tables on a body that holds the effect arena (about 68 KB,
 * target/xpp_still_kept.h): taken when a setting needs them and rebuilt when
 * one changes, on the UI task and never in the shot path, and given back when
 * the glow is OFF (or, when a shot holds them then, after that shot). Where
 * they come from stock's heap and it refuses, shots go without the glow
 * (status 2). */
#include "../include/xpp_still.h"
#include "../include/xpp_still_light.h"
#include "../include/xpp_shuffle.h"
#include "x70_halation_setting.h"
#include "target/xpp_still_kept.h"

XPP_STILL_KEPT(light, struct x70_halo_tables)

volatile unsigned int halation_building, halation_applying, halation_ready;
/* The tables while STRENGTH is not OFF, else 0 (global: read by the checks); halation_table_failed counts
 * heap refusals. */
struct x70_halo_tables *volatile halation_tables;
volatile unsigned int halation_table_failed;

/* ---- Tables: built when a setting changes, never during a shot. ---- */

static unsigned int key_of(int strength, int color, int size)
{
    return (unsigned int)strength | (unsigned int)color << 8 | (unsigned int)size << 12 | 1u << 16;
}

/* The user's settings, and whether they want the glow. */
static FM_StillLightLook chosen;
static int wanted(void) { return chosen.strength > X70_HALO_OFF && chosen.strength < X70_HALO_STRENGTHS; }

static unsigned int key(int strength, int color)
{
    return key_of(strength, color, chosen.size);
}

/* The tables, taken on the first setting that needs them: 0 when a heap refuses. UI task. */
static struct x70_halo_tables *tables_block(void)
{
    if (!halation_tables) {
        struct x70_halo_tables *kept = light_take();
        if (!kept) {
            ++halation_table_failed;
            return 0;
        }
        halation_tables = kept;
        halation_tables->ready = 0;     /* a light whose tables are the same for every look prepares them once */
    }
    return halation_tables;
}

static void release_on_ui(void);
static void prepare_on_ui(void);
/* STRENGTH OFF: the tables are given back, unless a shot holds them (its end posts release_on_ui). Never in the
 * shot window (xpp_heap_wait: deferred to the UI task once it is open). */
static void release(void)
{
    struct x70_halo_tables *kept;
    if (xpp_heap_wait(release_on_ui))
        return;
    halation_building = 1;
    __asm__ volatile("dmb" ::: "memory");
    if (!halation_applying && halation_tables) {
        halation_ready = 0;
        kept = halation_tables;
        halation_tables = 0;
        light_give(kept);
    }
    __asm__ volatile("dmb" ::: "memory");
    halation_building = 0;
    xpp_still_arena_changed();          /* lib/still-passes/xpp holds the effect arena while an arena pass is on */
}

static void build(int strength, int color)
{
    struct x70_halo_tables *tables;
    if (strength <= X70_HALO_OFF || strength >= X70_HALO_STRENGTHS || color < 0 || color >= (int)FM_XPP_LIGHT->colors) {
        release();
        return;
    }
    if (xpp_heap_wait(prepare_on_ui))   /* the shot window: built once it is open */
        return;
    halation_building = 1;
    __asm__ volatile("dmb" ::: "memory");
    if (!halation_applying) {
        halation_ready = 0;
        if ((tables = tables_block()) != 0 &&
            ((FM_XPP_LIGHT->one_table && tables->ready == 1) ||
             !FM_XPP_LIGHT->prepare(tables, (unsigned int)strength, (unsigned int)color, (unsigned int)chosen.size,
                                    FM_HALATION_FRAME_WIDTH)))
            halation_ready = key(strength, color);
    }
    __asm__ volatile("dmb" ::: "memory");
    halation_building = 0;
    xpp_still_arena_changed();
}

static void prepare(void) { build(chosen.strength, chosen.color); }

/* RANDOM EFFECTS (effects-shuffle; UI task, between shots): tables for the look it drew, and the setting's own again
 * (or none, OFF) when it is turned off. Neither touches the saved setting. */
void FM_StillLightNextLook(const struct FM_XppNextLookDrawn *next)
{
    if (!next->look || next->look->halo <= X70_HALO_OFF)
        prepare();
    else if (halation_ready != key(next->look->halo, next->look->halo_color) || halation_building)
        build(next->look->halo, next->look->halo_color);
}

/* A shot held the tables while STRENGTH went OFF: given back on the UI task after it. */
static void release_on_ui(void)
{
    if (xpp_shuffle_enabled())
        return;     /* RANDOM EFFECTS builds and gives back the tables with each draw */
    if (!wanted())
        release();
}

static void prepare_on_ui(void) { prepare(); }

/* The tables are built on the UI task, before the shot that needs them. */
void FM_StillLightChosen(const FM_StillLightLook *look)
{
    chosen = *look;
    xpp_heap_post(prepare_on_ui);
}

/* This chain keeps its own tables. */
void FM_StillLightLend(void *tables)
{
    (void)tables;
}

struct x70_halo_tables *FM_XppLightPin(const FM_StillLightLook *look)
{
    halation_applying = 1;
    __asm__ volatile("dmb" ::: "memory");
    if (halation_building || !halation_tables ||
        halation_ready != key_of(look->strength, look->color, look->size)) {
        if (!halation_building && !FM_StillDrawn())
            (void)xpp_heap_post(prepare_on_ui);
        return NULL;
    }
    return halation_tables;
}

void FM_XppLightUnpin(void)
{
    __asm__ volatile("dmb" ::: "memory");
    halation_applying = 0;
    if (halation_tables && !wanted())
        xpp_heap_post(release_on_ui);
}
