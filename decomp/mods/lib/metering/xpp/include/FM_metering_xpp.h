#ifndef FM_METERING_XPP_H
#define FM_METERING_XPP_H
#include "FM_metering_history.h"
#include "FM_queue_tags.h"

/* Observation is OFF by default. Enable only in REC. This does not select a
 * photometry policy or alter any stock result, request or exposure setting.
 */
int FM_metering_xpp_record(int enabled);
int FM_metering_xpp_observing(void);
/* REC face-priority gate from the native photometry availability handler.
 * Selectors still delegate all other native availability/dependency checks. */
int FM_metering_xpp_policy_available(void);
/* Consume the exact received message identity once, in its owning context. */
int FM_metering_xpp_take_request(const void *payload, struct FM_queue_tag *tag);
/* Exact queued tag borrowed during capture/processor execution, no fallback.
 * Unknown, stale-lifecycle or different-context scopes leave output unchanged. */
int FM_metering_xpp_capture_request(struct FM_queue_tag *tag);
/* Processor access also checks the current recording lifecycle. */
int FM_metering_xpp_processing_request(struct FM_queue_tag *tag);
/* Borrow the accepted report in ring coordinates for this processor job. */
void FM_metering_xpp_set_preview_brightness(int brightness);
int FM_metering_xpp_preview_brightness(int *brightness);
/* Called synchronously between native capture/processing jobs. Rows retain
 * their native capture coordinates; shift is the common report translation.
 * mode receives the completed row's native photometry choice, not live UI.
 */
int FM_metering_xpp_history(short output[FM_METERING_HISTORY_CELLS],
                            short weight, int shift, unsigned int *mode);
/* The aspect-ratio crop fold (frame.c): recompute the zone shares at the start
 * of a grid read, then fold every cell of that job toward the crop's average. */
void FM_metering_xpp_frame_update(void);
void FM_metering_xpp_frame_cell(short *value, unsigned int cell, int offset);

#endif
