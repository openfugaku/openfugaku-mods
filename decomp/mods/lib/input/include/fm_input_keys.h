#ifndef FM_INPUT_KEYS_H
#define FM_INPUT_KEYS_H

/* What a body's keys are for, on a body whose input provider names them.
 *
 * A key filter (fm_input.h) receives each key with the code stock numbers it
 * by, and those numbers differ from body to body. A role is the same on
 * every body: the code of each is a located value of the body. The stick is
 * the focus stick on a body that has no selector pad. */

enum FM_InputKey {
    FM_InputKey_NONE,
    FM_InputKey_MENU_OK,
    FM_InputKey_DISP_BACK,
    FM_InputKey_PLAY,
    FM_InputKey_Q,
    FM_InputKey_SHUTTER_HALF,
    FM_InputKey_SHUTTER_FULL,
    FM_InputKey_UP,
    FM_InputKey_RIGHT,
    FM_InputKey_DOWN,
    FM_InputKey_LEFT,
    FM_InputKey_STICK_PUSH,
    FM_InputKey_REAR_DIAL_LEFT,
    FM_InputKey_REAR_DIAL_RIGHT,
    FM_InputKey_REAR_DIAL_PUSH,
    FM_InputKey_FRONT_DIAL_LEFT,
    FM_InputKey_FRONT_DIAL_RIGHT,
    FM_InputKey_FRONT_DIAL_PUSH,
    FM_InputKey_COUNT,
};

/* The role of a key code a filter received; FM_InputKey_NONE for a code
 * with no role. */
enum FM_InputKey FM_Input_keyRole(unsigned int code);
/* The code of a role on this body, or 0 for a role no key of the body has
 * (or none is located for). */
unsigned int FM_Input_keyCode(enum FM_InputKey key);

/* Hand stock a whole press of a role's key, as if the key were pressed and
 * let go: its press, then its release, queued behind what stock has queued
 * already. Both go through the key filters like a pressed key's, so a filter
 * that would take the key must know to let these pass. 0 when both were
 * queued, negative when the body cannot post keys or stock refused one. On
 * stock's UI task. */
int FM_Input_keyToStock(enum FM_InputKey key);
/* The same for a key by the code stock numbers it by on this body: a key
 * with no role, whose code is a located value of the body. */
int FM_Input_codeToStock(unsigned int code);

/* A button of the body with no role: stock numbers it by a located code of
 * the body, 0 where the provider does not name it. A filter compares the
 * code it received with it; FM_Input_codeToStock presses it for stock. */
enum FM_InputButton {
    FM_InputButton_AE_LOCK,         /* AE lock, or AEL/AFL where the body has one button */
    FM_InputButton_MOVIE_REC,
    FM_InputButton_POWER,           /* the POWER switch: stock's, whatever screen is open */
    FM_InputButton_EYE_SENSOR,
    FM_InputButton_COUNT,
};
unsigned int FM_Input_buttonCode(enum FM_InputButton button);

/* What happened to stock's key messages since the provider was installed,
 * for checks. Stock only ever receives whole key lifetimes: the repeats and
 * the release of a press a filter took are kept from stock whatever the
 * filters answer for them, and those of a press stock received go to stock. */
struct FM_InputKeyDelivery {
    unsigned int messages;            /* messages of stock's read by the provider */
    unsigned int keys;                /* of those, keys handed to the filters */
    unsigned int kept;                /* keys kept from stock */
    unsigned int passed;              /* keys stock received */
    unsigned int kept_with_press;     /* later phases kept although no filter took them */
    unsigned int passed_with_press;   /* later phases passed although a filter took them */
    unsigned int forgotten;           /* kept presses forgotten because too many were down */
};
const struct FM_InputKeyDelivery *FM_Input_keyDelivery(void);

#endif
