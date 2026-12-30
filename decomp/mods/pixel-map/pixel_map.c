/* PIXEL MAPPING: repair the hot and stuck pixels listed in FUJIMOD\HOTPIX.TXT
 * in every still, RAW and JPEG, with the camera's own defect unit
 * (lib/development).
 *
 * The list is read by event-scheduled work while the camera idles in REC into
 * a borrowed block, then parsed in place, sorted, de-duplicated and handed to
 * the camera's side (lib/defect-pixels); the block is given back straight
 * after. A capture never sees a list being written. A missing or bad file
 * leaves the pass off and is reported in pixel_map_state and the log. */
#include <string.h>
#include "fm_action_declare.h"
#include "fm_camera_state.h"
#include "fm_cardio.h"
#include "fm_cardio_events.h"
#include "fm_cardio_folder.h"
#include "fm_cardio_memory.h"
#include "fm_defect_text.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_fujimod_page.h"
#include "fm_log.h"
#include "fm_memory.h"
#include "fm_memory_plan.h"
#include "fm_menu_declare.h"
#include "fm_work.h"
#include "settings.h"

#define FOLDER "FUJIMOD"
#define NAME "HOTPIX.TXT"
#define TEXT_SIZE (32 * 1024)           /* while loading: 2,048 lines and comments */
#define TIMER_MS 1000
#define BUSY_TICKS 60                   /* a minute without a storage callback */

enum { PM_WAIT, PM_READING, PM_READY, PM_FAILED };
enum {
    LIST_TRUNCATED = -4,                /* the file did not fit the read buffer */
    LIST_NO_MEMORY = -5,                /* no memory for the read buffer */
};

struct pixel_map_state {
    int state, status, ticks, busy_ticks, loads, epoch;
    struct FM_DefectReport report;
    unsigned int deferred;              /* publications delayed by a capture in flight */
};
struct pixel_map_state pixel_map_state = {.state = PM_WAIT};
static volatile int reload;             /* the row was turned ON: read the file again */
static int on(void) { return pixel_map_enabled && !FM_FEATURE_HIDDEN(); }

/* The file and the job that reads it, in one block only while loading. Stock
 * transfers whole sectors straight into the text, which a block shared with a
 * device allows. */
struct reading {
    struct FM_CardioJob job;
    char text[TEXT_SIZE] __attribute__((aligned(64)));
};
FM_MEMORY_PLAN(reading_plan, "pixel-map/list", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "pixel-map",
               FM_PLAN_DEVICE, sizeof(struct reading), 64, 1);
static struct FM_MemoryBlock block;
static struct reading *file;            /* block's */
/* The block of a read that stalled (abandoned, or failed by the cardio
 * watchdog): stock may still fill it, so it is never given back, only reused
 * by the next read after ORPHAN_TICKS, when cardio too takes stock never to
 * call back. At most one block is ever lost this way. */
static struct FM_MemoryBlock orphan;
static int orphan_ticks;
#define ORPHAN_TICKS 120

/* ---- loading ---- */

static int rec_idle(void)
{
    const unsigned int fields = FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_CONTROLLER_IDLE;
    const FM_CameraStateSample now = FM_CameraState_sample(fields);
    return (now.valid & fields) == fields && now.values.mode == FM_CAMERA_STATE_REC && now.values.controllerIdle;
}

static void park(void)
{
    orphan = block;
    orphan_ticks = 0;
    block = (struct FM_MemoryBlock){0};
    file = 0;
}

static void release(void)
{
    if (file)
        FM_Memory_release(block);
    block = (struct FM_MemoryBlock){0};
    file = 0;
}

static void withdraw(void)
{
    (void)FM_DefectText_withdraw();
}

static void finish(int status)
{
    struct pixel_map_state *s = &pixel_map_state;
    s->status = status;
    s->state = status == FM_DEFECT_TEXT_OK || status == FM_DEFECT_TEXT_EMPTY ? PM_READY : PM_FAILED;
    if (status < 0)
        FM_Log_text("pixel-map: HOTPIX.TXT rejected, pass off", (unsigned int)status);
}

/* Parse a file read into buffer (4-byte aligned, consumed) and publish it; 0
 * when a capture is in flight (retried). Not static: the host tests publish
 * lists through it. */
int pixel_map_publish(char *buffer, int length)
{
    struct pixel_map_state *s = &pixel_map_state;
    if (!FM_DefectText_withdraw()) {
        s->deferred += 1;
        return 0;
    }
    s->loads += 1;
    finish(FM_DefectText_use(buffer, length, &s->report));
    return 1;
}

