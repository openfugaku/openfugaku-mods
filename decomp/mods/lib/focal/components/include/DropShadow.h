#ifndef FOCAL_DROP_SHADOW_H
#define FOCAL_DROP_SHADOW_H

/* A soft shadow under its content, like SwiftUI's shadow modifier. The
 * content's box casts it; the props say how it looks:
 *
 *   FOCAL_DROP_SHADOW("balloon", .color = {0, 0, 0, 96}, .radius = 12,
 *                     .offset_y = 2) {
 *       CLAY(FOCAL_ID("face"), {...}) { ... }
 *   }
 *
 * The shadow wraps the content as Clay lays it out, so content sized to
 * grow takes only its minimum size; give it a fixed or fit size. Place the
 * shadow where the content belongs (floating or in flow) by its parent. The
 * shadow is a blurred box: round corners need a radius at least as large as
 * theirs. */

#include "clay.h"
#include "focal_layer_layout.h"
#include "focal_ui.h"

void Focal_DropShadow_open(struct Focal_LayerShadow shadow);
void Focal_DropShadow_close(void);

#define FOCAL_DROP_SHADOW(name, ...) \
    FOCAL_KEYED(name) \
        for (int focal__shadow = (Focal_DropShadow_open((struct Focal_LayerShadow){__VA_ARGS__}), 1); \
             focal__shadow; Focal_DropShadow_close(), focal__shadow = 0)

#endif
