/* Bodies without a touch panel: the touch frame never comes, so nothing
 * attaches and no finger is ever down (../include/focal_gesture.h). */
#include "focal_ui.h"

uint16_t Focal_Gesture_attach(uint32_t id, uint8_t kind, uint8_t flags,
                              Focal_GestureAction action, void *context)
{
    (void)id; (void)kind; (void)flags; (void)action; (void)context;
    return FOCAL_GESTURE_NONE;
}

void Focal_Gesture_requireFailure(uint16_t waiting, uint16_t required) { (void)waiting; (void)required; }
void Focal_Gesture_simultaneous(uint16_t a, uint16_t b) { (void)a; (void)b; }
void Focal_Gesture_minimumDuration(uint16_t long_press, float ms) { (void)long_press; (void)ms; }
void Focal_Gesture_panSlop(uint16_t pan, float touch, float pointer) { (void)pan; (void)touch; (void)pointer; }
void Focal_Gesture_cancel(void) {}
int Focal_Touch_down(void) { return 0; }
const struct Focal_Touch *Focal_Touch(unsigned int index) { (void)index; return 0; }

void Focal_Gesture_frame(struct Focal_UI *ui, const struct Focal_TouchFrame *frame) { (void)ui; (void)frame; }
void Focal_Gesture_hover(struct Focal_UI *ui, float x, float y, int inside)
{
    (void)ui; (void)x; (void)y; (void)inside;
}
void Focal_Gesture_passEnd(struct Focal_UI *ui, uint16_t index, uint32_t pass) { (void)ui; (void)index; (void)pass; }
void Focal_Gesture_reclaim(struct Focal_UI *ui) { (void)ui; }
void Focal_Gesture_reset(struct Focal_UI *ui) { (void)ui; }
uint32_t Focal_GestureAttachment_peak(const struct Focal_UI *ui) { (void)ui; return 0; }
