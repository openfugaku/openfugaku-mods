/* The way back from the screen stock opened for a row to the Focal page, by stock's own UI state words. A part of
 * xt3_stock_handoff.c, which alone includes it, for the bodies whose target names those words
 * (FOCALIZED_XT3_WAY_BACK, xt3_stock_handoff.h); the reads, the typed keys and the spinner are the hand-off's. Every
 * other body gets the empty hooks at the end. xt3_stock_handoff.c has a way back of its own for a menu that is a tree
 * (FOCAL_XT3_HANDOFF_RETURNS); a body has one of the two.
 *
 * DISP/BACK out of the screen stock opened for a row shows stock's list with the row, so the photographer stood in
 * stock's own menu afterwards. Now the Focal page comes back on the row it was left on, with its values read again.
 *
 * Stock's step out of a screen makes the list the open table again on the UI task (X-S10 3.11: the menu operation
 * 0x01ec5678(0x17)) and draws it later: the first present came 0.2 to 0.5 s after it in the emulator. So stock's
 * list being open again is known before it is on the screen:
 * - way_due: the last OK of the hand-off remembers the list it is typed in;
 * - Focalized_xt3StockWayBackKey: a key of the camera's finds the row's screen up: another table is open, or a page or a
 *   question over the list (way_menu_up). Steps back inside stock's screens do not open the list, so they stay stock's;
 * - way_home: the list is open again and nothing over it. The release of the key that did it is where it is seen
 *   first; a present of stock's before that is covered with the spinner, and posts the look to the UI task;
 * - way_read: DISP/BACK is typed until stock's menu is shut, each one after stock took the one before it (another table
 *   is open, or the menu is shut) and never into a shut menu: on the shooting screen it changes the display. Then the
 *   Focal page opens. The reads, the keys and the end after a limit are the hand-off's.
 *
 * FOCUS AREA is no screen of the menu: stock shuts its menu for it. DISP/BACK brings the frame back to the centre, and
 * MENU/OK goes to the shooting screen, where the Focal page comes back. The focus stick opens the same screen from the
 * shooting screen: its MENU/OK opens the page as MENU/OK does there, once stock has left FOCUS AREA.
 *
 * MENU/OK, DISP/BACK, the arrows, the stick, the dials and Q do nothing while stock's menu closes. The shutter, PLAY and
 * a USB cable end the way back and are stock's, and so does a mode stock goes to other than the shooting screen's
 * (power-off). Where it ends short of the shooting screen, or after its time (XT3_WAY_*_MS), stock's menu stays, drawn
 * without the spinner. A hand-off is what starts this, so in stock's own menu DISP/BACK is stock's alone. */
#if FOCALIZED_XT3_WAY_BACK
#if FOCAL_XT3_HANDOFF_RETURNS
#error "two ways back in one build: FOCAL_XT3_HANDOFF_RETURNS on a body whose UI machine states are named"
#endif
#include "xpp_osd_publish.h"

/* DISP/BACK on the FOCUS AREA screen a row opened: 0, stock's (the frame goes back to the centre); 1, it leads back to the
 * row as MENU/OK does, with the frame as it is. */
#ifndef FOCAL_XT3_FOCUS_AREA_BACK_LEAVES
#define FOCAL_XT3_FOCUS_AREA_BACK_LEAVES 0
#endif

enum {
    XT3_WAY_WHOLE_MS = 4000,        /* the way back, from stock's list to the Focal page: 0.3 s in the emulator */
    XT3_WAY_SET_UP_MS = 15000,      /* the same from SET UP, whose menu takes the mode back first: 2.0 to 2.4 s there */
    XT3_KEYS_SHOOTING = 0x06,       /* a state of XT3_MACHINE_KEYS */
    XT3_MACHINE_MENU = 0x47,        /* what is up in stock's menu */
    XT3_MACHINE_SET_UP = 0x48,      /* the same in SET UP's mode, where XT3_MACHINE_MENU stays as it is */
};
enum {
    XT3_WAY_NONE,
    XT3_WAY_DUE,        /* the hand-off's last MENU/OK is typed: the row's screen is to come */
    XT3_WAY_SCREEN,     /* a key of the camera's found it up */
    XT3_WAY_LEAVING,    /* FOCUS AREA: its MENU/OK went to stock, which goes to its shooting screen */
    XT3_WAY_BACK,       /* stock's menu is being closed; the Focal page opens then */
    XT3_WAY_OFF,        /* let go on the way: only the spinner is seen off the screen */
};
/* Stock draws behind its menu: its list came on the screen up to 1.1 s after the DISP/BACK that shut the menu, when the
 * Focal page was open and had no frame yet (X-S10 emulator, 2026-12-27). The spinner stays till then. */
