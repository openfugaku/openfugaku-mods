/* X-Processor 4 upkeep for HIGHLIGHT (X-Pro3 2.00 first), on one periodic stock timer.
 *
 * - Recording retry. ../selection.c turns observation on once, at late start, and only in REC. If the
 *   late start ran in another mode (power-on into PLAY or a menu), that one try failed and
 *   HIGHLIGHT stayed on stock MULTI until the next power cycle. Retry in REC until it succeeds.
 * - Debug builds only (X70MOD_DEBUG): FUJIMOD/HLMETER.TXT. Leaving REC (PLAY, MENU, power-off path)
 *   writes the transport and policy counters, so a camera test shows which stage stopped:
 *   selection, queue tags, capture, processor copy or report. Written only when a counter changed
 *   since the last file. A release writes no file: the counters stay in RAM.
 *
 * Neither touches a stock request, report or setting. */
#include "x70mod.h"
#include "fm_event.h"
#include "x70_lifetime.h"
#include "FM_metering_xpp.h"
#include "../../../include/fm_exposure_added_photometry.h"
#include "../../../include/target/fm_added_photometry_xpp.h"

#define TICK_MS 1000u

extern const volatile unsigned char ui_mode[];
extern volatile int highlight_xpp_policy_status;

X70_SHARED volatile int highlight_xp4_record_retries;
X70_SHARED static struct x70_timer timer;

#ifdef X70MOD_DEBUG
#include "fm_cardio.h"

#define FOLDER "FUJIMOD"
#define NAME "HLMETER.TXT"

extern volatile int highlight_xpp_status;
extern volatile unsigned int FM_metering_xpp_tags_sent, FM_metering_xpp_tags_received;
extern volatile unsigned int FM_metering_xpp_tag_losses;
extern volatile unsigned int FM_metering_xpp_send_cores[5], FM_metering_xpp_send_unknown;
extern volatile unsigned int FM_metering_xpp_jobs_started, FM_metering_xpp_jobs_completed;
extern volatile unsigned int FM_metering_xpp_cells_seen, FM_metering_xpp_retained_jobs;
extern volatile unsigned int FM_metering_xpp_capture_tagged, FM_metering_xpp_capture_flags;
extern volatile unsigned int FM_metering_xpp_process_started, FM_metering_xpp_process_completed;
extern volatile unsigned int FM_metering_xpp_process_tagged, FM_metering_xpp_process_flags;
extern volatile unsigned int FM_metering_xpp_process_copy_calls;
extern volatile unsigned int FM_metering_xpp_process_copy_scoped;
extern volatile unsigned int FM_metering_xpp_process_copy_accepted;
extern volatile unsigned int FM_metering_xpp_preview_complete_windows;
extern volatile int FM_metering_xpp_preview_normalization;
extern volatile unsigned int FM_metering_xpp_reports, FM_metering_xpp_report_replacements;
extern volatile int FM_metering_xpp_report_stock, FM_metering_xpp_report_value;
extern volatile int FM_metering_xpp_report_baseline, FM_metering_xpp_report_origin;
extern volatile int FM_metering_xpp_report_shift, FM_metering_xpp_report_mode;
extern volatile int FM_metering_xpp_report_published, FM_metering_xpp_report_copy;

X70_SHARED volatile int highlight_xp4_report_result = -2;
X70_SHARED static struct FM_CardioJob job;
static unsigned int previous_mode, written_sum;
static char text[1024];

static char *put_text(char *at, const char *s)
{
    while (*s && at < text + sizeof text - 16) *at++ = *s++;
    return at;
}

static char *put_int(char *at, int value)
{
    char digits[12];
    unsigned int n = value < 0 ? 0u - (unsigned int)value : (unsigned int)value, i = 0;
    if (value < 0) *at++ = '-';
    do { digits[i++] = (char)('0' + n % 10); n /= 10; } while (n);
    while (i) *at++ = digits[--i];
    return at;
}

static char *row(char *at, const char *name, int value, unsigned int *sum)
{
    at = put_text(at, name);
    *at++ = ' ';
    at = put_int(at, value);
    *at++ = '\r'; *at++ = '\n';
    *sum = *sum * 31u + (unsigned int)value;
    return at;
}

