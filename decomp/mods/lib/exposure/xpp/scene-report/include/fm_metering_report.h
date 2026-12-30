#ifndef FM_METERING_REPORT_H
#define FM_METERING_REPORT_H

#include "fm_event.h"

/* One completed scene report in REC, at stock's metering_adjust_scene_report
 * call sites. The report is the native object stock copies to the shooting
 * program packet after the call returns: a subscriber may replace its words
 * (primary +0x16..+0x1e, +0x240 and the chosen feature word, see
 * FM_meteringReport_feature). Subscribers run inline on stock's metering task,
 * in link order, possibly on both cores at once: each keeps its own bounded,
 * non-blocking guard. No allocation, wait or stock call is permitted here. */
struct FM_MeteringSceneReport {
    const unsigned char *job;
    void *input;
    void *report;
};
FM_EVENT(FM_MeteringSceneReport, FM_EVENT_TASK, "stock metering task", 0, 0);

/* The policy adapter's turn at the live processor's call site: a subscriber
 * that adjusts the report sets *handled and runs stock's adjustment itself;
 * otherwise the call site runs stock's adjustment. */
struct FM_MeteringSceneAdjust {
    const unsigned char *job;
    void *input;
    void *report;
    int *handled;
};
FM_EVENT(FM_MeteringSceneAdjust, FM_EVENT_TASK, "stock metering task", 0, 0);

/* The report word stock reads as the chosen feature (+0x0a or +0x244). */
unsigned int FM_meteringReport_feature(const unsigned char *job);

/* Replaces every primary word of a completed report with value. */
void FM_meteringReport_replace(const struct FM_MeteringSceneReport *scene, int value);

/* The capture meter path's site (metering/xpp-report/call2): stock's
 * adjustment, then the event. */
void FM_meteringReport_capture(const unsigned char *job, void *input, void *report);

#endif
