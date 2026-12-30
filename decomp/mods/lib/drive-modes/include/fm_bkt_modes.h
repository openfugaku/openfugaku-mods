#ifndef FM_BKT_MODES_H
#define FM_BKT_MODES_H

#include "fm_event.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_stock.h"

/* A mod drive mode in BKT SELECT (README.md). BKT1 and BKT2 choose separately.
 *
 * The stock BKT SELECT value `like` stays underneath: it is what stock saves and
 * what a start without the card finds. A mode without a baseline runs as that
 * stock bracket (CUSTOM SETTINGS BKT is a FILM SIMULATION BKT whose frames
 * differ). A mode with a baseline replaces the bracket: while the dial stands on
 * its BKT position stock runs the baseline drive, "s", "cl" or "ch", between enter
 * and leave, and the same mode is a value of DRIVE DIAL. */
struct FM_BktMode {
    const char *name;                       /* identifier in SETTINGS.JSN */
    const char *caption;                    /* DRIVE DIAL value; modes with a baseline */
    const struct xpp_menu_text *text;       /* the BKT SELECT row */
    unsigned int badge;                     /* its badge, an XPP_ICON_WORD, or 0 */
    unsigned int mark;                      /* with a baseline: the live view's drive icon, an
                                             * XPP_ICON_WORD of 36x36, or 0 for the baseline's */
    unsigned int like;                      /* a stock BKT SELECT value */
    unsigned char after_like;               /* list it after `like`, else after the stock rows */
    const char *baseline;
    void (*enter)(void);                    /* UI task, REC, on the baseline */
    void (*leave)(void);                    /* UI task, before the next stock drive */
    void (*changed)(void);                  /* optional: a bank took or dropped the mode */
};

enum { FM_BKT_MODE_CAPACITY = 4 };

/* Subscribers register their modes; emitted once, at FM_BootSettings. */
FM_NOTICE_EVENT(FM_BktModesCollect, FM_EVENT_PROVIDER_STARTUP, "", 0, 0);

/* Only from FM_BktModesCollect. `mode` stays in use. Returns 0, -22 for a bad
 * declaration, -17 for a duplicate name or -28 when full. */
int FM_BktMode_register(const struct FM_BktMode *mode);
/* Register the feature `name`'s mode over the single-frame drive with the artwork
 * this library keeps for it; -22: none. */
int FM_BktMode_registerSingleFrame(const char *name, void (*enter)(void), void (*leave)(void));
/* The same over the slow continuous drive, for a feature whose burst is one picture. */
int FM_BktMode_registerContinuous(const char *name, void (*enter)(void), void (*leave)(void));

/* The dial's BKT position in use holds `mode` (a mode without a baseline), or
 * `mode` is entered (one with a baseline). Any task. */
int FM_BktMode_active(const struct FM_BktMode *mode);

/* The BKT SETTING page: the .parent of a mod's page item (up to 8 rows). */
extern struct xpp_menu_list xpp_menu_bkt_node;

#endif
