/* AF MISS on bodies whose stock camera moves the lens after a miss.
 *
 * On the X70 stock leaves the lens where the search ended (HOLD in af/range.c). The X-Processor 4 stock does not: when
 * single autofocus finds nothing to focus on, it drives the lens to its default position: infinity on the emulated
 * XF16-80, the only lens checked. STOCK keeps that. BEFORE PRESS drives the lens back to where it was when the press's
 * autofocus began, so focusing once and pressing again keeps the distance even if the second press misses. In AUTO, and
 * with PRE-AF on, stock also moves the lens between presses: there BEFORE PRESS keeps what the press started from.
 *
 * lib/focus asks before the drive goes out. A focused press, and a miss for which stock found a best guess, are not
 * asked about and stay stock's. */
#include "fm_action_declare.h"
#include "fm_choice_setting.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_focus_miss.h"
#include "fm_json.h"
#include "fm_menu_declare.h"

enum { STOCK, BEFORE_PRESS };

volatile int FM_AfMiss_position;
/* Checks: misses asked about and lens positions replaced since power-on. */
volatile unsigned int FM_AfMiss_reported, FM_AfMiss_replaced;

static void missed(const struct FM_FocusMissed *miss)
{
    ++FM_AfMiss_reported;
    if (FM_AfMiss_position != BEFORE_PRESS || FM_FEATURE_HIDDEN() || miss->start == FM_FOCUS_NO_POSITION) return;
    *miss->position = miss->start;
    *miss->answered = 1;
    ++FM_AfMiss_replaced;
}
FM_ON(FM_FocusMissed, missed);

static const struct FM_ActionChoiceDeclaration choices[] = {
    {"STOCK", STOCK, 0, "stock"},
    {"BEFORE PRESS", BEFORE_PRESS, 0, "before_press"},
};
/* The section was once {"position": "before_press"}. */
FM_NAMED_CHOICE_SETTING(af_miss_setting, "af_miss", FM_AfMiss_position, choices, "position");
FM_ACTION(af_after_miss, .label = "AF MISS", .value = &FM_AfMiss_position,
          FM_CHOICES(choices), .settings = &af_miss_setting);
FM_MENU(af_after_miss, VALUE(af_after_miss));
/* After MF SNAP FOCUS. */
FM_MENU_ATTACH(af_after_miss, IN(shooting), ORDER(421));

FM_FEATURE("AF MISS");
