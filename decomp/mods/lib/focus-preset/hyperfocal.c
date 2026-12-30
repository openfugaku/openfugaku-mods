#include "fm_focus_hyperfocal.h"

FM_EVENT_DEFINE(FM_FocusHyperfocalAsked);

int FM_FocusHyperfocal_request(void)
{
    int result = 0;

    FM_FocusHyperfocalAsked_emit(&(struct FM_FocusHyperfocalAsked){&result});
    return result;
}
