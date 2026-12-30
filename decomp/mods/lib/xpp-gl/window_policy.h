#ifndef FM_XPP_GL_WINDOW_POLICY_H
#define FM_XPP_GL_WINDOW_POLICY_H

/* The window takeover's gate, as a pure decision over the stock frame's
 * register facts. window.c fills this from the live block; the host check in
 * tests/window_policy_check.c covers the safety cases.
 *
 * Strict gate: a recognized panel timing, stock's OSD group enabled, group
 * format 1 and stock's own window 0 enabled. Window 0 is only programmed, and
 * stock's scene only reported as covered, when every one of them holds.
 * A view-mode switch clears the OSD group or stock's window for a few commits;
 * `settling` lets the page keep its request across those commits but never
 * program a new address and never claim cover. */

enum {
    FM_WINDOW_POLICY_RETIRING = 1u << 0,
    FM_WINDOW_POLICY_MODE = 1u << 1,
    FM_WINDOW_POLICY_EXTENT = 1u << 2,
    FM_WINDOW_POLICY_OSD_OFF = 1u << 3,
    FM_WINDOW_POLICY_FORMAT = 1u << 4,
    FM_WINDOW_POLICY_NO_STOCK = 1u << 5,
    FM_WINDOW_POLICY_STOCK_OWNS = 1u << 6,
};

struct FM_XppWindowPolicy {
    int recognized;    /* the output extent names the LCD or the EVF */
    int mode_covers;   /* REC or SETUP_REC, with no conflicting pending mode */
    int osd_enabled;   /* the OSD layer group enable bit */
    int stock_window;  /* stock's own window 0 enable bit */
    int retiring;      /* the frame is being retired before a mode departure */
    int settling;      /* inside the commits after a panel change */
    /* A stock screen owns the panel while the page is handed off: nothing of
     * the page may program window 0, claim cover or stand in for stock's own
     * frames, so stock's passes present exactly as without the library. */
    int stock_display;
    unsigned int format; /* the OSD group format selector */
};

/* Why the strict gate refuses window 0 (0: it may take the window). */
static inline unsigned int FM_window_policy_reason(const struct FM_XppWindowPolicy *policy)
{
    unsigned int reason = 0;
    if (!policy) return FM_WINDOW_POLICY_EXTENT;
    if (policy->stock_display) reason |= FM_WINDOW_POLICY_STOCK_OWNS;
    if (policy->retiring) reason |= FM_WINDOW_POLICY_RETIRING;
    if (!policy->mode_covers) reason |= FM_WINDOW_POLICY_MODE;
    if (!policy->recognized) reason |= FM_WINDOW_POLICY_EXTENT;
    if (!policy->osd_enabled) reason |= FM_WINDOW_POLICY_OSD_OFF;
    if ((policy->format & 7u) != 1u) reason |= FM_WINDOW_POLICY_FORMAT;
    if (!policy->stock_window) reason |= FM_WINDOW_POLICY_NO_STOCK;
    return reason;
}

/* May the commit program our address and geometry into window 0? */
static inline int FM_window_policy_programs(const struct FM_XppWindowPolicy *policy)
{
    return FM_window_policy_reason(policy) == 0;
}

/* May stock's scene be reported covered (its draws skipped) for this frame? */
static inline int FM_window_policy_covers(const struct FM_XppWindowPolicy *policy)
{
    return FM_window_policy_reason(policy) == 0;
}

/* A panel change may clear the OSD group or stock's window for a few commits.
 * The page keeps its request across them; it does not act on the window. */
static inline int FM_window_policy_keeps_request(const struct FM_XppWindowPolicy *policy)
{
    return policy && !policy->stock_display && policy->settling && policy->recognized &&
        policy->mode_covers && !policy->retiring;
}

#endif
