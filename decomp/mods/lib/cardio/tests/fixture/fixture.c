#include "fm_event.h"
#include "x70mod.h"
#include "fm_cardio.h"
X70_SHARED struct FM_CardioJob cardio_fixture_job;
X70_SHARED void *volatile cardio_fixture_exports[] = {
    &cardio_fixture_job,
    (void *)FM_Cardio_list, (void *)FM_Cardio_listAll,
    (void *)FM_Cardio_read, (void *)FM_Cardio_write,
    (void *)FM_Cardio_writeAt, (void *)FM_Cardio_delete,
    (void *)FM_Cardio_abandon, (void *)FM_Cardio_mediaEpoch,
    (void *)FM_CardioCurrentMedium, (void *)FM_CardioCheckMedium,
    (void *)FM_CardioCurrentMount,
    /* The tests drive this job; referencing it keeps the linker from dropping it. */
    (void *)&cardio_fixture_job,
};
static void initialize(void) { (void)cardio_fixture_exports[0]; }
FM_ON(FM_BootSettings, initialize);
