#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
/* The diffusion pass's memory on a body whose arena is taken per run: about
 * 780 KB lent for the run (tables, five cell planes, accumulators) and four
 * planes in the shared arena: lib/mist's plane 2 (blue base) and 6 (clip
 * counts), which the statistics write, in LOW, and planes 3 and 4 (settle
 * only) in HIGH. Nothing is held between shots. */
#include "include/target/fm_still_diffusion_memory.h"
#include "../../include/xpp_still_diffusion.h"
#include "../../include/xpp_still.h"

/* The lent block: the tables, then five of lib/mist's nine cell planes and
 * the accumulators. */
#define MIST_LINE 64u
#define MIST_PLANE_ENTRIES ((XPP_HALATION_CELLS + MIST_LINE / 2 - 1) & ~(MIST_LINE / 2 - 1))
#define MIST_PLANE_BYTES (MIST_PLANE_ENTRIES * 2u)
#define MIST_BLOCK_PLANES 5u
#define MIST_TABLE_BYTES ((sizeof(struct x70_mist_tables) + MIST_LINE - 1u) & ~(MIST_LINE - 1u))
#define MIST_BLOCK_ACCUMULATORS X70_MIST_ACCUMULATORS(XPP_HALATION_COLUMNS)
_Static_assert(FM_STILL_DIFFUSION_BLOCK == MIST_TABLE_BYTES + MIST_BLOCK_PLANES * MIST_PLANE_BYTES +
                   MIST_BLOCK_ACCUMULATORS * 4u, "the memory the feature declares");

_Static_assert(MIST_PLANE_BYTES == XPP_HALATION_PLANE_BYTES, "lib/still-passes/xpp arena layout");
_Static_assert(MIST_PLANE_ENTRIES <= 65535, "lib/mist indexes cells in 16 bits");
XPP_EFFECT_ARENA_SLICE(4u * MIST_PLANE_BYTES);
_Static_assert(X70_MIST_PLANES == 9, "lib/mist's planes: 4 in the arena, 5 in the block");

/* For the checks: the lent memory, 0 between runs; shots that had none. */
void *volatile mist_memory;
volatile unsigned int mist_memory_failed;
static struct x70_mist_shot shot_sums;
static struct x70_mist_workspace workspace;

void FM_StillDiffusionLend(void *memory)
{
    mist_memory = memory;
}

void FM_StillDiffusionChosen(const FM_StillDiffusionLook *look)
{
    (void)look;
}

unsigned int FM_XppDiffusionColumns(void)
{
    return XPP_HALATION_COLUMNS;
}

/* Arena planes (per shot; see Memory above) and the block's planes and accumulators. */
static void bind_planes(void)
{
    unsigned char *own = (unsigned char *)mist_memory + MIST_TABLE_BYTES;
    static const unsigned char in_block[MIST_BLOCK_PLANES] = {0, 1, 5, 7, 8};
    unsigned int k;
    workspace.plane[2] = (unsigned short *)(xpp_effect_arena + XPP_ARENA_LOW);
    workspace.plane[6] = (unsigned short *)(xpp_effect_arena + XPP_ARENA_LOW + MIST_PLANE_BYTES);
    workspace.plane[3] = (unsigned short *)(xpp_effect_arena + XPP_ARENA_HIGH);
    workspace.plane[4] = (unsigned short *)(xpp_effect_arena + XPP_ARENA_HIGH + MIST_PLANE_BYTES);
    for (k = 0; k < MIST_BLOCK_PLANES; ++k)
        workspace.plane[in_block[k]] = (unsigned short *)(own + k * MIST_PLANE_BYTES);
    workspace.cells = MIST_PLANE_ENTRIES;
    workspace.accumulators = (unsigned int *)(own + MIST_BLOCK_PLANES * MIST_PLANE_BYTES);
    workspace.accumulator_capacity = MIST_BLOCK_ACCUMULATORS;
    workspace.shot = &shot_sums;
}

struct x70_mist_tables *FM_XppDiffusionPin(const FM_StillDiffusionLook *look, const struct x70_mist_workspace **work)
{
    struct x70_mist_config config;
    struct x70_mist_tables *tables = mist_memory;
    if (!xpp_effect_arena || !tables) {
        ++mist_memory_failed;
        return NULL;
    }
    if (x70_mist_setting_config((unsigned int)look->type, (unsigned int)look->grade, &config) ||
        x70_mist_prepare(&config, tables))
        return NULL;
    bind_planes();
    *work = &workspace;
    return tables;
}

void FM_XppDiffusionUnpin(void)
{
}
