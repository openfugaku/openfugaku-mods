#ifndef FM_INPUT_H
#define FM_INPUT_H

enum FM_InputKind {
    FM_INPUT_BUTTON,
    FM_INPUT_DIAL,
    FM_INPUT_LEVER,
    FM_INPUT_RING,
    FM_INPUT_TOUCH,
    FM_INPUT_EYE_SENSOR,
};

struct FM_InputControl {
    unsigned int id;
    enum FM_InputKind kind;
    const char *name;
    unsigned int positions;
};

unsigned int FM_Input_controlCount(void);
int FM_Input_control(unsigned int index, struct FM_InputControl *out);

enum FM_InputPhase {
    FM_INPUT_PRESS,
    FM_INPUT_RELEASE,
    FM_INPUT_REPEAT,
    FM_INPUT_POSITION,
};

struct FM_InputEvent {
    unsigned int control;
    enum FM_InputPhase phase;
    int value;
    unsigned int milliseconds;
    unsigned int timestamp;
    int timestamp_status;
};

typedef void (*FM_InputEventFn)(const struct FM_InputEvent *event, void *context);
int FM_Input_subscribe(FM_InputEventFn fn, void *context);
void FM_Input_unsubscribe(FM_InputEventFn fn, void *context);

int FM_Input_take(unsigned int control);
void FM_Input_give(unsigned int control);
void FM_Input_sendToStock(const struct FM_InputEvent *event);
int FM_Input_position(unsigned int control);
void FM_Input_handPosition(unsigned int control, int position);

/* Key filters see each stock key packet before menu routing and stock
 * dispatch. They run newest first: a press stops at the first filter that
 * takes it, and every filter the press reached also receives its repeats and
 * release, even when an earlier filter takes those later phases. A nonzero
 * answer takes the event. Codes that are no key of the body (FM_Input_codeKind
 * below) are one-shot messages without a pressed lifetime. Registration is
 * idempotent; -28 means the list is full.
 *
 * A filter may instead answer FM_INPUT_KEY_TO_STOCK(code) to a key's press:
 * the press goes on as the key `code` in place of its own. It stops at that
 * filter and runs the chain again as `code`, skipping every filter that
 * redirected it so far, so two filters that swap keys never loop. Its
 * repeats and release reach the filters the original press reached, then
 * follow as `code` to the filters that press reached. Only a key may become
 * another key; any other redirect answer is not taken. */
typedef int (*FM_InputKeyFilterFn)(unsigned int code, unsigned int operation, unsigned int phase);
int FM_Input_keyFilterRegisterFeature(FM_InputKeyFilterFn filter, unsigned int feature);
/* The registering mod's feature (lib/features): a hidden feature's filter is
 * skipped. */
int FM_Input_keyFilterRegister(FM_InputKeyFilterFn filter);
#ifdef FM_FEATURE_KEY
#define FM_Input_keyFilterRegister(filter) \
    FM_Input_keyFilterRegisterFeature((filter), FM_FEATURE_KEY)
#endif
/* Withdraws a filter, on the UI task: it gets no later phase of a press it
 * reached. A redirect it answered holds until that press's release. 0 also
 * when it was not registered. */
int FM_Input_keyFilterUnregister(FM_InputKeyFilterFn filter);
/* The phase values filters receive, in the X70's values on every body. */
#define FM_INPUT_KEY_PRESS 0u
#define FM_INPUT_KEY_REPEAT 0x40u
#define FM_INPUT_KEY_RELEASE 0x80u
#define FM_INPUT_KEY_PHASE_MASK 0xc0u
#define FM_INPUT_KEY_NOTIFICATION_MIN 0x300u
/* A filter's or dispatch's answer: the key goes on to stock as `code`. */
#define FM_INPUT_KEY_TO_STOCK(code) (-0x100 - (int)(code))
#define FM_INPUT_KEY_IS_TO_STOCK(answer) \
    ((answer) <= FM_INPUT_KEY_TO_STOCK(0) && \
     (answer) > FM_INPUT_KEY_TO_STOCK(FM_INPUT_KEY_NOTIFICATION_MIN))
