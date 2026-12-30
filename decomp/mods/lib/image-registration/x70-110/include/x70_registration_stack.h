#ifndef X70_REGISTRATION_STACK_H
#define X70_REGISTRATION_STACK_H
#include "x70_image_registration.h"

/* Application gates after the native fit. Coordinates remain in the full
 * image plane. No matcher or replacement affine solver is implemented here. */
struct x70_registration_stack_policy {
    unsigned int minimum_pairs, residual_q3, minimum_inlier_percent;
    unsigned int minimum_cells, minimum_span_percent, border;
};
struct x70_registration_stack_quality {
    unsigned int pairs, inliers, cells, quadrants, span_x, span_y;
};
int x70_registration_stack_validate(const unsigned int *reference,
    const unsigned int *frame, unsigned int count, unsigned int width, unsigned int height,
    const struct x70_registration_affine_result *,
    const struct x70_registration_stack_policy *, struct x70_registration_stack_quality *);

enum x70_registration_stack_phase {
    X70_STACK_IDLE, X70_STACK_DETECT, X70_STACK_REFERENCE_PYRAMID,
    X70_STACK_FRAME_PYRAMID, X70_STACK_MATCH, X70_STACK_FIT,
    X70_STACK_WARP, X70_STACK_COMPLETE, X70_STACK_FAILED
};
struct x70_registration_stack_workspace {
    unsigned int reference_raw[512 * 2], frame_raw[512 * 2];
    unsigned int reference[512], frame[512];
    unsigned char affine[X70_REGISTRATION_AFFINE_WORKSPACE_BYTES];
};
struct x70_registration_stack_report {
    unsigned int generation, phase, retained, operation;
    int status, cancel_status;
    struct x70_registration_stack_quality quality;
    struct x70_registration_affine_result fit;
};
/* Called in the initiating task between polls. Zero yields and continues;
 * a negative result requests cancellation. It must not migrate task/core.
 * The owner supplies its deadline/cancellation policy. */
typedef int (*x70_registration_stack_wait)(void *context);
struct x70_registration_stack_request {
    unsigned int generation;
    struct x70_registration_raster reference, frame;
    /* Scratch holds BOTH native pyramids, then becomes warp output. The
     * caller restores its fixed border from the reference after completion. */
    struct x70_registration_raster output;
    struct x70_registration_detection_options detection;
    struct x70_registration_matching_options matching;
    struct x70_registration_reduction_options first, later;
    struct x70_registration_affine_options affine;
    struct x70_registration_stack_policy policy;
    struct x70_registration_stack_workspace *workspace;
    x70_registration_stack_wait wait;
    void *context;
};
/* Synchronous native detect/reduce/match/fit/warp, with all waits in the
 * caller's task. output is overwritten by pyramids before the warp, so the
 * reference border is restored by the caller after completion. On rejection
 * output is not an image. A retained report prohibits freeing ANY submitted
 * allocation or workspace; retry drain in this same task before returning.
 * Initialize the report to zero before its first call. The caller serializes
 * access to its request, report and coherent workspace. */
int x70_registration_stack_align(const struct x70_registration_stack_request *,
    struct x70_registration_stack_report *);
int x70_registration_stack_drain(struct x70_registration_stack_report *);
#endif
