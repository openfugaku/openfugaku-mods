#ifndef FM_CRITICAL_PROVIDER_H
#define FM_CRITICAL_PROVIDER_H
#include "../fm_critical_sections.h"

FM_CriticalToken FM_CriticalProvider_mask(void);
void FM_CriticalProvider_restore(FM_CriticalToken token);
unsigned int FM_CriticalProvider_coreCount(void);

#ifdef X70MOD_DEBUG
/* A nonzero value naming the core that calls it. */
unsigned int FM_CriticalProvider_core(void);
/* Records a spin that cannot finish and stops this core where the platform
 * reports it. Returns only on the host. */
void FM_CriticalProvider_fault(enum FM_CriticalFaultKind kind, volatile unsigned int *word,
                               unsigned int owner, const void *caller);
#endif
#endif
