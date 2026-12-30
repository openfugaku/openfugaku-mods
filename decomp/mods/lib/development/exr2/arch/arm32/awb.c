#include "x70mod.h"
#include "control/motion/output_snapshot_state.h"
#include "control/motion/output_config.h"
#include "fm_awb_blend.h"

union AdjustmentInitializationInput;
union AdjustmentInitializationOutput;
struct s54h_ctx;
extern void adjustment_initialize_output_state(const union AdjustmentInitializationInput *,
                                              union AdjustmentInitializationOutput *);
extern void adjustment_publish_output_levels(void);
extern void adjustment_prepare_output_triplets(const struct AdjustmentOutputConfig *,
                                              struct s54h_ctx *);

extern void adjustment_build_output_snapshot(const struct AdjustmentSnapshotInput *,
                                             struct AdjustmentSnapshot *, int);
extern void adjustment_load_output_value_table(const struct AdjustmentOutputConfig *,
                                              const unsigned char **, short *);

static void prepare(const struct AdjustmentSnapshotInput *source,
                    struct AdjustmentSnapshot *request, int lane)
{
    FM_Development_latch(request, lane, source->selection);
    adjustment_build_output_snapshot(source, request, lane);
}
FM_HOOK_CALL(adjustment_initialize_output_state, adjustment_build_output_snapshot, 1, prepare);
FM_HOOK_CALL(adjustment_publish_output_levels, adjustment_build_output_snapshot, 1, prepare);

static void select_curve(const struct AdjustmentOutputConfig *config,
                         const unsigned char **rows, short *positions)
{
    static const unsigned char nodes[8] = {33, 36, 46, 52, 57, 67, 76, 86};
    /* The selector interprets snapshot +0x10 as its flash mode. All three
     * special modes stay native, including subtype 3 on this generation. */
    const struct AdjustmentSnapshot *request = (const struct AdjustmentSnapshot *)config;
    unsigned int flash = config->mode;
    if (config->category == 28 || (flash >= 1 && flash <= 3) ||
        !FM_Development_blend(request, request->flags, rows, (unsigned short *)positions, nodes))
        adjustment_load_output_value_table(config, rows, positions);
}
FM_HOOK_CALL(adjustment_prepare_output_triplets, adjustment_load_output_value_table, 1, select_curve);
