/* Another feature asks for one move to the hyperfocal distance (zone-focus's
 * SET HYPERFOCAL). */
#include "fm_focus_hyperfocal.h"
#include "snap_focus.h"

static void asked(const struct FM_FocusHyperfocalAsked *request) { *request->result = snap_request_hyperfocal(); }
FM_ON(FM_FocusHyperfocalAsked, asked);