enum { XT3_COVER_NOT, XT3_COVER_WALK, XT3_COVER_PAGE };

extern int Focalized_xt3RootMenuUp(void);
extern void disp_osd_present_request(void); /* one present of the screen as it is (lib/xpp-osd-publish) */

static volatile unsigned char way;          /* XT3_WAY_* */
static volatile unsigned char way_posted;   /* way_look is on its way to the UI task */
static unsigned char way_first_tab;         /* the page opens as for a MENU/OK, not on a row it was left on */
static volatile unsigned char way_covers;   /* XT3_COVER_*: the spinner, until the page can be painted */
static volatile unsigned char page_unseen;  /* the page opened here is not on the LCD yet */
static unsigned int page_before;            /* the last frame shown before it (xpp_osd_publish_acknowledged_sequence) */
static unsigned char way_typing;            /* the next press the key filter sees is the BACK typed here */
static unsigned int way_list, way_mode;     /* the list the row is in, and the UI mode there */
static unsigned int way_list_up;            /* the menu machine's state with that list up and nothing over it */
static unsigned int way_whole;              /* how long the hand-off, or the way back, may take */

/* The hand-off's own. */
static void give_up(void);
static int limit_start(void);
static void send(unsigned int key);
static void settle_later(void);
static void settle_post(void);
static void stop_here(void);

static unsigned int way_whole_ms(void) { return way_whole; }

/* give_up's part: 1, always, it is done here. */
static int way_gave_up(void)
{
    const unsigned int state = way;
    const int arrived = state == XT3_WAY_SCREEN || state == XT3_WAY_LEAVING; /* the row's screen came: its way back stays */
    const int as_left = state != XT3_WAY_BACK || !way_first_tab;
    handoff_active = 0;
    if (!arrived) way = XT3_WAY_NONE;
    xpp_menu_post_forget();
    if (!arrived && state != XT3_WAY_OFF &&
        (as_left ? Focalized_xt3StockHandoffGaveUp() : Focalized_xt3StockHandoffOpenMenu())) {
        handoff_start_ms = now_ms(); /* of the page's own time to its first frame */
        page_before = xpp_osd_publish_acknowledged_sequence();
        page_unseen = 1;
        if (way_covers) way_covers = XT3_COVER_PAGE;
        return 1;
    }
    way_covers = XT3_COVER_NOT;
    /* The ui task's screen request, sent again, gives no present of a list that stands still (X-S10 3.11 emulator, PC
     * AUTO SAVE's list, 2026-12-27). */
    if (menu_open || state >= XT3_WAY_SCREEN) disp_osd_present_request();
    return 1;
}

/* Stock leaves the row's screen and its menu: a way back is over, begun or still to come. */
static void way_stop(void)
{
    page_unseen = 0;
    way = XT3_WAY_NONE;
    way_covers = XT3_COVER_NOT;
    way_typing = 0;
}

/* A hand-off starts. */
static void way_begin(void)
{
    way = XT3_WAY_NONE;
    way_covers = XT3_COVER_NOT;
    way_whole = XT3_HANDOFF_WHOLE_MS;
}

static unsigned int open_table(void) { return *(const volatile unsigned int *)menu_node; }

/* What is up in stock's menu. A page (INFORMATION) or a question (FORMAT) over a list leaves it the open table. */
static unsigned int way_menu_up(void)
{
    return machines()[ui_mode == XT3_MODE_REC ? XT3_MACHINE_MENU : XT3_MACHINE_SET_UP];
}

