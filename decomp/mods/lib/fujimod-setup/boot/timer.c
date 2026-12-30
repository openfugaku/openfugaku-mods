/* No mod worker: the read is work on the timer task, where the backup reads
 * flash too. */
#include "read_boot.h"

void FM_Setup__scheduleBootRead(const FM_Work *work)
{
    (void)FM_Work_schedule(work);
}
