/* The Q page's state between frames (q_menu_view.c). It lives apart from the
 * page's drawing so that closing Q and asking whether the strip still steps
 * stock never enter the page's code: on the X-T20 that code is cold text,
 * entered only through its declared page pointers. */
#ifndef FOCALIZED_Q_MENU_VIEW_STATE_H
#define FOCALIZED_Q_MENU_VIEW_STATE_H

#include "focal_q_menu.h"
#include <stdint.h>

#define Q_NO_TILE 16u
#define Q_NO_KEY UINT32_MAX

struct Focalized_QViewState {
    /* The focused tile's values, scrolled through by its strip: a
     * horizontal scroll view and centered lazy list, as a picker wheel. */
    struct Focalized_QValues values;
    unsigned int strip_tile; /* the tile whose strip the page declares */
    uint32_t strip_id;
    /* The value the strip settled on until stock holds it, and the
     * direction stock steps toward it. */
    unsigned int wanted_key;
    int drive_direction;
    /* A tile without the strip that a horizontal pan began on. */
    unsigned int dragged_tile;
    /* Steps mode: the pan's tile and how many values its finger has passed. */
    unsigned char steps;
    unsigned int swipe_tile;
    int swipe_at;
    /* The page is moving the strip's focus to stock's value (not the user). */
    unsigned char following;
    /* Every tile's title is prepared once per opening, so moving between
     * tiles lays each title out at its final metrics. */
    unsigned char titles_prepared;
    /* When the strip tile's values start with the same piece (its setting's
     * name: stock's NR, Color or ISO badge) the tile draws that piece still
     * and the strip moves only what follows it, in a window beside it. */
    unsigned char still;
    struct Focalized_QArtwork label;
    unsigned int label_space, window_width, window_height;
    /* The label paints above every number (ISO): the strip spans the tile. */
    unsigned char label_above;
    /* Where the label stands from the tile's left: where the tile drew it
     * centred with the value it had when it took focus, so focusing moves
     * nothing; it stays there while the values change. */
    float anchor;
    unsigned char anchor_due;
    unsigned int still_setting, still_count, still_first, still_last;
    unsigned short number_width[64];
};

extern struct Focalized_QViewState Focalized_qViewState;

#endif
