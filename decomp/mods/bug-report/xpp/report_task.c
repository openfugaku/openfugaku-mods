/* The native menu publishes one request. A caller-owned ThreadX task captures
 * the LCD, builds the archive and waits for lib/cardio to finish. */
#include <string.h>
#include "fm_camera_state.h"
#include "fm_tasks.h"
#include "fm_log.h"
#include "x70_menu.h"
#include "x70_spare_memory.h"
#include "port.h"
#include "fm_stack_budget.h"

extern const struct x70_menu_item dev_tools_item;
extern void calendar_read(unsigned char fields[6]);

static FM_TaskId FM_report_task;
static unsigned char FM_report_stack[8192] __attribute__((aligned(8)));
static struct FM_LogRecord *FM_recent_events;
static int FM_report_panel_status;
static unsigned int FM_report_panel_initialized;

void report_capture_time(char *out)
{
    unsigned char fields[6];
    unsigned int i;
    static const unsigned char offsets[] = {2, 5, 8, 11, 14, 17};

    calendar_read(fields);
    out[0] = 0;
    if (fields[0] > 99 || !fields[1] || fields[1] > 12 || !fields[2] ||
        fields[2] > 31 || fields[3] > 23 || fields[4] > 59 || fields[5] > 59)
        return;
    strcpy(out, "2000-00-00T00:00:00");
    for (i = 0; i < sizeof fields; ++i) {
        out[offsets[i]] = '0' + fields[i] / 10;
        out[offsets[i] + 1] = '0' + fields[i] % 10;
    }
}

int report_collect_reserve(void)
{
    FM_recent_events = x70_spare_memory_reserve(FM_LOG_CAPACITY * sizeof *FM_recent_events, 8);
    return FM_recent_events ? 0 : -12;
}

void report_collect_release(void)
{
    if (FM_recent_events) x70_spare_memory_release(FM_recent_events);
    FM_recent_events = 0;
}

void report_collect(char *scratch, unsigned int bytes)
{
    (void)scratch;
    (void)bytes;
    report_collect_recent(FM_recent_events, FM_LOG_CAPACITY);
}

FM_STACK_TASK(FM_ReportTask, 8192);
static void FM_ReportTask(void *unused)
{
    (void)unused;
    for (;;) {
        if (report_phase == REPORT_REQUESTED) {
            int status = FM_ReportSdCardStatus(0);
            report_open_probes = 0;
            report_bytes = 0;
            report_path[0] = 0;
            if (!status) {
                report_capture_time(report_captured_at);
                report_run();
            } else {
                report_error = status;
                report_phase = REPORT_FAILED;
                report_ui_ready();
            }
        }
        if (!FM_Tasks_park(FM_report_task, 0)) return;
    }
}

static int FM_ReportActivate(const struct x70_menu_item *item, int event)
{
    (void)item;
    (void)event;
    if (!report_visible && report_phase == REPORT_IDLE) {
        if (report_worker <= 0) {
            report_error = -12;
            report_phase = REPORT_FAILED;
            report_ui_ready();
            return 0;
        }
        report_screen_latch();
        FM_LOG(BugReport_Request, 0, 0, 0);
        __atomic_store_n(&report_phase, REPORT_REQUESTED, __ATOMIC_RELEASE);
        if (!FM_Tasks_wake(FM_report_task)) {
            report_error = -5;
            report_phase = REPORT_FAILED;
            report_ui_ready();
        }
    }
    return 0;
}

int FM_ReportFocalRequest(void)
{
    if (report_visible || report_phase != REPORT_IDLE) return 0;
    FM_ReportHostInFocal();
    (void)FM_ReportActivate(0, 0);
    return 1;
}

X70_MENU_ITEM(bug_report_item, COMMAND) = {
    .parent_item = &dev_tools_item,
    .key = 3,
    .label = "BUG REPORT",
    .activate = FM_ReportActivate,
};

static void FM_ReportStart(void)
{
    const struct FM_TaskConfig config = {
        .channel = 0, .priority = 12, .stack_bytes = sizeof FM_report_stack,
        .entry = FM_ReportTask, .context = 0, .stack = FM_report_stack,
        .name = "FM_REPORT", .cores = 1
    };
    int mode = FM_CameraState_mode();
    if (report_visible && !FM_ReportMenuOpen() &&
        (report_phase == REPORT_DONE || report_phase == REPORT_FAILED))
        report_ui_close();
    if (!FM_CameraState_normalMode(mode)) return;
    if (!FM_report_panel_initialized) {
        FM_report_panel_status = FM_ReportPanelInit();
        FM_report_panel_initialized = 1;
        report_enabled = 0;
    }
    if ((!FM_CameraState_setupMode(mode) && mode != FM_CAMERA_STATE_REC) ||
        report_worker || FM_report_panel_status) return;
    report_worker = FM_Tasks_start(&config, &FM_report_task) ? (int)FM_report_task : 0;
}
FM_ON(FM_CameraStateChanged, FM_ReportStart);
