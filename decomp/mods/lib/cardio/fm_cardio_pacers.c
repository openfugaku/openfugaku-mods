/* Loaders register here; the pump above cardio, where one is linked, steps them. */
#include "include/fm_cardio_pace.h"

FM_EVENT_DEFINE(FM_CardioPacerAdded);

/* The pump's; IDLE in an image without one. */
struct FM_CardioPaceStatus FM_cardioPaceStatus;

int FM_CardioPace_register(struct FM_CardioPacer *pacer)
{
    int status = 0;
    FM_CardioPacerAdded_emit(&(struct FM_CardioPacerAdded){ pacer, &status });
    return status;
}
