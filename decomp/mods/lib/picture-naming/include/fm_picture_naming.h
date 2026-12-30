#ifndef FM_PICTURE_NAMING_H
#define FM_PICTURE_NAMING_H
#include <stdbool.h>
#include "fm_event.h"

enum { FM_PICTURE_FOLDER_CHARACTERS = 5 };

/* Gives the five characters after the number of the folder a new picture goes to, [A-Z0-9_]; false leaves them to
 * stock. Asked on stock's saving tasks for a single picture, the first of a series and the start of a movie. */
typedef bool (*FM_PictureFolderSource)(char characters[FM_PICTURE_FOLDER_CHARACTERS]);
/* One feature supplies the folder. Stock numbers it: other characters than the newest folder's start the next number,
 * with file 0001. TEARDOWN gives stock its own characters back. */
void FM_PictureNaming_supplyFolder(FM_PictureFolderSource source);

/* Both strings are borrowed until the handler returns. The file is not yet
 * readable. Copy the path now and verify the saved file off the recording task. */
struct FM_PictureNamed {
    const char *path;
    const char *extension;
};
FM_EVENT(FM_PictureNamed, FM_EVENT_TASK, "recording task", FM_EVENT_MAY_SCHEDULE, 0);

/* Opt-in 10-aligned strict-DCF grouped still filenames for multi-frame bracket shots.
 * OFF by default: stock DCF filenames and counters remain untouched while disabled. */
void FM_PictureNaming_setBracketGroupedNames(bool enabled);
bool FM_PictureNaming_bracketGroupedNamesEnabled(void);
#endif