static int report(void)
{
    unsigned int sum = 0, i;
    char *at = text;
    static const char *const cores[] = {"send_core0", "send_core1", "send_core2", "send_core3",
                                        "send_core_other"};
    at = row(at, "choice_status", highlight_xpp_status, &sum);
    at = row(at, "policy_status", highlight_xpp_policy_status, &sum);
    at = row(at, "record_retries", highlight_xp4_record_retries, &sum);
    at = row(at, "observing", FM_metering_xpp_observing(), &sum);
    at = row(at, "selected", highlight_xpp_selected(), &sum);
    at = row(at, "selection_flags", (int)FM_Exposure_requestedPhotometry() << 8, &sum);
    at = row(at, "policy_available", FM_metering_xpp_policy_available(), &sum);
    for (i = 0; i < 5; ++i) at = row(at, cores[i], (int)FM_metering_xpp_send_cores[i], &sum);
    at = row(at, "send_unknown", (int)FM_metering_xpp_send_unknown, &sum);
    at = row(at, "tags_sent", (int)FM_metering_xpp_tags_sent, &sum);
    at = row(at, "tags_received", (int)FM_metering_xpp_tags_received, &sum);
    at = row(at, "tag_losses", (int)FM_metering_xpp_tag_losses, &sum);
    at = row(at, "jobs_started", (int)FM_metering_xpp_jobs_started, &sum);
    at = row(at, "jobs_completed", (int)FM_metering_xpp_jobs_completed, &sum);
    at = row(at, "cells_seen", (int)FM_metering_xpp_cells_seen, &sum);
    at = row(at, "retained_jobs", (int)FM_metering_xpp_retained_jobs, &sum);
    at = row(at, "capture_tagged", (int)FM_metering_xpp_capture_tagged, &sum);
    at = row(at, "capture_flags", (int)FM_metering_xpp_capture_flags, &sum);
    at = row(at, "process_started", (int)FM_metering_xpp_process_started, &sum);
    at = row(at, "process_completed", (int)FM_metering_xpp_process_completed, &sum);
    at = row(at, "process_tagged", (int)FM_metering_xpp_process_tagged, &sum);
    at = row(at, "process_flags", (int)FM_metering_xpp_process_flags, &sum);
    at = row(at, "copy_calls", (int)FM_metering_xpp_process_copy_calls, &sum);
    at = row(at, "copy_scoped", (int)FM_metering_xpp_process_copy_scoped, &sum);
    at = row(at, "copy_accepted", (int)FM_metering_xpp_process_copy_accepted, &sum);
    at = row(at, "complete_windows", (int)FM_metering_xpp_preview_complete_windows, &sum);
    at = row(at, "normalization", FM_metering_xpp_preview_normalization, &sum);
    at = row(at, "reports", (int)FM_metering_xpp_reports, &sum);
    at = row(at, "replacements", (int)FM_metering_xpp_report_replacements, &sum);
    at = row(at, "report_stock", FM_metering_xpp_report_stock, &sum);
    at = row(at, "report_value", FM_metering_xpp_report_value, &sum);
    at = row(at, "report_baseline", FM_metering_xpp_report_baseline, &sum);
    at = row(at, "report_origin", FM_metering_xpp_report_origin, &sum);
    at = row(at, "report_shift", FM_metering_xpp_report_shift, &sum);
    at = row(at, "report_mode", FM_metering_xpp_report_mode, &sum);
    at = row(at, "report_published", FM_metering_xpp_report_published, &sum);
    at = row(at, "report_copy", FM_metering_xpp_report_copy, &sum);
    if (sum == written_sum || !FM_Cardio_ready()) return 0;
    highlight_xp4_report_result = FM_Cardio_write(&job, FM_CardioCurrentMedium(), FOLDER, NAME, text,
                                                  (int)(at - text));
    if (highlight_xp4_report_result == 0) written_sum = sum;
    return highlight_xp4_report_result;
}
#endif

static void tick(void)
{
    unsigned int mode = ui_mode[0];
    if (mode == 3 && highlight_xpp_policy_status == -3) {
        ++highlight_xp4_record_retries;
        if (FM_metering_xpp_record(1)) highlight_xpp_policy_status = 0;
    }
#ifdef X70MOD_DEBUG
    if (previous_mode == 3 && mode != 3) (void)report();
    previous_mode = mode;
#endif
}

static void start(void)
{
    x70_timer_start(&timer, X70_TIMER_PERIODIC, TICK_MS, tick);
}
FM_ON(FM_BootBackground, start);
