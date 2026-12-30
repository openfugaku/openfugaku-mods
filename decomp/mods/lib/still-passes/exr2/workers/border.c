/* The inversion's tables (fm_still_border.h): 21 KB, linked packed and unpacked
 * into spare memory for one picture's rows, which core 1 shares. */
#include "../include/fm_still_exr2.h"
#include "../include/target/fm_still_link.h"
#include "../include/target/fm_still_border_tables.h"
#include "../../include/fm_still_border.h"
#include "x70mod.h"
#include "fm_caches.h"
#include "fm_look_order.h"
#include "fm_mod_declarations.h"
#include "fm_still_negative_tables.h"
#include "x70_spare_memory.h"

/* CPU0 publishes this pointer to the row workers. A cached line shared with
 * metering once let core 1 write back NULL over the pointer (X19, X-E2S). */
X70_SHARED static const struct FM_Negative_chroma *negative_rows;
static struct FM_Negative_tables *negative_tables;
static bool retiring;

/* For tests: the rows of the last inversion core 1 processed. */
X70_SHARED volatile unsigned int negative_last_core1_bands;

static void release(void)
{
    /* An abandoned worker can still read these tables until its job retires. */
    retiring = FM_StillExr2RowsBusy();
    if (retiring)
        return;
    negative_rows = NULL;
    x70_spare_memory_release(negative_tables);
    negative_tables = NULL;
}

bool FM_StillBorderHold(FM_StillBorderTables tables)
{
    if (tables != FM_STILL_BORDER_NEGATIVE)
        return true;
    if (retiring)
        release();
    /* A stalled worker still has the last picture's tables: this one goes without. */
    if (retiring || negative_tables)
        return false;
    /* Whole lines: core 1 reads the tables, so nothing else may share their last line. */
    FM_MEMORY_PLAN(plan, "film-borders/negative-tables", FM_PLAN_FEATURE, FM_PLAN_SHOT, "negative",
                   FM_PLAN_CACHED, FM_CROSS_CORE_LINES(sizeof(struct FM_Negative_tables)), FM_CROSS_CORE_LINE, 1);
    negative_tables = FM_PLAN_RESERVE(plan, FM_CROSS_CORE_LINES(sizeof *negative_tables));
    if (!negative_tables || FM_StillBorderUnpackNegative(negative_tables)) {
        x70_spare_memory_release(negative_tables);
        negative_tables = NULL;
        return false;
    }
    FM_Caches_transfer(negative_tables, FM_CROSS_CORE_LINES(sizeof *negative_tables), FM_CACHES_CLEAN, FM_CACHES_NONE);
    negative_rows = &negative_tables->chroma;
    negative_last_core1_bands = 0;
    return true;
}

const struct FM_Negative_chroma *FM_StillBorderNegative(void) { return negative_rows; }

void FM_StillBorderRelease(FM_StillBorderTables tables)
{
    if (tables == FM_STILL_BORDER_NEGATIVE)
        release();
}

/* The letters are linked. */
void FM_StillBorderChosen(bool print) { (void)print; }

void FM_StillBorderRunFinished(const struct FM_StillRunFinished *run)
{
    struct x70_still_fused by;
    (void)run;
    if (retiring)
        release();
    if (FM_StillExr2Traversal(FM_LOOK_BORDER, &by))
        negative_last_core1_bands = by.core1_rows;
}
