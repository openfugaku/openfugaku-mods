/* The window takeover gate: strict by default, and the view-mode settle
 * exception that keeps the page's request without acting on window 0. */
#include <assert.h>
#include "../window_policy.h"

static struct FM_XppWindowPolicy strict(void)
{
    return (struct FM_XppWindowPolicy){.recognized = 1, .mode_covers = 1,
        .osd_enabled = 1, .stock_window = 1, .format = 1u};
}

int main(void)
{
    struct FM_XppWindowPolicy policy = strict();
    assert(FM_window_policy_reason(&policy) == 0);
    assert(FM_window_policy_programs(&policy));
    assert(FM_window_policy_covers(&policy));

    /* OSD off without a panel change: no program, no cover, no settle help. */
    policy = strict();
    policy.osd_enabled = 0;
    assert(FM_window_policy_reason(&policy) == FM_WINDOW_POLICY_OSD_OFF);
    assert(!FM_window_policy_programs(&policy));
    assert(!FM_window_policy_covers(&policy));
    assert(!FM_window_policy_keeps_request(&policy));

    /* Stock's window 0 off likewise. */
    policy = strict();
    policy.stock_window = 0;
    assert(FM_window_policy_reason(&policy) == FM_WINDOW_POLICY_NO_STOCK);
    assert(!FM_window_policy_programs(&policy));
    assert(!FM_window_policy_covers(&policy));

    /* A view-mode switch: the request survives the transition, but the page
     * still may not program window 0 nor claim cover. */
    policy = strict();
    policy.osd_enabled = 0;
    policy.stock_window = 0;
    policy.settling = 1;
    assert(FM_window_policy_reason(&policy) ==
        (FM_WINDOW_POLICY_OSD_OFF | FM_WINDOW_POLICY_NO_STOCK));
    assert(!FM_window_policy_programs(&policy));
    assert(!FM_window_policy_covers(&policy));
    assert(FM_window_policy_keeps_request(&policy));

    /* The settle exception does not cover leaving the menu or the panel. */
    policy = strict();
    policy.settling = 1;
    policy.mode_covers = 0;
    assert(!FM_window_policy_keeps_request(&policy));
    policy = strict();
    policy.settling = 1;
    policy.recognized = 0;
    assert(!FM_window_policy_keeps_request(&policy));
    policy = strict();
    policy.settling = 1;
    policy.retiring = 1;
    assert(!FM_window_policy_keeps_request(&policy));
    assert(!FM_window_policy_programs(&policy));

    /* Stock owns the display during a handoff: the page may program nothing,
     * claim no cover, and its request does not survive. */
    policy = strict();
    policy.stock_display = 1;
    assert(FM_window_policy_reason(&policy) == FM_WINDOW_POLICY_STOCK_OWNS);
    assert(!FM_window_policy_programs(&policy));
    assert(!FM_window_policy_covers(&policy));
    policy.settling = 1;
    assert(!FM_window_policy_keeps_request(&policy));
    policy = strict();
    policy.stock_display = 1;
    policy.settling = 1;
    assert(!FM_window_policy_keeps_request(&policy));

    /* Unknown timing or another group format never qualifies. */
    policy = strict();
    policy.recognized = 0;
    assert(FM_window_policy_reason(&policy) == FM_WINDOW_POLICY_EXTENT);
    policy = strict();
    policy.format = 0;
    assert(FM_window_policy_reason(&policy) == FM_WINDOW_POLICY_FORMAT);
    policy = strict();
    policy.mode_covers = 0;
    assert(FM_window_policy_reason(&policy) == FM_WINDOW_POLICY_MODE);
    policy = strict();
    policy.retiring = 1;
    assert(FM_window_policy_reason(&policy) == FM_WINDOW_POLICY_RETIRING);
    return 0;
}
