#pragma GCC target("general-regs-only")

#include "../include/fm_live_view_looks.h"
#include "fm_stack_budget.h"
#include "xpp_live_view_handoff.h"

extern unsigned int FM_Lv3dWorkerStarted;
extern void (*const FM_Lv3dStart)(void);
extern void (*const FM_Lv3dRunTask)(void *);
extern void (*const FM_Lv3dHandoff)(unsigned int *, unsigned int, int,
                                   struct FM_XppLiveViewPaintRoute *);

extern int (*const FM_Lv3dPlayRelease)(void);

/* The stream's pool planes, asked back by the playback page (stream.c). */
int FM_Lv3d_releaseInPlay(void)
{
    return __atomic_load_n(&FM_Lv3dWorkerStarted, __ATOMIC_ACQUIRE) ? FM_Lv3dPlayRelease() : 0;
}

void FM_LiveViewLooks_start(void)
{
    FM_Lv3dStart();
}

/* stream.c starts this on worker_stack[8192]. */
FM_STACK_TASK(FM_Lv3dTaskEntry, 8192);
void FM_Lv3dTaskEntry(void *context)
{
    FM_Lv3dRunTask(context);
}

/* The only reader of FM_Lv3dHandoff, the cold-text guard's approved caller. */
__attribute__((noinline)) void xpp_live_view_stream(const struct FM_XppLiveViewStream *event)
{
    if (__atomic_load_n(&FM_Lv3dWorkerStarted, __ATOMIC_ACQUIRE))
        FM_Lv3dHandoff(event->args, event->stock_address, event->presented, event->paint);
}

static void live_view_stream(const struct FM_XppLiveViewStream *event)
{
    xpp_live_view_stream(event);
}
FM_ON(FM_XppLiveViewStream, live_view_stream);
