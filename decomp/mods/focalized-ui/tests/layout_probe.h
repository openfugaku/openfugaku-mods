#ifndef FOCALIZED_LAYOUT_PROBE_H
#define FOCALIZED_LAYOUT_PROBE_H

#include "clay.h"
#include "focal_layout_text.h"
#include "focal_ui.h"

#include <assert.h>
#include <stdlib.h>

struct layout_probe {
    Focal_LayerComponent draw;
    const void *props;
    Clay_RenderCommandArray commands;
};

static inline void layout_probe_step(void *context)
{
    struct layout_probe *probe = context;
    Focal_layoutBegin();
    probe->draw(probe->props);
    probe->commands = Clay_EndLayout(0);
}

/* Run a standalone Clay check with the same identity and theme as a view. */
static inline Clay_RenderCommandArray layout_probe_draw(Focal_LayerComponent draw,
                                                          const void *props)
{
    const size_t bytes = Focal_storageSize();
    void *storage = calloc(1, bytes);
    struct Focal_UI *ui = Focal_create(storage, bytes);
    struct layout_probe probe = {.draw = draw, .props = props};
    assert(ui);
    Focal_step(ui, layout_probe_step, &probe);
    assert(!Focal_error(ui));
    free(storage);
    return probe.commands;
}

/* Inspect the public layout at a coordinate, including transparent boxes. */
static inline Clay_ElementData layout_box_at(float x, float y, float width, float height)
{
    Clay_SetPointerState((Clay_Vector2){x, y}, false);
    Clay_ElementIdArray ids = Clay_GetPointerOverIds();
    for (int32_t i = 0; i < ids.length; ++i) {
        Clay_ElementData data = Clay_GetElementData(ids.internalArray[i]);
        if (data.found && data.boundingBox.width == width && data.boundingBox.height == height)
            return data;
    }
    return (Clay_ElementData){0};
}

#endif
