/* Strokes.h where the draw target is not OpenGL ES (the X-Processor 5
 * picture drawer): there is no stroke layer, so a pass gets no stroke room
 * and a screen that asks for strokes draws none. */
#include "Strokes.h"

struct Focal_StrokeList *Focal_StrokeList_reserve(unsigned int capacity)
{
    (void)capacity;
    return 0;
}

void Focal_Strokes(Clay_ElementId id, const struct Focal_StrokeList *list,
                   float width, float height, int z_index)
{
    (void)id;
    (void)list;
    (void)width;
    (void)height;
    (void)z_index;
}
