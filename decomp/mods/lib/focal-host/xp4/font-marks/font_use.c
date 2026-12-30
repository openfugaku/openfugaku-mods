#include "font_use.h"
#include "../include/target/fm_focal_host_glyph_post.h"

int FM_FocalHostXp4_fontCalls;
/* The task that went in when nobody was. */
static const volatile unsigned int *volatile inside;
/* A call that can load a font file is under way. */
static volatile int loading;

/* Without the marks nobody knows, so the engine counts as in use: the job does not touch it.
 * A call that can load a font file sleeps in the middle of it, with the old font closed and the new one not complete:
 * in use until it is over. In the other calls nothing waits, so a task that sleeps is outside whatever the count says,
 * and a mark left over delays the job until stock's task sleeps next, and no longer. */
int FM_FocalHostXp4_fontInUse(void)
{
    if (!FM_FocalHostXp4_fontMarked()) return 1;
    if (!__sync_fetch_and_add(&FM_FocalHostXp4_fontCalls, 0)) return 0;
    return loading || !inside || !inside[FM_FOCAL_THREADX_STATE_WORD];
}

void FM_FocalHostXp4_fontEnters(const volatile unsigned int *task, int loads)
{
    if (loads) loading = 1;
    /* In this order: with the count up and `inside` still an earlier task, the answer is yes. */
    if (!__sync_fetch_and_add(&FM_FocalHostXp4_fontCalls, 1)) inside = task;
}

void FM_FocalHostXp4_fontLeaves(int loads)
{
    if (loads) loading = 0;
    __sync_fetch_and_sub(&FM_FocalHostXp4_fontCalls, 1);
    FM_FocalHostXp4_glyphStockDone();
}
