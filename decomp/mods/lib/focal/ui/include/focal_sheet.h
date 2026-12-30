#ifndef FOCAL_SHEET_H
#define FOCAL_SHEET_H

#include "focal_ui.h"

enum Focal_SheetDetent {
    FOCAL_SHEET_HIDDEN,
    FOCAL_SHEET_MINIMIZED,
    FOCAL_SHEET_FULL,
};

struct Focal_SheetProps {
    uint8_t detent;
    float height;
    float minimized_height;
    uint32_t focus_id;
    uint32_t scroll_id;
    void (*on_detent)(void *context, enum Focal_SheetDetent detent);
    void (*on_dismissed)(void *context);
    /* Called during placement and motion with the current offset below FULL. */
    void (*on_position)(void *context, struct Focal_LayerTree *tree, float offset, float height);
    void *context;
};

/* Appearance of the sheet's full-sized panel. Its visible top is the strip
 * when minimized; the body remains laid out while the sheet moves out. */
struct Focal_SheetStyle {
    Clay_Color background;
    Clay_CornerRadius corner_radius;
    Clay_BorderElementConfig border;
    Clay_Padding padding;
    float inset;                  /* from the screen's left and right edges */
    Clay_Color grabber;           /* the capsule centered at the top; none when clear */
    int16_t z;
};

int Focal_Sheet_open(Clay_ElementId id, const struct Focal_SheetStyle *style,
                     const struct Focal_SheetProps *props);
void Focal_Sheet_close(void);
#define FOCAL_SHEET(name, style, ...) \
    for (int focal__sheet = Focal_Sheet_open(FOCAL_ID(name), (style), \
             &(struct Focal_SheetProps){__VA_ARGS__}); \
         focal__sheet; focal__sheet = (Focal_Sheet_close(), 0))

#endif
