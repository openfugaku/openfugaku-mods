/* Host checks of ../diagnostics.c. A release turns observation on in REC, however late, and writes no file when REC is
 * left. A debug build (X70MOD_DEBUG) writes its counters once per change. */
#include <stdio.h>
#include <stdlib.h>

#include "../diagnostics.c"

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

void set_ui_mode(unsigned char now);      /* diag_mode.c: the word is const to the mod */

enum { REC = 3, PLAY = 8, MENU = 1 };


#ifdef X70MOD_DEBUG
#define FILES(count) (count)
#else
#define FILES(count) 0
#endif
volatile int highlight_xpp_policy_status, highlight_xpp_status;
volatile unsigned int FM_metering_xpp_tags_sent, FM_metering_xpp_tags_received, FM_metering_xpp_tag_losses;
volatile unsigned int FM_metering_xpp_send_cores[5], FM_metering_xpp_send_unknown;
volatile unsigned int FM_metering_xpp_jobs_started, FM_metering_xpp_jobs_completed;
volatile unsigned int FM_metering_xpp_cells_seen, FM_metering_xpp_retained_jobs;
volatile unsigned int FM_metering_xpp_capture_tagged, FM_metering_xpp_capture_flags;
volatile unsigned int FM_metering_xpp_process_started, FM_metering_xpp_process_completed;
volatile unsigned int FM_metering_xpp_process_tagged, FM_metering_xpp_process_flags;
volatile unsigned int FM_metering_xpp_process_copy_calls, FM_metering_xpp_process_copy_scoped;
volatile unsigned int FM_metering_xpp_process_copy_accepted, FM_metering_xpp_preview_complete_windows;
volatile int FM_metering_xpp_preview_normalization;
volatile unsigned int FM_metering_xpp_reports, FM_metering_xpp_report_replacements;
volatile int FM_metering_xpp_report_stock, FM_metering_xpp_report_value, FM_metering_xpp_report_baseline;
volatile int FM_metering_xpp_report_origin, FM_metering_xpp_report_shift, FM_metering_xpp_report_mode;
volatile int FM_metering_xpp_report_published, FM_metering_xpp_report_copy;

static int records, accepts, files;
static void (*callback)(void);

int FM_metering_xpp_record(int enabled) { CHECK(enabled == 1); ++records; return accepts; }
int FM_metering_xpp_observing(void) { return 0; }
int FM_metering_xpp_policy_available(void) { return 0; }
enum FM_AddedPhotometry FM_Exposure_requestedPhotometry(void) { return 0; }
int highlight_xpp_selected(void) { return 0; }
int x70_timer_start(struct x70_timer *t, unsigned int id, unsigned int ms, void (*function)(void))
{
    CHECK(t && id == X70_TIMER_PERIODIC && ms == TICK_MS);
    callback = function;
    return 0;
}
int FM_Cardio_ready(void) { return 1; }
FM_CardioMedium FM_CardioCurrentMedium(void) { return 1; }
int FM_Cardio_write(struct FM_CardioJob *j, FM_CardioMedium medium, const char *folder, const char *name, const char *data, int bytes)
{
    CHECK(j && medium && folder && name && data && bytes > 0);
    ++files;
    return 0;
}

static void second_in(unsigned char now)
{
    set_ui_mode(now);
    callback();
}

int main(void)
{
    test_FM_BootBackground();
    CHECK(callback);
    /* The late start ran in PLAY: nothing is asked for there, and REC is asked until it is accepted. */
    highlight_xpp_policy_status = -3;
    second_in(PLAY);
    CHECK(records == 0);
    second_in(REC);
    second_in(REC);
    CHECK(records == 2 && highlight_xpp_policy_status == -3 && highlight_xp4_record_retries == 2);
    accepts = 1;
    second_in(REC);
    second_in(REC);
    CHECK(records == 3 && highlight_xpp_policy_status == 0);
    /* Leaving REC with changed counters: no file in a release. */
    FM_metering_xpp_tags_sent = 7;
    second_in(PLAY);
    CHECK(files == FILES(1));
    second_in(REC);
    second_in(MENU);
    CHECK(files == FILES(1));
    FM_metering_xpp_tags_sent = 8;
    second_in(REC);
    second_in(MENU);
    CHECK(files == FILES(2) && records == 3);
    return 0;
}