#define FM_INPUT_KEY_TO_STOCK_CODE(answer) ((unsigned int)(FM_INPUT_KEY_TO_STOCK(0) - (answer)))
/* The chain's bounds: registered filters and live presses. */
#define FM_INPUT_KEY_FILTER_LIMIT 16
#define FM_INPUT_KEY_EVENT_LIMIT 32
/* What a code the filters receive is on this body, as its input provider
 * knows it:
 * - FM_INPUT_CODE_KEY: a key someone presses, with a press, perhaps repeats,
 *   and a release (a dial's turn is a press alone);
 * - FM_INPUT_CODE_STATE: a state of the body that stock records like a key
 *   and acts on (an eye at the viewfinder, a cable, a card, a selector or
 *   dial position); it goes on to stock whatever the filters answer;
 * - FM_INPUT_CODE_OTHER: a one-shot message: stock's operation
 *   notifications, a power switch that is no key of the body, the codes
 *   mods post.
 * A page that keeps the body's keys from stock takes the KEY codes and
 * leaves every other code to stock. A provider that knows only the code line
 * answers KEY below FM_INPUT_KEY_NOTIFICATION_MIN and OTHER from there on. */
enum FM_InputCodeKind {
    FM_INPUT_CODE_OTHER,
    FM_INPUT_CODE_KEY,
    FM_INPUT_CODE_STATE,
};
enum FM_InputCodeKind FM_Input_codeKind(unsigned int code);
/* Runs the chain for one stock packet: 1 when a filter took it,
 * FM_INPUT_KEY_TO_STOCK(code) when stock receives it as the key `code`, 0
 * when it goes on unchanged. */
int FM_Input_keyFilterDispatch(unsigned int code, unsigned int operation, unsigned int phase);
/* Nonzero while the filters run for a key another key was sent on as: a
 * filter told it is Q knows the press came from a button acting as Q. */
int FM_Input_keyRedirected(void);
/* 1 while code was pressed through the filters and its release has not
 * arrived; codes that are no key are never held. */
int FM_Input_keyHeld(unsigned int code);
/* Permanent non-consuming subscribers run after every filter dispatch, once
 * for each code the packet went through: consumed is nonzero for a code a
 * filter took or redirected to another key. */
typedef void (*FM_InputKeyFilterResultFn)(unsigned int code, unsigned int operation,
                                          unsigned int phase, int consumed);
int FM_Input_keyFilterResultRegister(FM_InputKeyFilterResultFn observer);
/* Optional result observer after every filter dispatch. It cannot consume
 * input. A temporary owner saves and restores it, and may chain. */
extern void (*FM_Input_keyFilterResultObserver)(unsigned int, unsigned int,
                                                unsigned int, int);

enum FM_InputTouchPhase {
    FM_INPUT_TOUCH_DOWN,
    FM_INPUT_TOUCH_MOVE,
    FM_INPUT_TOUCH_UP,
    FM_INPUT_TOUCH_CANCEL,
};

struct FM_InputTouch {
    unsigned int x;
    unsigned int y;
    enum FM_InputTouchPhase phase;
    unsigned int identity;
    unsigned int milliseconds;
    unsigned int timestamp;
    int timestamp_status;
    int stock_held;
};

/* A pull reader over the published contact records. Opening one starts at the
 * oldest pending record; each reader keeps its own cursor, so any number of
 * callers read every record independently. A reader that falls behind is told
 * how many records were overwritten and must cancel its gesture. */
struct FM_InputTouchReader {
    unsigned int tail;
};
struct FM_InputTouchReader *FM_Input_touchOpen(void);
/* 1: *out holds the next record; 0: none pending. *lost receives the number
 * of records overwritten since the previous read (0 when none; may be NULL). */
int FM_Input_touchRead(struct FM_InputTouchReader *reader,
                       struct FM_InputTouch *out, unsigned int *lost);
void FM_Input_touchClose(struct FM_InputTouchReader *reader);
/* 0 when the provider took the wake callback. A body without a panel also
 * answers 0 and never calls it; nonzero means this body refuses the callback. */
int FM_Input_touchWake(void (*wake)(void));
int FM_Input_touchDecide(unsigned int identity, int claimed);
int FM_Input_touchPresent(void);
/* 0 while the body's own touch delivery is off (SET-UP > TOUCH SCREEN
 * SETTING); records may still be published to readers meanwhile. */
int FM_Input_touchStockEnabled(void);

struct FM_InputCapabilities {
    unsigned char touch;
    unsigned char control_ring;
    unsigned char eye_sensor;
    unsigned char levers;
    unsigned int controls;
};
struct FM_InputCapabilities FM_Input_capabilities(void);

#endif
