#ifndef FOCUS_STACKING_H
#define FOCUS_STACKING_H

#include <stdint.h>

/* RESIZE called the handler: whether the automatic flow after FOCUS BKT started it, and for a series to stack or to
 * refuse. Ends that flow. */
enum FocusStacking_Auto { FocusStacking_Auto_NONE, FocusStacking_Auto_STACK, FocusStacking_Auto_REFUSED,
                          FocusStacking_Auto_CANCELED };
/* `shots`: how many shots the series that ended has. */
enum FocusStacking_Auto FocusStacking_takeAuto(unsigned int *shots);

/* From the end of a series to stack until its stack is shown or the camera is back in shooting, the camera is held. */
enum FocusStacking_Hold { FocusStacking_Hold_NONE, FocusStacking_Hold_OPENING, FocusStacking_Hold_RESIZING,
                          FocusStacking_Hold_STACKING, FocusStacking_Hold_NOTICE };
enum FocusStacking_Hold FocusStacking_holding(void);
/* A key while the notice of a stack not saved is shown: back to shooting. */
void FocusStacking_noticeSeen(void);
/* Whether the saved stack is shown, as the flow showed it, until a key or leaving playback. */
int FocusStacking_stackShown(void);
/* DISP/BACK while holding: before the stack starts, it is canceled as it starts. */
void FocusStacking_back(void);

/* The stacking task: the stack was saved, canceled, or failed, which is shown until a key. */
enum FocusStacking_End { FocusStacking_End_SAVED, FocusStacking_End_CANCELED, FocusStacking_End_FAILED };
void FocusStacking_ended(enum FocusStacking_End end);

/* What the band says besides the progress. */
enum FocusStacking_Message { FocusStacking_Message_NONE, FocusStacking_Message_SKIPPED, FocusStacking_Message_MOVED,
                             FocusStacking_Message_NOT_SAVED };
/* The shots done so far, the farthest one first, of `total`, 0 until the series is found; the steps of the next shot
 * done so far (fitted, aligned), of FOCUS_STACKING_SHOT_PARTS; and the shots left out. */
#define FOCUS_STACKING_SHOT_PARTS 3u
struct FocusStacking_Progress {
    unsigned int done, total, part, skipped;
    enum FocusStacking_Message message;
};
/* 2 while a stack is made, 1 while the flow after FOCUS BKT holds or the band has a message, else 0. */
int FocusStacking_progress(struct FocusStacking_Progress *progress);
/* The band's text at `at`: the progress, or why the stack was not saved, or the shots left out of the shown one. Returns the
 * end, with no 0 written there; the text is shorter than FocusStacking_title, where it goes once drawn. */
char *FocusStacking_text(char *at, const struct FocusStacking_Progress *now);
/* The bar: the steps done, and in `of` all of them, 0 when the band has none. */
unsigned int FocusStacking_steps(const struct FocusStacking_Progress *now, unsigned int *of);
/* The title and the bar's steps last drawn, for USB readback. */
extern char FocusStacking_title[32];
extern volatile unsigned int FocusStacking_barSteps;
/* The stacking task: the progress changed; raises or dismisses the FOCUS STACKING band (processing.c, processing_band.c). */
void FocusStacking_progressed(void);

/* The stack so far, reduced for the screen, while it is made. */
#define FOCUS_STACKING_PREVIEW_WIDTH 360u
#define FOCUS_STACKING_PREVIEW_HEIGHT 240u
/* The stacking task: the preview in `pixels` changed; they stay until the stack ends (processing.c). */
void FocusStacking_previewed(const uint32_t *pixels);

#endif
