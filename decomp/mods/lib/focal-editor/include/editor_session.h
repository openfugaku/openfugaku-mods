/* One editor session: the model on the RAW develop driver. */
#ifndef FM_FOCAL_EDITOR_SESSION_H
#define FM_FOCAL_EDITOR_SESSION_H

#include "editor_model.h"
#include "fm_raw_develop.h"

/* The driver's state into the model: the photo's values once, then what is developing and stored. */
void FM_EditorSession_sync(struct FM_EditorModel *m, const struct FM_RawDevelop *rd);
/* Develops what the screen shows, when that changed. Saves the next of m->save_queue when the driver
 * is free. Call it after every input and step. */
void FM_EditorSession_push(struct FM_EditorModel *m, struct FM_RawDevelop *rd);

#endif
