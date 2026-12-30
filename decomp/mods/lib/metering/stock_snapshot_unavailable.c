#include "x70_metering_record.h"

extern const unsigned int metering_stock_snapshot_available;
void metering_stock_snapshot(struct highlight_fast_snapshot *snapshot);

/* These targets have no qualified fast snapshot. The live metering policy
 * still runs, but the diagnostic reader receives no snapshot. */
const unsigned int metering_stock_snapshot_available = 0;

void metering_stock_snapshot(struct highlight_fast_snapshot *snapshot)
{
    (void)snapshot;
}
