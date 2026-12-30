/* No-op record-mode sync for XP4 bodies without the X-T3 menu tree
 * (mod.json xp4.sources). The X-T3 5.11 implementation is xt3_record_mode.c. */
#include "xt3_record_mode.h"

int Focalized_xt3RecordModeSync(void) { return 0; }
int Focalized_xt3RecordModePending(void) { return 0; }
