#ifndef FOCAL_LAYOUT_TEXT_H
#define FOCAL_LAYOUT_TEXT_H

#include "focal_layer_layout.h"
#include <stdint.h>

/* Start a layout pass's text arena (a Focal_LayerLayoutHooks pass_begin). */
void Focal_layoutPassBegin(struct Focal_LayerLayout *layout, uint16_t index, void *context);
/* Start the text arena and Clay's layout. */
void Focal_layoutBegin(void);
/* `bytes` bytes of text that live until the layout's commands are stored,
 * for strings a component builds while laying out; 0 when the layout's text
 * arena is full. */
char *Focal_layoutText(unsigned int bytes);
/* A Clay_String copied into this pass's text arena. Clay reads a declared
 * string when the pass's commands are stored, after the declaring component
 * returns; text in a stack frame or by-value props would dangle. Use this at
 * CLAY_TEXT sites whose text does not live in static storage or a state
 * record. */
Clay_String Focal_text(const char *utf8, unsigned int length);
int Focal_layoutTextOverflowed(void);
/* A layout nested in the current one (a row cell) keeps the text the outer
 * layout has built: release returns the arena to the mark. */
struct Focal_LayoutTextMark {
    unsigned int used, overflow;
};
struct Focal_LayoutTextMark Focal_LayoutTextMark(void);
void Focal_layoutTextRelease(struct Focal_LayoutTextMark mark);

#endif
