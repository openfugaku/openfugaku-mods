#ifndef FOCAL_SHEET_INTERNAL_H
#define FOCAL_SHEET_INTERNAL_H
#include "focal_sheet.h"
/* Internal decision seam for replaying native release observations. */
enum Focal_SheetDetent Focal__Sheet_decision(float height, float minimized_height,
                                              float offset, float velocity);
#endif
