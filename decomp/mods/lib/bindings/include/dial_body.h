#ifndef CONTROLS_DIAL_BODY_H
#define CONTROLS_DIAL_BODY_H
/* One camera's dials, levers and command dials, for DIAL SETTING. The target
 * names its file (XPP_CONTROLS_DIAL_BODY, e.g. dial_body_xt20.h), which defines
 * Controls_dialBody, and its drawings (XPP_CONTROLS_DIAL_ART, written by
 * focalized-ui/xpp/dial_art.py). The page and its data name no camera. */

enum Controls_DialKind {
    CONTROLS_DIAL,              /* turns to positions, drawn as a wheel */
    CONTROLS_LEVER,             /* a switch over fixed marks */
    CONTROLS_TURN,              /* a command dial: steps through values */
    CONTROLS_PRESS              /* its push: a trigger */
};
enum { CONTROLS_DIAL_POSITIONS = 20 };

/* A lever whose marks stand beside it in fixed places, not round its pivot:
 * the drawing's corner below the title bar, and each mark's dot. */
struct Controls_LeverPlan {
    short art_x, art_y, value_x;
    short dots[CONTROLS_DIAL_POSITIONS][2];
};

struct Controls_DialPlace {
    unsigned char control;      /* FUJIMOD_CONTROL_* */
    unsigned char kind;
    /* The binding whose values the positions always choose among (the drive
     * dial's modes), or 0: any action can be assigned. */
    unsigned char own_action;
    unsigned char drawing;      /* a lever's, DIAL_ART_LEVERS + n */
    unsigned char positions;
    unsigned char lines;        /* the rim has lines at its positions, not dots */
    unsigned char mark_size, mark_bold, mark_radius;
    /* Clockwise as engraved. `marks` are the control catalog's names; `labels`
     * what the page writes instead, or 0. */
    const char *const *marks, *const *labels;
    const short *tenths;        /* of a degree clockwise from the first position */
    unsigned int unnumbered;    /* bit per position with a line but no number */
    const char *name, *title, *stock_text;
    unsigned short stock_glyph;
    /* What the camera itself does with it: in full, and for a narrow row. A
     * command dial's turn depends on a camera setting, whose value picks the
     * name; without one (0) it is the first. */
    unsigned short stock_setting;
    const char *stock_names[2], *stock_briefs[2];
    short marker[4];            /* on the body drawing */
    const struct Controls_LeverPlan *plan;
};

struct Controls_DialBody {
    const struct Controls_DialPlace *places;
    const unsigned char *rows;  /* the overview's places; the command dials share command_row */
    const unsigned char *slots; /* the COMMAND DIALS page */
    unsigned char place_count, row_count, slot_count, command_row;
    unsigned char delete_place; /* the Delete button, listed on FUNCTION (Fn) SETTING */
    const char *slots_title;
};
extern const struct Controls_DialBody Controls_dialBody;
#endif
