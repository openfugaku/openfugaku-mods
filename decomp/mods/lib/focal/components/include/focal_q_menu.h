/* The Q (quick) menu's data as its screen draws it: sixteen tiles with the
 * artwork of each tile's current value, the focused tile's title and value
 * list, and the footer hints.
 *
 * A body's stock Q supplies the data: the X-Processor Pro bodies read their
 * stock Q table in lib/focal/xpp-menu-model/xpp/q.c, the X70 reads its own menu tree in
 * focalized-ui/q_menu_x70_110.c. The screen that draws it is shared
 * (focalized-ui/q_menu_view.c), so both bodies look the same. Read-only: every
 * key and setting write stays stock's. */
#ifndef FOCAL_Q_MENU_H
#define FOCAL_Q_MENU_H

#include "focal_footer.h"
#include "focal_list_page.h"

enum Focalized_QValueKind {
    FOCALIZED_Q_VALUE_NONE,
    FOCALIZED_Q_VALUE_VECTOR,
    FOCALIZED_Q_VALUE_GLYPH,
    FOCALIZED_Q_VALUE_TEXT,
    /* A slot assigned the empty choice: a dim "+" (assign it in the Q editor). */
    FOCALIZED_Q_VALUE_EMPTY,
    /* Highlight and shadow tone (`tone`): a small curve and the two values. */
    FOCALIZED_Q_VALUE_TONE,
};

/* Side by side; or as stock draws a small badge over its value: two glyphs of one canvas, stacked where their ink would
 * run into each other (ISO over 400), or a badge at the upper left over words (S.S. over AUTO). */
enum Focalized_QPieces { FOCALIZED_Q_PIECES_BESIDE, FOCALIZED_Q_PIECES_CANVAS, FOCALIZED_Q_PIECES_OVER_WORDS };

/* A value or badge image: its size on the screen, and its text when the value
 * has none. */
struct Focalized_QArtwork {
    unsigned int id, width, height;
    /* The painted columns of a stock artwork canvas: stock's canvases are
     * mostly empty plate, so a body that measures them draws only `ink`
     * pixels from `left` on. Both 0 draws the whole canvas. A text number
     * (a mod's value beside its logo) instead stands as stock's digits do:
     * its ink rows `left`..`left + ink` of a `height` px piece. */
    unsigned int left, ink;
    /* Stock's spacing between a value's two pieces, which their trimmed
     * canvases would otherwise lose; 0 for a value drawn from one piece. */
    unsigned int gap;
    struct Focal_Text text;
    unsigned char kind;
    /* The stock place's three colors, which the atlas keys with the ID and
     * height; 0 when the artwork's ID supplies its own colors. */
    unsigned int paint_set;
    /* Stock's palette-overridden indicator artwork carries its ink; a tile
     * dimming a held value leaves it white. */
    unsigned char fixed_ink;
    /* FOCALIZED_Q_VALUE_TONE: highlight, shadow in half steps. */
    signed char tone[2];
    /* A mod number's setting badge (its logo), drawn as the label piece. */
    unsigned int badge;
    /* Artwork drawn over this piece from its top left: columns
     * overlay_left..+overlay_ink of overlay at overlay_width by height
     * (ISO AUTO<n>'s box above its maximum ISO's digits). */
    unsigned int overlay;
    unsigned short overlay_width, overlay_left, overlay_ink;
    /* The width a text value beside its badge may take (0: its own): a
     * longer one condenses, then stacks on two lines at a space, or shrinks. */
    unsigned short room;
    /* On a value's first piece, a glyph: how it stands with the second (enum Focalized_QPieces). */
    unsigned char pieces;
};

struct Focalized_QContent {
    struct Focal_Row title;
    struct Focal_FooterHint hints[2];
    struct Focalized_QArtwork tiles[16][2];
    /* Stock dims a tile whose setting another setting holds. */
    unsigned char held[16];
    unsigned char text_size; /* compact, fitted Q text, or 0 for the artwork-size default */
    unsigned int focused;
    /* A set of fewer tiles, or one that stands about another line: how many tiles there are, in how many columns, and
     * the middle of their rows below the title. `middle` 0: sixteen, where the page has them. */
    unsigned char count, columns;
    unsigned short middle;
};

#define FOCALIZED_Q_VALUES 64u
/* A tile's values in the order its dial steps through them (+1 is next). */
struct Focalized_QValues {
    unsigned int setting, count;
    unsigned int current; /* index of stock's value; count when it is not listed */
    unsigned int keys[FOCALIZED_Q_VALUES];
};

/* Q's tiles, title, hints and each tile's current value artwork. */
void Focalized_qRead(struct Focalized_QContent *out);
/* Q tile `tile`'s title, as the title bar shows it while the tile is focused. */
void Focalized_qTitle(unsigned int tile, struct Focal_Row *out);
/* The values Q tile `tile`'s dial steps through, and stock's current one. */
void Focalized_QValues(unsigned int tile, struct Focalized_QValues *out);
/* The tile stock's Q cursor is on. */
unsigned int Focalized_qFocused(void);
/* Put stock's Q cursor on `tile`. */
void Focalized_qFocus(unsigned int tile);
/* One native dial step of the focused tile: +1 next, -1 previous. 1 when
 * stock took it, 0 while its pending-change gate refuses. */
int Focalized_qAdjust(int direction);
/* One step of the dial: applied even while a frame is in flight. A body whose swipes step the value (FOCALIZED_Q_STEPS)
 * has it. */
void Focalized_qStep(int direction) __attribute__((weak));
/* Value `key` of `setting` as its Q tile draws it. Firmware-specific. */
void Focalized_qValueArtwork(unsigned int setting, unsigned int key,
                             struct Focalized_QArtwork out[2]);
/* 1 when `id` is artwork a Q value or tile handed out (stock menu artwork that
 * takes the Q value palette rather than its own colors). */
int Focalized_qArtwork(unsigned int id);
/* 1 when this body's values are filled plates with cut-out letters, which the
 * focused tile draws on the picker's well rather than on the grid's raised
 * face; 0 when they are ink and draw on the face. */
int Focalized_qBodyValueWell(void);
/* 1 when `label` paints wholly above `number` (ISO's letters over its
 * digits): Q's strip then moves the number across the whole tile under the
 * still label rather than through a window beside it. */
int Focalized_qBodyLabelAbove(const struct Focalized_QArtwork *label,
                              const struct Focalized_QArtwork *number);

#endif
