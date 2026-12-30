/* Shared policy API: decomp/mods/lib/metering/include/x70_metering.h.
 * Published contract, 2026-10-20; implemented by the shared metering library.
 * Link "metering". Register before AE begins (FM_BootSettings on X70 and the
 * XPP late-start event on X-Processor Pro).
 */
#ifndef X70_METERING_H
#define X70_METERING_H

#define METERING_GRID_CELLS 256
#define METERING_HIGHLIGHT_JOB_FLAG 0x100U
#define METERING_RAW_HIGHLIGHT_JOB_FLAG 0x200U
#define METERING_JOB_FLAGS 0x300U
#define METERING_POLICY_CAPACITY 8
#define METERING_POLICY_DETAIL_COUNT 8
#define METERING_SAMPLE_REPORT 0U
#define METERING_SAMPLE_CAPTURE 1U

/* Completed unclipped, history-averaged 16x16 log-luma grid, in the job's
 * coordinate frame, in signed centi-EV. baseline is signed16(job.baseline);
 * origin is threshold(2), and stock is the feature stock selected before report
 * adjustment. mode retains the adapter's native photometry enum, plus 0x100
 * for HIGHLIGHT or 0x200 for RAW HIGHLIGHT. An adapter keeps these markers
 * out of stock code and documents its native carrier mode.
 * Pointers are borrowed for this synchronous call on the calculation task.
 */
struct metering_sample {
    const short *luma;
    int baseline,origin,stock;
    unsigned int mode;
    /* Capture supplies a new raw row; report consumes its correction in the
     * report reference frame. reset starts new native history. */
    unsigned int stage;
    int reset;
    int shift; /* Common report-grid shift from retained capture coordinates. */
};
struct metering_result {
    int value; /* Signed centi-EV, saturated to s16 by the shared publisher. */
    float detail[METERING_POLICY_DETAIL_COUNT]; /* Optional recorder diagnostics. */
};
struct metering_policy {
    int priority; /* Unique; higher priorities run first. GR registers at 0. */
    /* Cheap eligibility on the queued mode, before constructing a grid. */
    int (*active)(unsigned int mode);
    /* Return 1 with a replacement, or 0 to decline without changing stock.
     * Check sample->mode explicitly. No writes to the grid or stock state.
     * A result starts zeroed; an accepting policy owns all its diagnostics.
     */
    int (*replace)(const struct metering_sample *,struct metering_result *);
    /* Optional selection marker from live UI state, sampled for each new
     * queued request. Only METERING_JOB_FLAGS bits are retained. */
    unsigned int (*selection_flags)(void);
    /* Optional. 1 while the policy also decides when face detection is on. Stock
     * meters the face then and takes no photometry choice. X-Processor Pro and 4. */
    int (*over_faces)(void);
};
/* Policy descriptors must outlive the build. Registration is initialization
 * only, never concurrent with AE. Returns 1 on success (also for the same
 * pointer again), 0 for invalid/full/duplicate-priority registrations.
 * RAW HIGHLIGHT registers above 0 and declines other photometry modes to retain GR behavior.
 */
int metering_register_policy(const struct metering_policy *policy);
int metering_register_policy_feature(const struct metering_policy *policy, unsigned int feature);
/* The registering mod's feature (lib/features): a hidden feature's policy is
 * never active. */
#ifdef FM_FEATURE_KEY
#define metering_register_policy(policy) metering_register_policy_feature((policy), FM_FEATURE_KEY)
#endif
/* Returns 1 for the first accepting policy, 0 when all decline. A caller
 * must supply a complete grid; the stock hooks never call policies when
 * the unclipped history is incomplete or the header side table overflowed.
 */
int metering_evaluate(const struct metering_sample *sample,struct metering_result *result);
int metering_needs_grid(unsigned int mode);
/* One filter of the completed report's brightness (signed centi-EV, after
 * any policy), called on the calculation task for every 3d01 report, live
 * view included; it returns the value to publish. Register in
 * FM_BootSettings. X70-family transport only. Returns 0 when another filter
 * is registered. */
int metering_register_report_filter(int (*filter)(int value));
unsigned int metering_selection_flags(void);
int metering_over_faces(void);

#endif
