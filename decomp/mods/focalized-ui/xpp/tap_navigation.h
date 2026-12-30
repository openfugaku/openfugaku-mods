#ifndef FM_XPP_FOCAL_TAP_NAVIGATION_H
#define FM_XPP_FOCAL_TAP_NAVIGATION_H

#include "xpp_menu_lists.h"
#include "sections.h"
#include "tab_walk.h"

enum {
    XPP_FOCAL_TAP_NONE = 0,
    XPP_FOCAL_TAP_TAB,
    XPP_FOCAL_TAP_ROW,
    XPP_FOCAL_TAP_OPTION,
    XPP_FOCAL_TAP_BACK,
    /* X70 model: Focal owns the rail and rows; stock is steered beneath. */
    XPP_FOCAL_TAP_PARK,  /* stock onto Focal's tab (list row or inside), so its UI mode matches */
    XPP_FOCAL_TAP_OPEN,  /* stock onto raw row (target & 0xff) of tab (target >> 8), then OK */
    XPP_FOCAL_TAP_CLOSE, /* stock back to its tab list, then BACK: the menu closes */
    XPP_FOCAL_TAP_Q_TILE,
    XPP_FOCAL_TAP_Q_DIAL,
    XPP_FOCAL_TAP_QEDIT_SLOT,
    XPP_FOCAL_TAP_FN_FOCUS,
    XPP_FOCAL_TAP_FN_OPEN,
    XPP_FOCAL_TAP_REFUSED, /* Keep Focal's page after an unverified stock move. */
};
struct xpp_focal_tap_nav {
    unsigned int kind, target;
    const void *origin_table;
    unsigned int origin_key;
    unsigned int started_ms, steps, retries;
    unsigned int in_flight, sent_code, press_seen, release_seen, ok_sent;
    unsigned int sent_ms, sent_key, sent_row, sent_osd_screen;
    const void *sent_table;
    unsigned int wait_until_ms, waiting_mode;
    unsigned int mode_switched; /* stock's mode was changed for this target */
    int dial_steps;
    /* Q editor opens its slot on arrival. PARK holds the requested menu
     * row plus one until stock finishes moving to the tab. */
    unsigned int open_on_focus;
    /* XPP_FOCAL_TAP_OPEN: the last OK enters a section (its table follows). */
    unsigned int entering;
    const void *live_option_table;
    unsigned int live_option_raw;
    struct menu_row sent_entry;
    struct FM_XppFocalStockTarget stock_target;
    /* A cursor key moved within the same stock table and chained the next key
     * without the table settle; the next non-cursor key (or OK) settles first. */
    unsigned int unsettled;
};
extern struct xpp_focal_tap_nav xpp_focal_tap;


extern unsigned int xpp_focal_own_ready, xpp_focal_qedit_mode, xpp_focal_steer_pending;
extern unsigned int xpp_focal_seen_injected_keys, xpp_focal_drop_injected_code;
void xpp_focal_open_confirmation_from_node(void);
int xpp_focal_tap_holds_page(void);

void xpp_focal_follow(void);
void xpp_focal_input_sound(void);
void xpp_focal_own_activate(void);
void xpp_focal_own_option_choose(unsigned int row);
void xpp_focal_own_option_close(void);
void xpp_focal_own_section_activate(void);
void xpp_focal_own_section_back(void);
int xpp_focal_page_choice(unsigned int row);
void xpp_focal_steer_tab(void);
void xpp_focal_tap_arm(unsigned int ms);
void xpp_focal_tap_disarm(void);
void xpp_focal_tap_reset(void);
void xpp_focal_tap_cancel(int drop_unseen);
void xpp_focal_tap_start(unsigned int kind, unsigned int target);
void xpp_focal_tap_start_open(unsigned int tab, unsigned int visible);
void xpp_focal_tap_step(void);
/* Whether this kind of walk may not take stock to the tab from its present mode. */
int xpp_focal_walk_refused(unsigned int kind, unsigned int tab);

void FM_XppFocal_tapRow(unsigned int row);
void FM_XppFocal_tapOption(unsigned int row);
unsigned int FM_XppFocal_tapOptionRow(unsigned int cursor);
void FM_XppFocal_tapBack(void);
void FM_XppFocal_tapQTile(unsigned int tile);
void FM_XppFocal_tapQDial(int steps);
int FM_XppFocal_tapQBusy(void);
void FM_XppFocal_tapQEditSlot(unsigned int slot);
int FM_XppFocal_tapSeeking(void);
int FM_XppFocal_tapTakeReveal(void);
int FM_XppFocal_tapDismissing(void);

#endif
