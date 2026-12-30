/* The camera's own movie live view, for a feature that gives it another shape. */
#pragma once

#include <stdint.h>

#include "fm_event.h"

/* Stock is about to read entry `index` of its table of sensor modes, as it does
 * when a view or a recording starts. One of its lookups has no index of its own
 * and gives whatever the register holds; it follows one that has. */
struct FM_MovieViewModeRead { uint32_t index; };
FM_EVENT(FM_MovieViewModeRead, FM_EVENT_TASK, "exposure and live view tasks", 0, 0);

/* Stock has worked out how many sensor columns the picture leaves out as a
 * margin. A subscriber may raise *columns; the rows follow from the shape. */
struct FM_MovieViewMarginAsked { uint32_t *columns; };
FM_EVENT(FM_MovieViewMarginAsked, FM_EVENT_TASK, "live view task", 0, 0);

/* A framing grid (GRID 9, GRID 24) asks where the 16:9 movie picture is on the
 * screen. A subscriber that shows a 3:2 picture sets *is32. Other guides and
 * the focus frame do not ask. */
struct FM_MovieViewGridAsked { int *is32; };
FM_EVENT(FM_MovieViewGridAsked, FM_EVENT_TASK, "UI task", 0, 0);

/* While claiming a local preview buffer, protect a submitted picture
 * until scanout catches up. Leave *picture null for normal allocation. */
struct FM_MovieViewPendingAsked { const void **picture; };
FM_EVENT(FM_MovieViewPendingAsked, FM_EVENT_TASK, "live view slot lock", 0, 0);
