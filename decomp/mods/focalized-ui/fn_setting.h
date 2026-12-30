#ifndef FOCALIZED_FN_SETTING_H
#define FOCALIZED_FN_SETTING_H

/* FUNCTION (Fn) SETTING's page and its assignment sheet, for every body.
 *
 * The page is the camera body beside the buttons: the body supplies its own
 * stock diagram artwork and placement, the layer stock draws over it while the
 * cross keys are Fn buttons, and how the focused button is marked — stock
 * artwork per button on the X70, a filled box on the control on the X-T20. */

#include "focal_list_page.h"
#include "Line.h"
#include "clay.h"
#include "focal_footer.h"
#include "fm_id.h"

/* One-pixel row of a button's shape, in diagram coordinates. */
struct Focalized_FnSpan {
    unsigned short x, y, width;
};

/* The focused button's marker in diagram coordinates, for bodies that draw
 * a filled mark over the control: its bounds, filled whole when `spans` is 0
 * and otherwise only the rows inside the button's shape. */
struct Focalized_FnMarker {
    short x, y, w, h;
    Clay_Color color;
    const struct Focalized_FnSpan *spans;
    unsigned short span_count;
};

struct Focalized_FnDiagram {
    unsigned int artwork;            /* the body diagram (a stock catalog id) */
    unsigned int leaders;            /* stock's leaders layer, drawn above it */
    const unsigned int *markers;     /* per-button marker artwork, or 0 */
    unsigned char marker_count;
    /* The diagram's box in screen coordinates. A top of zero places it
     * below the title. rows_top is the first row's top edge on screen. */
    unsigned short left, top, width, height;
    unsigned short rows_top;
    /* The rows' pitch where the page lists more buttons than stock does; 0 is
     * stock's. */
    unsigned short row_pitch;
    /* Whether stock draws the leaders layer now (the X70: the cross keys are
     * Fn buttons). 0: always when `leaders` is set. */
    int (*leaders_drawn)(void);
    /* The focused button's box, for a body that marks the control itself. */
    int (*marker_box)(unsigned int slot, struct Focalized_FnMarker *out);
    /* Stock's page draws a leader from the focused button's row to its
     * marker; a body whose markers are boxes asks for one. */
    unsigned char leader;
    Clay_Color leader_color;
    float leader_width;
    /* Where the leader turns from its row toward the button, as stock's X70
     * leaders do; 0 draws it straight. */
    unsigned short leader_bend;
};

/* What this body draws, or 0 when it has no diagram. */
const struct Focalized_FnDiagram *Focalized_fnDiagram(void) __attribute__((weak));

/* The title resource the assignment sheet shows for the button `row` holds the
 * function for; 0 leaves the sheet untitled. */
unsigned int Focalized_fnSlotTitle(FM_MenuId row) __attribute__((weak));

/* The buttons as slots, for the sheet's tags and SWAP WITH A BUTTON: which one
 * the row `row` is, what each holds (a choice key), its name, and a write that
 * needs no open list. A body without them shows the plain list. */
int Focalized_fnSlot(FM_MenuId row) __attribute__((weak));
unsigned int Focalized_fnSlots(void) __attribute__((weak));
uint32_t Focalized_fnHeld(unsigned int slot) __attribute__((weak));
void Focalized_fnSlotName(unsigned int slot, struct Focal_Text *out) __attribute__((weak));
int Focalized_fnAssign(unsigned int slot, uint32_t key) __attribute__((weak));
/* The button whose function list stock has open as `list`, or -1. */
int Focalized_fnListSlot(const void *list) __attribute__((weak));

/* The same sheet for a button held on the shooting screen, over the live image:
 * the body reads its list's rows and says what a choice and BACK do. */
struct Focalized_AssignmentSource;
int Focalized_fnHeldOpen(const struct Focalized_AssignmentSource *choices, unsigned int count, unsigned int slot);
void Focalized_fnHeldScreen(unsigned int slot, void (*chosen)(void *, unsigned int),
                            void (*dismissed)(void *), int presented);

/* The sheet's SET and CANCEL hints in stock's own words, or 0 for the plain
 * words a body without stock's hint caption shows. */
const struct Focal_FooterHint *Focalized_fnHints(void) __attribute__((weak));

#endif
