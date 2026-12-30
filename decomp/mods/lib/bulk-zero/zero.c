/* lib/bulk-zero: clear the linked bulk zero extent on the first call of the settings start hook,
 * before the settings files start and before any late-start function runs. */
#include "x70mod.h"

extern unsigned char __x70mod_bulk_region_start[], __x70mod_bulk_region_end[];

/* Nonzero once the extent is clear. */
volatile int bulk_zero_ready;

/* Called by lib/xpp-settings (weak reference) at the head of its first start-hook call, in any mode. */
void xpp_bulk_zero(void)
{
    unsigned int *word = (unsigned int *)__x70mod_bulk_region_start;
    unsigned int *end = (unsigned int *)__x70mod_bulk_region_end;
    if (bulk_zero_ready)
        return;
    while (word < end)
        *word++ = 0;
    bulk_zero_ready = 1;
}
