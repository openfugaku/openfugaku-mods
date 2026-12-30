/* Stock CorrectDefect (record_apply_calibration_overlays) starts the hardware
 * defect unit (FFF1A000) once per sensor strip with the factory list, which
 * lives in the factory calibration data (cfgdata). Both calls are hooked:
 * after the stock pass succeeds, the same descriptor runs once more with the
 * caller's list, then gets its stock list pointer and count back. The factory
 * list, its counts and every other cfgdata byte are only read (the seam
 * column), never written: service and USB paths save cfgdata RAM to NAND.
 *
 * A capture never sees a list being written: the hook and withdrawDefects
 * claim it in turn (in_pass / ready, both fenced). */
#include "api.h"
#include "x70mod.h"
#include "capture/frame/record_calibration_overlay.h"
#include "strips.h"

#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))
#define FENCE() __asm__ volatile("dsb" ::: "memory")

#define SEAM_OFFSET 0x2906              /* cfgdata: strip 2 start column (3660) */
#define STOCK_PASS_DONE 1               /* the unit's completion, not its abort */
#define PASS_WAIT_MS 1000               /* our pass: the unit's IRQ, or give up */

/* What the passes did, for tests and a USB readback. */
X70_SHARED struct {
    int seam;
    unsigned int passes[2];             /* second passes run, per strip */
    unsigned int stock_passes[2];       /* hooked stock passes */
    unsigned int skipped;               /* stock pass failed or no list */
    int last_result[2];
    unsigned int last_list[2], last_count[2], last_address[2], last_stride[2], last_mode[2];
    unsigned int wait_timeouts;         /* our pass's unit never completed: passes off */
} defect_passes;
X70_SHARED static volatile int in_use;          /* useDefects */
X70_SHARED static volatile int ready;           /* the lists and counts are complete */
X70_SHARED static volatile int in_pass;         /* a still is using them */
X70_SHARED volatile int defect_faulted;         /* a pass timed out: no more until power off */
X70_SHARED volatile int defect_own_pass;        /* the recbf task is inside our pass's driver call */
X70_SHARED static volatile unsigned int listed[2];
/* The defect unit reads these by DMA: uncached alias, 64-byte aligned. */
X70_SHARED unsigned int defect_strip1[DEFECT_STRIP_WORDS] __attribute__((aligned(64)));
X70_SHARED unsigned int defect_strip2[DEFECT_STRIP_WORDS] __attribute__((aligned(64)));

/* ---- the second pass (recbf task) ---- */

/* The defect unit driver waits for the unit's IRQ with no timeout. For our
 * pass (list order, mode and attribute bits not yet seen on hardware) the
 * wait is bounded: if the unit never completes, the driver sees no
 * completion event, stops and releases the unit as on its own failure, and
 * the pass reports failure. Passes then stay off until power off, so a unit
 * that might still finish late never sees another of our lists. The stock
 * pass keeps its unbounded wait. Not static: the host tests call it. */
int defect_wait(unsigned int mask, unsigned int *events, int timeout)
{
    int result;
    if (!READ(defect_own_pass))
        return dispatch_wait_current_all(mask, events, timeout);
    result = dispatch_wait_current_all(mask, events, PASS_WAIT_MS);
    if (result) {
        WRITE(defect_faulted, 1);
        defect_passes.wait_timeouts += 1;
    }
    return result;
}
FM_HOOK_CALL(record_current_process_calibration_overlay, dispatch_wait_current_all, 1, defect_wait);

static int pass(struct stage_state *stage, struct record_calibration_overlay *request, int strip)
{
    int result = record_current_process_calibration_overlay(stage, request);
    unsigned int start, extent, count;
    int usable;
    defect_passes.stock_passes[strip] += 1;
    if (!READ(in_use))
        return result;
    WRITE(in_pass, 1);
    FENCE();
    /* ready is read after in_pass is visible and the count after ready: a
     * list seen ready here cannot be rewritten until in_pass clears. */
    usable = result == STOCK_PASS_DONE && READ(ready) && !READ(defect_faulted);
    count = usable ? READ(listed[strip]) : 0;
    if (!usable || !count) {
        defect_passes.skipped += !usable;
    } else {
        start = request->start;
        extent = request->extent;
        request->start = (unsigned int)(strip ? defect_strip2 : defect_strip1);
        request->extent = count;
        defect_passes.last_list[strip] = request->start;
        defect_passes.last_count[strip] = count;
        defect_passes.last_address[strip] = request->address;
        defect_passes.last_stride[strip] = request->stride;
        defect_passes.last_mode[strip] = request->mode;
        WRITE(defect_own_pass, 1);
        defect_passes.last_result[strip] = record_current_process_calibration_overlay(stage, request);
        WRITE(defect_own_pass, 0);
        defect_passes.passes[strip] += 1;
        request->start = start;
        request->extent = extent;
    }
    FENCE();
    WRITE(in_pass, 0);
    return result;
}

static int pass_strip1(struct stage_state *stage, struct record_calibration_overlay *request) { return pass(stage, request, 0); }
static int pass_strip2(struct stage_state *stage, struct record_calibration_overlay *request) { return pass(stage, request, 1); }
/* List A (the general defect list) strips 1 and 2; list B (mode 3) is left alone. */
FM_HOOK_BL((unsigned int)&record_apply_calibration_overlays + 0x3d4, pass_strip1);
FM_HOOK_BL((unsigned int)&record_apply_calibration_overlays + 0x458, pass_strip2);

/* ---- the list ---- */

struct FM_DefectArea FM_Development_defectArea(void)
{
    return (struct FM_DefectArea){DEFECT_X_MIN, DEFECT_X_MAX, DEFECT_Y_MIN, DEFECT_Y_MAX, 2 * DEFECT_STRIP_MAX};
}

void FM_Development_useDefects(bool on) { WRITE(in_use, on); }

bool FM_Development_withdrawDefects(void)
{
    WRITE(ready, 0);
    FENCE();
    return !READ(in_pass);
}

enum FM_DefectStatus FM_Development_setDefects(const unsigned int *keys, int count, struct FM_DefectCounts *counts)
{
    enum FM_DefectStatus status;
    listed[0] = listed[1] = 0;
    defect_passes.seam = configuration_read_u16(SEAM_OFFSET);
    status = defect_pack(keys, count, defect_passes.seam, defect_strip1, defect_strip2, counts);
    if (status == FM_DEFECTS_SET) {
        listed[0] = (unsigned int)counts->strip[0];
        listed[1] = (unsigned int)counts->strip[1];
        FENCE();
        WRITE(ready, 1);
    }
    return status;
}
