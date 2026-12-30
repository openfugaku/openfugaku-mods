#ifndef FOCALIZED_LOG_H
#define FOCALIZED_LOG_H

/* Focalized UI's event-ring records (lib/log/include/events.def, FocalizedUI_*): stock
 * requests and the presentation's hides and resumes, and each touch gesture's
 * outcome. Records are written on the UI task. */

#include "focal_ui.h"

/* Focalized_Stock_Request reason, in arg1 bits 0..7. */
enum Focalized_LogReason {
    FOCALIZED_LOG_HANDOFF = 1,
};

/* Focalized_Touch outcome, in arg0 bits 24..27. */
enum Focalized_LogTouchOutcome {
    FOCALIZED_LOG_TOUCH_TAP = 1,
    FOCALIZED_LOG_TOUCH_PAN_ENDED,
    FOCALIZED_LOG_TOUCH_PAN_CANCELED,
    FOCALIZED_LOG_TOUCH_PAN_REFUSED,
    FOCALIZED_LOG_TOUCH_PRESENTATION_CANCELED,
};

struct x70_menu_node;

/* A request handed to stock: `parent` and `node` are the row's node and the
 * node it opens (0 when none), `key` the row's key. The first commit of
 * stock's output after it is recorded as Focalized_Stock_Commit. Target only:
 * the session reads its phase and stock's scene. */
void Focalized_logStockRequest(enum Focalized_LogReason reason, const struct x70_menu_node *parent,
                             unsigned int key, const struct x70_menu_node *node);
/* The toolkit's gesture observer records outcomes on `ui`. */
void Focalized_logTouchInstall(struct Focal_UI *ui);
/* The gesture in progress is canceled by a presentation: its cancellation is
 * recorded as FOCALIZED_LOG_TOUCH_PRESENTATION_CANCELED. */
void Focalized_logTouchPresentation(void);

#endif
