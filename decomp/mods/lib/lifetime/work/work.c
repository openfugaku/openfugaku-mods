/* Body wiring: lifetime lends its drain registry and stop query to the work
 * service before the boot events run, the way lifetime/tasks lends its holder
 * to tasks. Work names no unlayered library; an image that links work names
 * this package, and the wiring profile gives it work and lifetime. */
#include "fm_work.h"
#include "x70_lifetime.h"
#include "x70mod.h"

static struct x70_lifetime_drain work_drain;

static int register_drain(FM_WorkDrain drain, void *context)
{
    work_drain.next = 0;
    work_drain.drain = drain;
    work_drain.context = context;
    return x70_lifetime_drain_register(&work_drain);
}

static int stopping(void)
{
    return x70_lifetime_stopping();
}

static const struct FM_WorkWiring wiring = {register_drain, stopping};

void FM_WorkWiring_register(void)
{
    FM_Work_setWiring(&wiring);
}

FM_ON(FM_BootSettings, FM_WorkWiring_register);
