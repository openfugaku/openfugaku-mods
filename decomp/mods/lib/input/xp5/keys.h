#ifndef FM_INPUT_XP5_KEYS_H
#define FM_INPUT_XP5_KEYS_H

/* The portable half of the part: what a UI message is, and which side owns
 * the later phases of a press. */

#include <stdint.h>

/* A key message is the key's UI code with these bits for its phase; the UI
 * loop splits them off for every message whose code is at most
 * FM_INPUT_XP5_KEY_CODE_MAX. Above that are stock's other UI messages. */
#define FM_INPUT_XP5_MESSAGE_REPEAT 0x400u
#define FM_INPUT_XP5_MESSAGE_RELEASE 0x800u
#define FM_INPUT_XP5_MESSAGE_PHASE (FM_INPUT_XP5_MESSAGE_REPEAT | FM_INPUT_XP5_MESSAGE_RELEASE)
#define FM_INPUT_XP5_KEY_CODE_MAX 0x5fffu

/* 1 for a key message, with its code and its fm_input.h phase. */
int FM_InputXp5_decode(uint32_t message, unsigned int *code, unsigned int *phase);

/* Presses the filters took whose release has not come. Few keys can be down
 * at once; a full table forgets one press, each slot in turn. */
#define FM_INPUT_XP5_HELD_LIMIT 16
struct FM_InputXp5Held {
    uint16_t code[FM_INPUT_XP5_HELD_LIMIT];
    uint8_t used[FM_INPUT_XP5_HELD_LIMIT];
    uint8_t next;
    uint32_t evicted;
};

/* Where one key event goes, given the filters' answer for it: nonzero keeps
 * it from stock. A press goes where the filters say. A repeat or release
 * follows its press: kept when the press was kept, passed when stock got the
 * press or the press is unknown (it came before the part, or was forgotten). */
int FM_InputXp5_route(struct FM_InputXp5Held *held, unsigned int code, unsigned int phase,
                      int taken);
/* 1 while a kept press of code waits for its release. */
int FM_InputXp5_held(const struct FM_InputXp5Held *held, unsigned int code);

/* 1 when code is one a control of the body posts: stock's key table (rows of
 * the physical key, its UI code and a flag) holds it, at most
 * FM_INPUT_XP5_KEY_CODE_MAX. Other codes are messages without a key's
 * lifetime: stock's one-shot notifications, the codes mods post to the UI
 * task, and the power switch's (stock translates it before the table, by its
 * physical key). FM_Input_codeKind answers the same facts for every caller:
 * KEY for a row that is no state, STATE (FM_InputXp5_isState), OTHER. */
int FM_InputXp5_isKey(unsigned int code);

/* Stock numbers the positions of its dials and mode switches from here up
 * to the key limit (its own names end the key codes below this value and
 * the position codes above it). */
#define FM_INPUT_XP5_POSITION_CODE_MIN 0x3000u

/* 1 when code is a row of stock's key table that reports a state of the
 * body and not a key someone presses: a dial or switch position
 * (FM_INPUT_XP5_POSITION_CODE_MIN and above), or one of the body's
 * UI_KEY_STATES: the eye sensor, a cable, a card, a lens, a selector.
 *
 * Stock keeps the state of every key in a record its UI loop updates from
 * the messages it reads (the press sets the key's bit, the release clears
 * it) and asks that record later: whether an eye is at the viewfinder,
 * whether a cable is in. A message kept from stock leaves the record wrong
 * until the control changes again, and the handler that acts on the change
 * never runs: with a page open that takes every key, an eye that came to
 * the viewfinder left stock on the rear screen. So these are no keys of a
 * filter's: the filters see every one, and each goes on to stock whatever
 * they answer. */
int FM_InputXp5_isState(unsigned int code);

/* One received UI message: decode, run the filter chain, route. Nonzero
 * keeps the message from stock. A state of the body (FM_InputXp5_isState)
 * is shown to the filters with its phase and always goes on to stock. A
 * code that is no key of the body goes where the filters say and is never
 * recorded as a held press: no release would end the record. A message
 * above the key codes (the camera side's completions among them) is shown
 * to the filters as the one-shot notification fm_input.h describes, whole,
 * and always goes on to stock. */
int FM_InputXp5_deliver(uint32_t message, uint32_t argument);
/* A key of the body the filters kept from stock is still the user's: stock
 * restarts its inactivity timer (the one whose end turns the camera off
 * after AUTO POWER OFF's time) at each key message it reads, and a kept one
 * it never reads. The delivery path asks stock's own restart for it
 * (idle.c), so that the camera stays on while the keys go to a mod and
 * turns off AUTO POWER OFF's time after the last key, as with stock's own
 * screens. Keys that go on to stock and states of the body (the eye sensor
 * among them) are stock's to count. */
void FM_InputXp5_keptActivity(void);
/* Kept presses of the delivery path that wait for their release. */
unsigned int FM_InputXp5_heldPresses(void);

/* What the receive thunk does with a received message. */
enum FM_InputXp5Receive {
    /* Stock reads the message. */
    FM_INPUT_XP5_PASS,
    /* Stock never sees it and waits for the next message in the same
     * receive. */
    FM_INPUT_XP5_KEEP,
    /* Stock never sees it, and its UI loop gets a pass without a message. */
    FM_INPUT_XP5_KEEP_AND_YIELD,
};
/* The thunk's answer for a message the filters decided (kept nonzero keeps
 * it), given whether stock's UI loop was waiting for the camera side before
 * the filters ran and whether it is after them.
 *
 * Stock's loop works in passes: it clears its pending UI command, receives
 * one message, dispatches it, and starts again. A handler that asks the
 * camera side for something that needs live view stopped marks the loop as
 * waiting; the loop sees the mark at the start of its next pass and
 * receives in its waiting mode, where the camera side's answer ends the
 * wait and other messages are put off. A filter that keeps a message and
 * asks stock for such a change runs inside a receive, between two starts
 * of a pass: were the loop left in that receive, the answer would arrive in
 * the mode the pass began in and the wait would never end. So when the
 * wait began while the filters ran, the kept message ends the receive with
 * a status that is not zero, which the loop reads as "no message": it
 * dispatches nothing, starts its next pass and waits the way it does after
 * a change of its own. */
enum FM_InputXp5Receive FM_InputXp5_afterFilters(int kept, int waiting_before, int waiting_after);

/* For checks and emulator runs. */
struct FM_InputXp5State {
    /* Kept messages that gave stock's loop a pass without a message. */
    uint32_t yields;
    /* Whole keys a mod posted for stock (FM_Input_keyToStock), and posts
     * whose release the queue refused after it took the press. */
    uint32_t posted_keys, half_keys;
    /* Kept key messages, and the restarts of stock's inactivity timer they
     * asked for (none while stock runs no such timer: USB connected, AUTO
     * POWER OFF OFF). */
    uint32_t kept_activity, idle_restarts;
};
extern struct FM_InputXp5State FM_InputXp5_state;

#endif
