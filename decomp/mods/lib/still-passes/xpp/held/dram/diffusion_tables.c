#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
/* The diffusion pass's memory on a body that holds the effect arena in unused
 * DRAM: the tables (about 200 KB) are a block of that DRAM, built on the UI
 * task when a setting changes and never in the shot path; lib/mist's plane 2
 * and 6 are the arena's LOW slice, 3 and 4 its HIGH slice, and the other five
 * and the accumulators its wide part. */
#include "include/target/fm_still_diffusion_memory.h"
#include "../../include/xpp_still_diffusion.h"
#include "../../include/xpp_still.h"

extern unsigned char xpp_mist_tables_block[];    /* target symbol: cached DRAM stock never uses */

#define LINE 64u
#define PLANE_ENTRIES ((XPP_HALATION_CELLS + LINE / 2 - 1) & ~(LINE / 2 - 1))
#define PLANE_BYTES (PLANE_ENTRIES * 2u)
_Static_assert(PLANE_BYTES == XPP_HALATION_PLANE_BYTES, "lib/still-passes/xpp arena layout");
_Static_assert(PLANE_ENTRIES <= 65535, "lib/mist indexes cells in 16 bits");
XPP_EFFECT_ARENA_SLICE(4u * PLANE_BYTES);
_Static_assert(X70_MIST_PLANES == 9, "lib/mist's planes: 4 in LOW and HIGH, 5 in WIDE");
#define WIDE_PLANES 5u
#define TABLE_BYTES ((sizeof(struct x70_mist_tables) + LINE - 1u) & ~(LINE - 1u))
#define PLANES_BYTES (WIDE_PLANES * PLANE_BYTES)
#define ACCUMULATORS X70_MIST_ACCUMULATORS(XPP_MIST_COLUMNS)
#ifndef XPP_MIST_TABLES_BLOCK_BYTES
#define XPP_MIST_TABLES_BLOCK_BYTES 0x80000u    /* 0x670000..0x6f0000 on the X100F */
#endif
_Static_assert(TABLE_BYTES <= XPP_MIST_TABLES_BLOCK_BYTES, "mist's tables fit their block");
_Static_assert(PLANES_BYTES + ACCUMULATORS * 4u == XPP_ARENA_WIDE_PART, "lib/still-passes/xpp's wide part is mist's");

volatile unsigned int mist_building, mist_applying, mist_ready;
/* The tables' block while GRADE is not OFF, else 0 (global: read by the checks); mist_memory_failed stays 0 (the
 * block is fixed; the checks read it). */
void *volatile mist_memory;
volatile unsigned int mist_memory_failed;
static struct x70_mist_tables *tables;
static FM_StillDiffusionLook chosen;    /* the user's settings */

static unsigned int key(const FM_StillDiffusionLook *look)
{
    return (unsigned int)look->grade | (unsigned int)look->type << 8 | 1u << 16;
}

/* ---- Memory and tables: on the UI task, never during a shot. ---- */

/* GRADE OFF: the block is given up, unless a shot holds it (its end posts release_on_ui). */
static void after_shot_on_ui(void);
static void release(void)
{
    if (xpp_heap_wait(after_shot_on_ui))  /* never in the shot window */
        return;
    mist_building = 1;
    __asm__ volatile("dmb" ::: "memory");
    if (!mist_applying && mist_memory) {
        mist_ready = 0;
        mist_memory = 0;
        tables = 0;
    }
    __asm__ volatile("dmb" ::: "memory");
    mist_building = 0;
    xpp_still_arena_changed();          /* the arena narrows (or goes) on the UI task */
}

static void prepare(void)
{
    struct x70_mist_config config;
    const FM_StillDiffusionLook look = chosen;
    if (!FM_XppDiffusionOn(&look)) {
        release();
        return;
    }
    if (xpp_heap_wait(after_shot_on_ui))
        return;
    mist_building = 1;
    __asm__ volatile("dmb" ::: "memory");
    if (!mist_applying) {
        mist_ready = 0;
        if (!mist_memory) {
            mist_memory = xpp_mist_tables_block;
            tables = (struct x70_mist_tables *)xpp_mist_tables_block;
        }
        if (mist_memory && !x70_mist_setting_config((unsigned int)look.type, (unsigned int)look.grade, &config) &&
            !x70_mist_prepare(&config, tables))
            mist_ready = key(&look);
    }
    __asm__ volatile("dmb" ::: "memory");
    mist_building = 0;
    xpp_still_arena_changed();          /* the arena widens on the UI task */
}

/* A shot held the block while GRADE went OFF (or changed): given back or rebuilt on the UI task after it. */
static void after_shot_on_ui(void)
{
    if (!FM_XppDiffusionOn(&chosen))
        release();
    else if (mist_ready != key(&chosen))
        prepare();
}

/* The tables are rebuilt on the UI task, before the shot that needs them. */
void FM_StillDiffusionChosen(const FM_StillDiffusionLook *look)
{
    chosen = *look;
    xpp_heap_post(after_shot_on_ui);
}

unsigned int FM_XppDiffusionColumns(void)
{
    return XPP_MIST_COLUMNS;
}

/* ---- The shot: lib/still-passes/xpp's diffusion pass. ---- */

static struct x70_mist_shot shot_sums;
static struct x70_mist_workspace workspace;

/* Arena planes and accumulators (per shot; see Memory above). */
static void bind_workspace(void)
{
    unsigned char *own = xpp_effect_arena + XPP_ARENA_WIDE;
    static const unsigned char in_block[WIDE_PLANES] = {0, 1, 5, 7, 8};
    unsigned int k;
    workspace.plane[2] = (unsigned short *)(xpp_effect_arena + XPP_ARENA_LOW);
    workspace.plane[6] = (unsigned short *)(xpp_effect_arena + XPP_ARENA_LOW + PLANE_BYTES);
    workspace.plane[3] = (unsigned short *)(xpp_effect_arena + XPP_ARENA_HIGH);
    workspace.plane[4] = (unsigned short *)(xpp_effect_arena + XPP_ARENA_HIGH + PLANE_BYTES);
    for (k = 0; k < WIDE_PLANES; ++k)
        workspace.plane[in_block[k]] = (unsigned short *)(own + k * PLANE_BYTES);
    workspace.cells = PLANE_ENTRIES;
    workspace.accumulators = (unsigned int *)(own + PLANES_BYTES);
    workspace.accumulator_capacity = ACCUMULATORS;
    workspace.shot = &shot_sums;
}

void FM_XppDiffusionUnpin(void)
{
    __asm__ volatile("dmb" ::: "memory");
    mist_applying = 0;
    if (mist_memory && (!FM_XppDiffusionOn(&chosen) || mist_ready != key(&chosen)))
        xpp_heap_post(after_shot_on_ui);        /* refused (queue full): deferred, retried on the UI task */
}

struct x70_mist_tables *FM_XppDiffusionPin(const FM_StillDiffusionLook *look, const struct x70_mist_workspace **work)
{
    mist_applying = 1;
    __asm__ volatile("dmb" ::: "memory");
    if (!xpp_effect_arena || xpp_effect_arena_bytes < XPP_EFFECT_ARENA_WIDE_BYTES ||
        mist_building || !mist_memory || mist_ready != key(look))
        return NULL;
    bind_workspace();
    *work = &workspace;
    return tables;
}
