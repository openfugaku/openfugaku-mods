#ifndef FOCALIZED_DIAL_ART_H
#define FOCALIZED_DIAL_ART_H
#include "focal_ui.h"

/* The camera's drawings (dial_body.h): the body from above, the face its dials
 * share, then its levers. */
enum { DIAL_ART_BODY, DIAL_ART_DIAL, DIAL_ART_LEVERS };
enum { DIAL_ART_MARKS = 20 };

/* What a dial has engraved on its rim at one position. */
struct Focalized_DialMark {
    short sixteenths;           /* of a degree, clockwise from the first position */
    unsigned char kind;         /* DIAL_MARK_* */
    unsigned char bright;
};
enum { DIAL_MARK_DOT, DIAL_MARK_LINE, DIAL_MARK_SHORT_LINE };

struct Focalized_DialArt {
    /* Degrees clockwise the turning parts stand at. Read when drawn, so motion
     * writes it and redraws the layer (Focal_Layer_redraw) without a layout. */
    const volatile float *turn;
    unsigned char drawing, mark_count;
    /* Where it stands on the screen at rest, or 0: a page still sliding there
     * draws it with hard edges, a third of the work of each frame. */
    float rest_x;
    struct Focalized_DialMark marks[DIAL_ART_MARKS];
};

/* An element of the drawing's own size at the parent's (x, y). */
void Focalized_DialArt(Clay_ElementId id, const struct Focalized_DialArt *art, float x, float y);
float Focalized_dialSin(float degrees);
float Focalized_dialCos(float degrees);
#endif