/* One loader step. */
static void step(void)
{
    struct pixel_map_state *s = &pixel_map_state;
    s->ticks += 1;
    if (orphan.address && orphan_ticks < ORPHAN_TICKS)
        orphan_ticks += 1;
    if (file && FM_cardioActive == &file->job && file->job.state == FM_CARDIO_BUSY) {
        if (++s->busy_ticks > BUSY_TICKS) {
            FM_Cardio_abandon(&file->job);
            park();                         /* a late callback may still write it: never freed */
            finish(LIST_TRUNCATED);
        }
        return;
    }
    s->busy_ticks = 0;
    /* Turned OFF: nothing runs once no read is in flight. */
    if (!on() && s->state != PM_READING) {
        release();
        return;
    }
    if (reload && s->state != PM_READING) {
        reload = 0;
        withdraw();
        s->state = PM_WAIT;
    }
    /* A different SD card: its list is not this one's. */
    if ((s->state == PM_READY || s->state == PM_FAILED) && (unsigned int)s->epoch != FM_Cardio_mediaEpoch()) {
        withdraw();
        s->state = PM_WAIT;
    }
    if (s->state == PM_WAIT) {
        if (!on() || !FM_Cardio_ready() || !rec_idle() || FM_Cardio_busy())
            return;
        if (orphan.address && orphan_ticks < ORPHAN_TICKS)
            return;                         /* stock may still write the stalled read's buffer */
        s->epoch = (int)FM_Cardio_mediaEpoch();
        block = orphan;
        orphan = (struct FM_MemoryBlock){0};
        if (!block.address)
            block = FM_PLAN_RESERVE_SESSION(reading_plan, sizeof *file, FM_MEMORY_DEVICE);
        if (!block.address) {
            finish(LIST_NO_MEMORY);
            return;
        }
        file = block.address;
        memset(file, 0, sizeof *file);
        if (FM_Cardio_read(&file->job, FOLDER, NAME, file->text, TEXT_SIZE) == FM_CARDIO_STARTED)
            s->state = PM_READING;
        else
            release();
        return;
    }
    if (s->state == PM_READING) {
        struct FM_CardioJob *job = &file->job;
        if (job->state == FM_CARDIO_FAILED && job->status == FM_CARDIO_INTERRUPTED) {
            s->state = PM_WAIT;                         /* the camera slept: read it again */
            release();
            return;
        }
        if (job->state == FM_CARDIO_FAILED) {           /* no file: nothing to repair */
            withdraw();
            s->report.status = FM_DEFECT_TEXT_EMPTY;
            s->status = job->status;
            s->state = PM_READY;
            if (job->status == FM_CARDIO_TIMED_OUT)
                park();                                 /* the request may still be live */
            else
                release();
            return;
        }
        if (job->state != FM_CARDIO_DONE || !rec_idle())
            return;
        if (job->length >= TEXT_SIZE - 1) {
            withdraw();
            s->report.status = LIST_TRUNCATED;
            finish(LIST_TRUNCATED);
        } else if (!pixel_map_publish(file->text, job->length)) {
            return;                                     /* retried next tick */
        }
        release();
    }
}

/* ---- the loader work: TIMER_MS apart while pending; otherwise only the
 * row, the settings and the events below start it ---- */

/* A read in flight (also with the row OFF: its buffer must be freed or
 * parked), a reload asked for, or a load waiting for an idle REC with an SD
 * card in. */
static int pending(void)
{
    const struct pixel_map_state *s = &pixel_map_state;
    if (s->state == PM_READING)
        return 1;
    return on() && (reload || (s->state == PM_WAIT && FM_Cardio_ready()));
}

/* Not static: the host tests drive it. The watchdog and the stalled
 * buffer's age count these runs. */
void pixel_map_tick(void);
FM_WORK_DEFINE(pixel_map_work, pixel_map_tick, FM_PHASE_MAIN);
void pixel_map_tick(void)
{
    FM_DefectText_repair(on());
    step();
    if (pending())
        (void)FM_Work_scheduleAfter(&pixel_map_work, TIMER_MS);
}
static void wake(void)
{
    FM_DefectText_repair(on());
    (void)FM_Work_schedule(&pixel_map_work);
}
static void loaded(void) { wake(); }
FM_ON_WORK(FM_CardChanged, pixel_map_work);
FM_ON_WORK(FM_CameraStateChanged, pixel_map_work);
FM_ON(FM_FeaturesChanged, wake);

static FM_CARDIO_JOB_MEMORY struct FM_CardioFolder list_file = {.folder = FOLDER, .pattern = NAME};
static void read_list_again(struct FM_CardioFolder *folder)
{
    (void)folder;
    if (pixel_map_state.state == PM_WAIT) return;       /* nothing read yet */
    reload = 1;
    wake();
}
static void watch_list(void) { FM_Cardio_watchFolder(&list_file, read_list_again); }
FM_ON(FM_BootScreenOn, watch_list);

/* ---- menu ---- */

static const struct FM_ActionChoiceDeclaration off_on[] = {{"OFF", 0}, {"ON", 1}};

void pixel_map_changed(int value)
{
    if (value)
        reload = 1;
    wake();
}

static void row_changed(uint32_t item, int value)
{
    (void)item;
    pixel_map_changed(value);
}
FM_ACTION(pixel_map, .label = "PIXEL MAPPING", .value = &pixel_map_enabled,
          FM_CHOICES(off_on), .changed = row_changed, .settings = &pixel_map_settings);
FM_MENU(pixel_map, VALUE(pixel_map));
/* ORDER 9 is the row's old key on the FUJIMOD page. */
FM_MENU_ATTACH(pixel_map, IN(fujimod_page), ORDER(9));

FM_FEATURE("PIXEL MAPPING");
