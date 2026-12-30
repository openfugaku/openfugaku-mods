#ifndef FM_FOCUS_SCAN_H
#define FM_FOCUS_SCAN_H

#include "fm_event.h"

/* Steer the contrast scan of single autofocus: the lens sweeps a range while the sensor measures contrast, and the
 * body focuses on the best position. The events run where stock did the work they name, and without a subscriber
 * stock's behavior is unchanged. Positions are in the lens's own units. */

/* A half-press begins; no measurement of it exists yet. */
FM_NOTICE_EVENT(FM_FocusScanReset, FM_EVENT_TASK, "autofocus task", 0, 0);

/* The body has planned a scan, or found nothing to scan. */
FM_NOTICE_EVENT(FM_FocusScanPlanned, FM_EVENT_TASK, "autofocus task", 0, 0);

struct FM_FocusScanPlan {
    int idle;                   /* 1: there is no scan */
    int start, end;
};
void FM_FocusScan_plan(struct FM_FocusScanPlan *plan);
void FM_FocusScan_setRange(int start, int end);
void FM_FocusScan_setDescending(int descending);

/* Contrast measured at one lens position. The planes are the body's own copy, which it reads after the event: a
 * handler can correct them. A cell of FM_FOCUS_SCAN_SATURATED holds no measurement. */
#define FM_FOCUS_SCAN_CELLS 8
#define FM_FOCUS_SCAN_SATURATED 0xffffffffU
#define FM_FOCUS_SCAN_LUMA_BINS 256
struct FM_FocusScanSampled {
    int position;
    int width, height;          /* the cells in use, at most FM_FOCUS_SCAN_CELLS each way */
    unsigned int (*first)[FM_FOCUS_SCAN_CELLS];     /* contrast per cell, by row */
    unsigned int (*energy)[FM_FOCUS_SCAN_CELLS];    /* squared contrast per cell, by row */
    const unsigned char *in_area;                   /* 1 per cell of the focus area, FM_FOCUS_SCAN_CELLS a row */
    const unsigned int *luma;   /* the exposure's histogram, FM_FOCUS_SCAN_LUMA_BINS bins of half its encoded luma */
};
FM_EVENT(FM_FocusScanSampled, FM_EVENT_TASK, "capture statistics", 0, 0);

/* The scan asks whether to stop here. *stop holds the body's answer. */
struct FM_FocusScanStopAsked {
    int *stop;
};
FM_EVENT(FM_FocusScanStopAsked, FM_EVENT_TASK, "autofocus task", 0, 0);

/* The body starts to compute the best position of a finished scan. Set *hear to be asked for it below. */
struct FM_FocusScanFitStarting {
    int is_scan;                /* 1: for this scan; 0: for another user of the calculation */
    int *hear;
};
FM_EVENT(FM_FocusScanFitStarting, FM_EVENT_TASK, "autofocus task", 0, 0);

/* The body has computed it: answer with a position to replace it before stock decides whether to scan again. */
struct FM_FocusScanFitted {
    unsigned int status;        /* the body's own status, 0 for a usable position */
    unsigned int point, points; /* the scan point chosen; one of `points` and above is no point */
    int position;
    int *answer;
    int *answered;
};
FM_EVENT(FM_FocusScanFitted, FM_EVENT_TASK, "autofocus calculation", 0, 0);

/* The body is about to report where the half-press focused. Answer to report a position of the scan, or the target of
 * an earlier phase measurement (fm_focus_af.h). */
enum FM_FocusScanReport { FM_FOCUS_REPORT_STOCK, FM_FOCUS_REPORT_SCANNED, FM_FOCUS_REPORT_MEASURED };
struct FM_FocusScanAnswer {
    enum FM_FocusScanReport report;
    int position;
    int target_frame;           /* a measured target's frame */
    int frame;                  /* a measured target's approach: the measurement's own frame */
};
struct FM_FocusScanReporting {
    struct FM_FocusScanAnswer *answer;
};
FM_EVENT(FM_FocusScanReporting, FM_EVENT_TASK, "autofocus task", 0, 0);

/* The report has been made. */
FM_NOTICE_EVENT(FM_FocusScanReported, FM_EVENT_TASK, "autofocus task", 0, 0);

#endif
