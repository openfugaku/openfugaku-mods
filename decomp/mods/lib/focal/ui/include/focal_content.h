#ifndef FOCAL_CONTENT_H
#define FOCAL_CONTENT_H

#include "focal_ui.h"

/* A fixed-frame container whose content can lay out independently. The
 * component reads current data through context, which must remain valid
 * until the container is next declared or removed. */
void Focal_Content(Clay_ElementId id, Focal_LayerComponent component,
                   const void *context, Clay_ElementDeclaration definition);
/* Request placement of this container's content, without declaring its
 * ancestors. The container's frame still comes from its parent's layout. */
void Focal_Content_refresh(uint32_t id);

#endif
