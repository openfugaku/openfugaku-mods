#ifndef FOCAL_CARET_H
#define FOCAL_CARET_H

/* A text caret: an I-beam that blinks as iOS's does, on for about half a
 * second, then fading out and back once a second. It holds steady while the
 * text changes or the caret moves: change `rest` whenever either happens.
 * The caller places it (in flow or floating). */

#include "clay.h"
#include "focal_ui.h"
#include <stdint.h>

struct Focal_CaretProps {
    Clay_Color color;
    float width, height;
    uint32_t rest;
};

void Focal_Caret(struct Focal_CaretProps props);
#define FOCAL_CARET(name, ...) FOCAL_KEYED(name) Focal_Caret((struct Focal_CaretProps){__VA_ARGS__})

#endif
