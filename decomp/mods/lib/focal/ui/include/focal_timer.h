#ifndef FOCAL_TIMER_H
#define FOCAL_TIMER_H
#include "focal_ui.h"

/* A one-shot component timer, reclaimed with its declaring layer. */
void Focal_Timer(Clay_ElementId id);
void Focal_Timer_start(uint32_t id,
                         double now_ms, unsigned int delay_ms,
                         void (*expired)(void *), void *context);
void Focal_Timer_cancel(uint32_t id);
#endif