static void way_due(const struct menu_table *list)
{
    way_list = (unsigned int)(unsigned long)list;
    way_mode = ui_mode;
    way_list_up = way_menu_up();
    way_first_tab = 0;
    way = XT3_WAY_DUE;
}

static int way_mode_kept(void) { return ui_mode == way_mode && !(&ui_mode)[XT3_MODE_PENDING]; }

/* The row's screen is up. Stock shuts its menu for one over the live image, in the shooting screen's mode: FOCUS AREA, and
 * SET UP's EVF and LCD COLOR ADJUSTMENT. */
static int way_screen(void)
{
    if (!menu_open) return ui_mode == XT3_MODE_REC && !(&ui_mode)[XT3_MODE_PENDING] &&
                           machines()[XT3_MACHINE_KEYS] != XT3_KEYS_SHOOTING;
    return way_mode_kept() && (open_table() != way_list || way_menu_up() != way_list_up);
}

/* It was, and stock is back where the row's screen was opened. Asked at each present too. A quick key finds the hand-off
 * still seeing its spinner off the screen (handoff_last): the way back starts all the same. */
static int way_home(void)
{
    if ((way != XT3_WAY_SCREEN && way != XT3_WAY_LEAVING) || !way_mode_kept()) return 0;
    if (way == XT3_WAY_LEAVING) return !menu_open && machines()[XT3_MACHINE_KEYS] == XT3_KEYS_SHOOTING;
    return menu_open && open_table() == way_list && way_menu_up() == way_list_up;
}

/* UI task. */
static void way_start(void)
{
    way_covers = way == XT3_WAY_LEAVING ? XT3_COVER_NOT : XT3_COVER_WALK; /* FOCUS AREA lay over the live image, as the
                                                                             shooting screen does */
    way = XT3_WAY_BACK;
    way_typing = 0;
    way_whole = way_mode == XT3_MODE_REC ? XT3_WAY_WHOLE_MS : XT3_WAY_SET_UP_MS;
    handoff_keys_sent = handoff_last = handoff_settle_reads = handoff_reopened = handoff_untyped = 0;
    handoff_injected_before = xpp_menu_injected_keys;
    handoff_active = limit_start();
    if (handoff_active) settle_post();
    else {
        way = XT3_WAY_OFF;
        give_up();
    }
}
static void way_look(void)
{
    way_posted = 0;
    if (way_home()) way_start();
}

/* The list the last BACK was chosen for is still open. */
static int way_list_open(void) { return menu_open && open_table() == handoff_sent.table; }

/* Stock is in the mode of the row's list or goes to the shooting screen's: it is not being switched off, nor on its way to
 * playback. */
static int way_on_course(void)
{
    const unsigned int next = (&ui_mode)[XT3_MODE_PENDING];
    return (!next || next == XT3_MODE_REC) && (ui_mode == way_mode || ui_mode == XT3_MODE_REC);
}

/* A key is about to go to stock. 0: not this one any more. */
static int way_sends(void)
{
    if (way == XT3_WAY_BACK && !(way_list_open() && way_on_course())) return 0;
    way_typing = way == XT3_WAY_BACK;
    return 1;
}

/* A read of the hand-off's. 1: it was the way back's. */
static int way_read(void)
{
    if (way != XT3_WAY_BACK || handoff_last) return 0;
    if (!way_on_course()) {
        way = XT3_WAY_OFF;
        stop_here();
        return 1;
    }
    if (!Focalized_xt3StockRequestOpen() && (!handoff_keys_sent || handoff_untyped || !way_list_open())) {
        if (menu_open) {
            send(XT3_KEY_BACK); /* its release starts the next read */
            return 1;
        }
        if (ui_mode == XT3_MODE_REC && !(&ui_mode)[XT3_MODE_PENDING]) {
            give_up(); /* the end of the way: the Focal page opens */
            return 1;
        }
    }
    settle_later();
    return 1;
}

