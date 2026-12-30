/* A frame selector over stock's playback display. The menu adapter supplies
 * the operation's labels and actions; the owner (MenuFrames.c) keeps the
 * selector's state and receives its events through a delegate. */
#ifndef FOCALIZED_FRAMES_H
#define FOCALIZED_FRAMES_H

#include "focal_footer.h"
#include "focal_list_page.h"
#include "direct_actions.h"
#include "menu_model.h"
#include "clay.h"

enum Focalized_FramesMode {
    FOCALIZED_FRAMES_ERASE,
    FOCALIZED_FRAMES_PROTECT,
};

struct Focalized_Frames {
    unsigned char mode;           /* enum Focalized_FramesMode */
    unsigned int title;           /* text resource; its glyph is the title's icon */
    const char *title_suffix;     /* operation row appended to the title */
    struct Focal_FooterHint ok, ok_protected, back, back_marked, back_one;
    unsigned int question_title;
    const char *question_marked, *question_one;
    unsigned int accept, cancel;
    unsigned int badge;           /* text resource whose icon marks a protected frame */
};

/* The owner's record holds the mark bitmap and passes it to open as `marks`. */
#define FOCALIZED_FRAME_MARKS 9999u
#define FOCALIZED_FRAME_MARK_BYTES ((FOCALIZED_FRAME_MARKS + 7u) / 8u)

enum Focalized_FramesPhase {
    FOCALIZED_FRAMES_CLOSED,
    FOCALIZED_FRAMES_BROWSING,
    FOCALIZED_FRAMES_ERASING,
};

/* What a step of the selector produced. */
enum Focalized_FramesEvent {
    FOCALIZED_FRAMES_NONE,
    FOCALIZED_FRAMES_MARKED,
    FOCALIZED_FRAMES_UNMARKED,
    FOCALIZED_FRAMES_CONFIRM,
    FOCALIZED_FRAMES_LEAVE,
};

/* The owner's side of the selector: stock's playback moves and marks, its
 * confirmation and the end of the screen. The step that produced an event
 * calls the delegate once for it. */
struct Focalized_FramesDelegate {
    /* Stock steps toward frame `index`, the one the selector shows. */
    void (*moved)(void *context, unsigned int index);
    /* Frame `index` was marked (or unmarked): protect or erase it on stock. */
    void (*marked)(void *context, unsigned int index, int marked);
    /* BACK with marked frames: the selector asks to erase them. */
    void (*confirm)(void *context);
    /* BACK without marks, or the marked frames are all erased. */
    void (*leave)(void *context);
};

/* The selector's state, kept by its owner's component record. The mark bitmap
 * belongs to that record and is passed as `marks`. */
struct Focalized_FramesState {
    const struct Focalized_Frames *frames;
    struct Focalized_PlaybackFrames shown;
    unsigned char *marks;
    const struct Focalized_FramesDelegate *delegate;
    void *context;
    enum Focalized_FramesPhase phase;
    int target, protect_index, erase_index;
    unsigned int previous_count;
    unsigned char protect_pending, protect_value, protect_advanced, erase_pending;
    /* CONFIRM or LEAVE, from BACK; the next step delivers it. */
    enum Focalized_FramesEvent pending;
};

struct Focal_Event;
struct Focal_UI;
struct Focal_Confirmation;
struct Focal_Theme;

/* State transitions are separate from the screen that drives them. */
void Focalized_FramesState_open(struct Focalized_FramesState *state,
                             const struct Focalized_Frames *frames,
                             unsigned char *marks,
                             const struct Focalized_FramesDelegate *delegate, void *context);
/* An input event for the selector, against the playback it last followed. */
void Focalized_FramesState_key(struct Focalized_FramesState *state,
                            const struct Focal_Event *event);
/* One step against stock's playback `shown`: the event it produced, and in
 * `index` the frame the selector wants shown. */
enum Focalized_FramesEvent Focalized_FramesState_step(
    struct Focalized_FramesState *state, const struct Focalized_PlaybackFrames *shown,
    unsigned int *index);
/* Whether the selector still works toward its target or its operations. */
int Focalized_FramesState_working(const struct Focalized_FramesState *state);
void Focalized_FramesState_question(const struct Focalized_FramesState *state,
                                 struct Focal_Confirmation *out);
void Focalized_FramesState_eraseMarked(struct Focalized_FramesState *state);
unsigned int Focalized_FramesState_marked(const struct Focalized_FramesState *state);

struct Focalized_FramesView {
    const struct Focalized_Frames *frames;
    struct Focal_Row title;
    struct Focal_FooterHint ok, back;
    unsigned int marked;
    unsigned char mark, protected_frame, working;
};
enum Focalized_FrameMark { FOCALIZED_FRAME_MARK_NONE, FOCALIZED_FRAME_MARK_OPEN, FOCALIZED_FRAME_MARK_SET };
void Focalized_FramesState_props(const struct Focalized_FramesState *state,
                              struct Focalized_FramesView *view);

void Focalized_Frames_format(char *out, unsigned int capacity, const char *format,
                         unsigned int count);

/* Follows stock's playback from the selector's state: reads stock, steps the
 * selector and delivers its event to the delegate. Returns 1 while the
 * selector still works, so its owner follows again on the next stock frame. */
int Focalized_menuFramesFollow(struct Focalized_FramesState *state);

/* Draw the selector's display data in its owner's scope. */
struct Focal_Gesture;
void Focalized_drawFrames(const struct Focalized_FramesView *view, unsigned char accent,
                           int (*mark_tapped)(void *, const struct Focal_Gesture *),
                           void *context);

#endif
