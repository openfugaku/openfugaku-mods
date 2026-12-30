#include "fm_net_worker.h"
#include "fm_stack_budget.h"
#include "read_boot.h"

/* A body whose stock firmware may own lib/net-worker's task channel defines
 * this (the X-T10's stock SET-UP page, menu_stock.c): its boot read never
 * starts the worker. On the X100T stock's display task owns 0x62, and a
 * worker there hung the camera on the LCD-to-EVF switch
 * (tools/bringup/mod_target.py); on the X-T10 the emulator's
 * dispatch_create_task refuses 0x62. */
extern const int FM_Setup_bootReadWithoutWorker __attribute__((weak));

FM_NET_WORKER_JOB(read_boot);
static int read_boot(void *context)
{
    (void)context;
    (void)FM_Setup__readBoot();
    return 0;
}

void FM_Setup__scheduleBootRead(const FM_Work *work)
{
    if (&FM_Setup_bootReadWithoutWorker)
        (void)FM_Work_schedule(work);
    else if (fm_net_worker_start() == 0)
        (void)fm_net_worker_submit(read_boot, 0);
}
