#ifndef FM_CAPTURE_PROGRESS_H
#define FM_CAPTURE_PROGRESS_H

/* Optional CPU0 observations. No calls or argument evaluation without
 * the recorder. The worker never writes the display or the journal. */
#if FM_CAPTURE_PROGRESS
enum FM_CapturePhase {
    FM_PHASE_PREPARE, FM_PHASE_CACHE, FM_PHASE_SUBMIT, FM_PHASE_ROWS,
    FM_PHASE_PUBLISH_WAIT, FM_PHASE_SETTLE, FM_PHASE_CANCEL, FM_PHASE_LOCAL_ROWS,
    FM_PHASE_CLEAN, FM_PHASE_FINISH
};
enum FM_CaptureBoundary {
    FM_CAPTURE_INITIAL_CACHE = 34, FM_CAPTURE_DISPATCH, FM_CAPTURE_PASS_DONE,
    FM_CAPTURE_CHAIN_DONE
};
struct x70_plane_bands;
void FM_CaptureBoundaryReached(unsigned stage);
void FM_CapturePassProgress(unsigned order, enum FM_CapturePhase phase, unsigned value);
void FM_CaptureBandProgress(const struct x70_plane_bands *bands, enum FM_CapturePhase phase);
#else
#define FM_CaptureBoundaryReached(stage) ((void)0)
#define FM_CapturePassProgress(order, phase, value) ((void)0)
#define FM_CaptureBandProgress(bands, phase) ((void)0)
#endif
#endif