int Focalized_xt3StockWayBackKey(unsigned int key, unsigned int phase, int keep)
{
    if (key >= XT3_KEY_CODES && !keep) return 0;
    if (phase != X70_MENU_KEY_PRESS) return phase == X70_MENU_KEY_REPEAT && way == XT3_WAY_BACK && keep;
    if (way_typing) {
        way_typing = 0; /* the BACK typed here */
        return 0;
    }
    if (way == XT3_WAY_DUE || way == XT3_WAY_SCREEN || way == XT3_WAY_LEAVING) {
        if (way_home()) way_start(); /* a second key before stock's list was seen */
        else if (way_screen()) way = XT3_WAY_SCREEN;
        else if (way != XT3_WAY_DUE || !handoff_active) way = XT3_WAY_NONE; /* shooting, or no screen came */
    }
    if (way == XT3_WAY_BACK) {
        /* Never longer than the way back may take, whatever became of its timers. */
        if (keep && handoff_active && !handoff_last && now_ms() - handoff_start_ms < way_whole) return 1;
        way = XT3_WAY_OFF;
        if (handoff_active) stop_here();
        return 0;
    }
#if FOCAL_XT3_FOCUS_AREA_BACK_LEAVES
    if (key == XT3_KEY_BACK && way == XT3_WAY_SCREEN && Focalized_xt3StockFocusArea())
        return !xpp_menu_post_checked_key(XT3_KEY_OK, Focalized_xt3StockFocusArea); /* stock's own key out of it follows */
#endif
    if (key == XT3_KEY_OK && Focalized_xt3StockFocusArea()) {
        way_first_tab = way != XT3_WAY_SCREEN; /* the stick opened it, not a row */
        way_mode = XT3_MODE_REC;
        way = XT3_WAY_LEAVING;
    }
    return 0;
}

/* A key is up. 1: it led out of the row's screen, and the first BACK can be typed. */
static int way_released(void)
{
    if (!way_home()) return 0;
    way_start();
    return 1;
}

/* UI task. The page's first frame is published 0.3 s before it is on the LCD (X-S10 3.11 emulator); the frame of the page
 * before it stays the last one shown until then. */
int Focalized_xt3StockPageUnseen(void)
{
    const unsigned int frame = xpp_osd_publish_acknowledged_sequence();
    if (page_unseen && (!Focalized_xt3RootMenuUp() || (frame && frame != page_before) ||
                        now_ms() - handoff_start_ms >= XT3_WAY_WHOLE_MS)) page_unseen = 0;
    return page_unseen;
}

/* Whether the spinner covers stock's present: while keys are being typed, and otherwise. */
static int way_spins_typing(void) { return way != XT3_WAY_BACK || way_covers; }
static int way_spins(void)
{
    if (way_covers == XT3_COVER_WALK) return way != XT3_WAY_OFF; /* the UI task is opening the page */
    if (way_covers == XT3_COVER_PAGE) {
        if (Focalized_xt3RootMenuUp() && !xpp_osd_publish_published_sequence() &&
            now_ms() - handoff_start_ms < XT3_WAY_WHOLE_MS) return 1;
        way_covers = XT3_COVER_NOT;
    }
    if (!way_home()) return 0;
    if (!way_posted) {
        way_posted = 1;
        if (x70_menu_post(way_look)) { /* nothing would take the spinner off again: stock's list stays, till the next present */
            way_posted = 0;
            return 0;
        }
    }
    return way != XT3_WAY_LEAVING;
}
#else
static inline unsigned int way_whole_ms(void) { return XT3_HANDOFF_WHOLE_MS; }
static inline int way_gave_up(void) { return 0; }
static inline void way_stop(void) {}
static inline void way_begin(void) {}
static inline void way_due(const struct menu_table *list) { (void)list; }
static inline int way_sends(void) { return 1; }
static inline int way_read(void) { return 0; }
static inline int way_released(void) { return 0; }
static inline int way_spins_typing(void) { return 1; }
static inline int way_spins(void) { return 0; }
#endif
